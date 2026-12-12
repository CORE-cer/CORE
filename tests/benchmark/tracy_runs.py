"""Run core_bench once per (query, strategy, repeat), each in its own process.

Two modes:
  --mode tracy   (default) each run is captured by tracy-capture into its own
                 .tracy file. Needs a core_bench built with --profiling or
                 --profiling-fine, and scripts/build_tracy_tools.sh.
  --mode chrono  plain runs, no capture: core_bench's own chrono timings only
                 (and, with --method split, the old copy-and-subtract split).

Built for long unattended runs:
  * resumable: runs already in manifest.csv are skipped, and every finished run
    is appended to manifest.csv immediately;
  * hang watchdog: if core_bench has printed its summary but does not exit within
    --exit-grace seconds (a profiling build waits at exit until tracy-capture has
    the data - after a suspend, capture was seen never to connect), both are
    killed and the run is retried (--retries), then recorded as failed;
  * --export-and-delete: right after capture, the trace is exported with
    tracy-csvexport (<run>.incl.csv, <run>.self.csv) and the .tracy deleted, so
    full-size runs do not fill the disk; tracy_to_csv.py reads either form;
  * --query-dir queries: the repo's real queries; every run's match count is
    checked against the dataset's expected_results (lines starting with '['),
    counted once per dataset and cached.

--queries items are dataset/pattern, e.g. smart_homes/rep_eq_24.txt or
smart_homes/* (globbed inside --query-dir). See
guides/benchmarking/08-tracy-profiling.md.
"""

import argparse
import csv
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
from datetime import datetime
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent.parent
EXPERIMENTS = REPO / "src/targets/experiments"
EXPECTED_CACHE = REPO / "tests/benchmark/results/expected_counts"

FIELDS = ["label", "dataset", "query", "query_dir", "strategy", "method", "repeat",
          "status", "reason", "dataset_events", "event_count", "matches",
          "expected_matches", "verified", "compile_s", "loop_s",
          "split_predicate_s", "split_process_s", "bitset_checksum", "walk_decisions", "walk_expected_decisions", "profile_level", "mode", "build_dir",
          "trace", "process_wall_s", "attempts",
          "cpu_mhz", "cpu_mhz_min", "pkg_temp_c_start", "pkg_temp_c_max", "aslr",
          "perf_cycles", "perf_instructions", "perf_branches", "perf_branch_misses",
          "perf_l1d_misses"]

# --perf (S10, backlog items 45/46/50): hardware counters around the timed loop
# only. User space only (:u, so kernel.perf_event_paranoid <= 2 is enough), on
# the P-core PMU: this laptop is a hybrid CPU and core_bench is pinned to
# P-cores (--taskset 2,4), so the cpu_atom counters would read nothing.
PERF_EVENTS = {
    "perf_cycles": "cpu_core/cycles/u",
    "perf_instructions": "cpu_core/instructions/u",
    "perf_branches": "cpu_core/branches/u",
    "perf_branch_misses": "cpu_core/branch-misses/u",
    "perf_l1d_misses": "cpu_core/L1-dcache-load-misses/u",
}


def perf_paranoid() -> int | None:
    try:
        return int(Path("/proc/sys/kernel/perf_event_paranoid").read_text())
    except (OSError, ValueError):
        return None


def parse_perf_csv(path: Path) -> dict:
    """perf stat -x, output -> {manifest column: count}. Lines are
    value,unit,event,...; '<not counted>' / '<not supported>' are left out."""
    # perf echoes the event as given ("cpu_core/cycles/u"), but versions differ
    # in how they print the PMU and the modifier, so names are compared without
    # either ("cycles").
    def bare(name):
        return re.sub(r"^cpu_core/|[/:]u$|/$", "", name.strip())

    by_event = {bare(event): column for column, event in PERF_EVENTS.items()}
    out = {}
    for line in path.read_text().splitlines():
        if not line or line.startswith("#"):
            continue
        parts = line.split(",")
        if len(parts) < 3 or bare(parts[2]) not in by_event:
            continue
        try:
            out[by_event[bare(parts[2])]] = int(float(parts[0]))
        except ValueError:  # <not counted>, <not supported>
            pass
    return out

# Machine state per run (guides/benchmarking/09-replay-decomposition.md, "Drift
# between nights"): on this laptop the clock follows the package temperature,
# and a hot run is several % slower, so every run records both. Read from sysfs,
# no root needed. cpu_mhz is the median, over the run, of the fastest pinned
# CPU's average clock (the one core_bench's main thread keeps busy), sampled
# every 0.2 s, so only meaningful for runs longer than about a second.
SYS_CPU = Path("/sys/devices/system/cpu")


def parse_cpu_list(spec: str) -> list[int]:
    """'2,4' or '2-5' -> [2, 4] / [2, 3, 4, 5]; '' -> every CPU."""
    if not spec:
        return sorted(int(p.name[3:]) for p in SYS_CPU.glob("cpu[0-9]*"))
    cpus = []
    for part in spec.split(","):
        lo, _, hi = part.partition("-")
        cpus += range(int(lo), int(hi or lo) + 1)
    return cpus


def pkg_temp_zone() -> Path | None:
    for zone in Path("/sys/class/thermal").glob("thermal_zone*"):
        try:
            if (zone / "type").read_text().strip() == "x86_pkg_temp":
                return zone / "temp"
        except OSError:
            pass
    return None


PKG_TEMP = pkg_temp_zone()


def read_pkg_temp() -> float | None:
    try:
        return int(PKG_TEMP.read_text()) / 1000 if PKG_TEMP else None
    except (OSError, ValueError):
        return None


def read_cpu_mhz(cpus: list[int]) -> float | None:
    best = None
    for cpu in cpus:
        base = SYS_CPU / f"cpu{cpu}/cpufreq"
        for name in ("cpuinfo_avg_freq", "scaling_cur_freq"):
            try:
                khz = int((base / name).read_text())
            except (OSError, ValueError):
                continue
            best = khz / 1000 if best is None else max(best, khz / 1000)
            break
    return best


def run_label(dataset, query, strategy, method, repeat) -> str:
    m = "" if method == "plain" else f"__{method}"
    return f"{dataset}__{Path(query).stem}__{strategy}{m}__r{repeat}"


def expand_queries(items, query_dir, exclude) -> list[tuple[str, str]]:
    out = []
    for item in items:
        dataset, _, pattern = item.partition("/")
        if not pattern:
            sys.exit(f"--queries items must look like dataset/pattern, got {item!r}")
        matches = sorted((EXPERIMENTS / dataset / query_dir).glob(pattern))
        if not matches:
            sys.exit(f"no query matches {item!r} in {query_dir}/")
        out += [(dataset, p.name) for p in matches if f"{dataset}/{p.name}" not in exclude]
    return out


def expected_counts(dataset: str) -> dict[str, int]:
    """Query file name -> complex events in expected_results (one pass, cached)."""
    cache = EXPECTED_CACHE / f"{dataset}.json"
    if cache.exists():
        return json.loads(cache.read_text())
    archive = EXPERIMENTS / dataset / "expected_results.tar.xz"
    if not archive.exists():
        return {}
    print(f"Counting expected results for {dataset} (one-time)...", flush=True)
    counts = {}
    with tarfile.open(archive) as tf:
        for member in tf:
            if not member.isfile():
                continue
            n = 0
            with tf.extractfile(member) as f:
                for line in f:
                    if line.startswith(b"["):
                        n += 1
            counts[Path(member.name).name] = n
    EXPECTED_CACHE.mkdir(parents=True, exist_ok=True)
    cache.write_text(json.dumps(counts, indent=1))
    return counts


def kill(proc):
    if proc is not None and proc.poll() is None:
        proc.kill()
        proc.wait()


def export_trace(tools_dir: Path, trace: Path) -> None:
    for suffix, extra in [(".incl.csv", []), (".self.csv", ["-e"])]:
        with open(trace.with_suffix(suffix), "w") as out:
            subprocess.run([str(tools_dir / "tracy-csvexport"), "-s", ";", *extra, str(trace)],
                           stdout=out, check=True)


ORDER_TAG = re.compile(r"_ord([A-Z]+)(?:\+|$)")


def order_args(args, dataset, query, strategy) -> list[str]:
    """An `_ord<TAG>` strategy (backlog items 20/57) is timed with the atom
    order tests/benchmark/order_search.py found for this query:
    <--atom-order-dir>/<dataset>__<query stem>__<TAG>.order. None when that
    file does not exist (the search could not run the query, e.g. PARTITION
    BY): the run is then skipped, not the whole stage."""
    match = ORDER_TAG.search(strategy)
    if match is None:
        return []
    if args.atom_order_dir is None:
        sys.exit(f"{strategy}: an _ord<TAG> strategy needs --atom-order-dir")
    path = args.atom_order_dir / f"{dataset}__{Path(query).stem}__{match.group(1)}.order"
    if not path.exists():
        return None
    return ["--atom-order-file", str(path)]


def attempt(args, out_dir, dataset, query, strategy, repeat, label):
    """One try. Returns (status, summary dict or None)."""
    json_path = out_dir / f"{label}.json"
    trace_path = out_dir / f"{label}.tracy"
    json_path.unlink(missing_ok=True)
    ordering = order_args(args, dataset, query, strategy)
    if ordering is None:
        return "no_order_file", None
    # --no-aslr: setarch -R turns address-space layout randomization off for
    # this one process, so every run gets the same memory layout (backlog
    # item 34: with ASLR, timings jump between two levels per process).
    perf_csv = out_dir / f"{label}.perf.csv"
    perf_prefix, perf_args, fifo_dir = [], [], None
    if args.perf:
        # perf starts with every counter off (-D -1) and switches them on and
        # off when core_bench writes to the control FIFO around its timed loop
        # (core_bench --perf-ctl-fifo/--perf-ack-fifo). perf opens both FIFOs
        # before it starts the command, so core_bench's own opens do not block.
        fifo_dir = Path(tempfile.mkdtemp(prefix="core_bench_perf_"))
        ctl, ack = fifo_dir / "ctl", fifo_dir / "ack"
        os.mkfifo(ctl)
        os.mkfifo(ack)
        perf_csv.unlink(missing_ok=True)
        perf_prefix = ["perf", "stat", "-x,", "-o", str(perf_csv),
                       "--control", f"fifo:{ctl},{ack}", "-D", "-1",
                       "-e", ",".join(PERF_EVENTS.values()), "--"]
        perf_args = ["--perf-ctl-fifo", str(ctl), "--perf-ack-fifo", str(ack)]
    cmd = perf_prefix + (["setarch", "-R"] if args.no_aslr else []) + (
        ["taskset", "-c", args.taskset] if args.taskset else []) + [
        str(args.build_dir / "core_bench"), "--dataset", dataset, "--query", query,
        "--query-dir", args.query_dir, "--strategy", strategy, "--method", args.method,
        "--max-events", str(args.max_events), "--repeat", str(repeat),
        "--out-json", str(json_path)] + perf_args + ordering
    with open(out_dir / f"{label}.log", "a") as log:
        capture = None
        if args.mode == "tracy":
            # tracy-capture keeps retrying until the client is up, so starting it
            # first guarantees nothing at the start of the run is lost.
            capture = subprocess.Popen(
                [str(args.tools_dir / "tracy-capture"), "-f", "-o", str(trace_path)],
                stdout=log, stderr=subprocess.STDOUT)
        temp_start = read_pkg_temp()
        bench = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT)
        start = time.monotonic()
        summary_seen_at = None
        status = None
        mhz, temps = [], ([temp_start] if temp_start is not None else [])
        while bench.poll() is None:
            time.sleep(0.2)
            now = time.monotonic()
            if summary_seen_at is None:  # sample only while core_bench is working
                if (m := read_cpu_mhz(args.pinned_cpus)) is not None:
                    mhz.append(m)
                if (t := read_pkg_temp()) is not None:
                    temps.append(t)
            if summary_seen_at is None and json_path.exists():
                summary_seen_at = now
            if summary_seen_at is not None and now - summary_seen_at > args.exit_grace:
                status = "hung_at_exit"
                break
            if now - start > args.timeout:
                status = "timeout"
                break
        if status is not None:
            kill(bench)
            kill(capture)
            return status, None
        if capture is not None:
            try:
                capture.wait(timeout=args.exit_grace)
            except subprocess.TimeoutExpired:
                kill(capture)
                return "capture_hung", None

    if fifo_dir is not None:
        shutil.rmtree(fifo_dir, ignore_errors=True)
    if not json_path.exists():
        return f"exit_{bench.returncode}", None
    summary = json.loads(json_path.read_text())
    if args.perf:
        # perf writes its file when the command exits; a run with no counts
        # is a failed measurement, not a zero.
        counts = parse_perf_csv(perf_csv) if perf_csv.exists() else {}
        if summary.get("status") == "ok" and not counts:
            return "no_perf_counts", None
        summary.update(counts)
    summary["process_wall_s"] = round(time.monotonic() - start, 3)
    summary["aslr"] = "off" if args.no_aslr else "on"
    if mhz:
        mhz.sort()
        summary["cpu_mhz"] = round(mhz[len(mhz) // 2])
        summary["cpu_mhz_min"] = round(mhz[0])
    if temp_start is not None:
        summary["pkg_temp_c_start"] = temp_start
    if temps:
        summary["pkg_temp_c_max"] = max(temps)
    if summary.get("status") == "ok" and args.mode == "tracy":
        if not trace_path.exists() or trace_path.stat().st_size == 0:
            return "no_trace", None
        if args.export_and_delete:
            export_trace(args.tools_dir, trace_path)
            trace_path.unlink()
            summary["trace"] = f"{label}.incl.csv"
        else:
            summary["trace"] = trace_path.name
    else:
        trace_path.unlink(missing_ok=True)
    return summary.get("status", "ok"), summary


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--mode", choices=["tracy", "chrono"], default="tracy")
    parser.add_argument("--method", choices=["plain", "split", "predicate", "replay", "replay_no_out", "calib", "walk", "walk_eval"], default="plain")
    parser.add_argument("--methods", nargs="+", choices=["plain", "split", "predicate", "replay", "replay_no_out", "calib", "walk", "walk_eval"],
                        help="several methods per (query, strategy, repeat), in an order "
                             "rotated by repeat; overrides --method. The replay "
                             "decomposition uses: plain predicate replay replay_no_out calib")
    parser.add_argument("--build-dir", type=Path, default=REPO / "build/Release-opt-prof",
                        help="directory holding core_bench")
    parser.add_argument("--tools-dir", type=Path, default=REPO / "build/tracy-tools/bin")
    parser.add_argument("--queries", nargs="+", required=True,
                        help="dataset/pattern items, e.g. smart_homes/rep_eq_24.txt or taxis/*")
    parser.add_argument("--query-dir", default="queries_optimization",
                        choices=["queries_optimization", "queries"])
    parser.add_argument("--exclude", nargs="*", default=[],
                        help="dataset/query.txt items to skip")
    parser.add_argument("--strategies", nargs="+", default=["baseline", "minterm_tree"])
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--max-events", type=int, default=0, help="0 = whole dataset")
    # Two physical cores, not one: core_bench also runs quill's backend thread
    # and (profiling builds) Tracy's serializer thread. Pinned to a single core
    # they preempt the benchmark thread - measured 2026-11-18: +25-40% on plain
    # chrono runs and ~45 instead of ~14 ns per Tracy zone, with the stolen time
    # landing inside whichever zone happened to be open.
    parser.add_argument("--no-aslr", action="store_true",
                        help="run core_bench under 'setarch -R' (ASLR off): the same memory "
                             "layout every run (backlog item 34); recorded as aslr=off")
    parser.add_argument("--taskset", default="2,4",
                        help="CPU list to pin core_bench to ('' disables pinning); "
                             "keep at least two physical cores")
    parser.add_argument("--timeout", type=float, default=1800, help="per-run seconds")
    parser.add_argument("--exit-grace", type=float, default=120,
                        help="seconds core_bench may take to exit after its summary")
    parser.add_argument("--retries", type=int, default=2)
    parser.add_argument("--perf", action="store_true",
                        help="chrono mode: also count hardware events (perf stat) around "
                             "core_bench's timed loop only; needs "
                             "kernel.perf_event_paranoid <= 2")
    parser.add_argument("--atom-order-dir", type=Path, default=None,
                        help="atom order files for _ord<TAG> strategies (items 20/57), "
                             "written by order_search.py")
    parser.add_argument("--export-and-delete", action="store_true",
                        help="export each trace to CSV right after capture, delete the .tracy")
    parser.add_argument("--out-dir", type=Path, default=None,
                        help="default: tests/benchmark/results/tracy/<timestamp>-<mode>")
    args = parser.parse_args()

    args.build_dir = args.build_dir.resolve()
    args.pinned_cpus = parse_cpu_list(args.taskset)
    if not (args.build_dir / "core_bench").exists():
        sys.exit(f"no core_bench in {args.build_dir}")
    if args.mode == "tracy" and not (args.tools_dir / "tracy-capture").exists():
        sys.exit(f"no tracy-capture in {args.tools_dir}; run scripts/build_tracy_tools.sh")
    if args.perf:
        if args.mode != "chrono":
            sys.exit("--perf needs --mode chrono")
        paranoid = perf_paranoid()
        if paranoid is None or paranoid > 2:
            sys.exit(f"--perf: kernel.perf_event_paranoid is {paranoid}, needs <= 2: "
                     "sudo sysctl kernel.perf_event_paranoid=2 (resets at reboot)")
        if shutil.which("perf") is None:
            sys.exit("--perf: no perf binary on PATH")
    methods = args.methods or [args.method]
    if args.mode == "tracy" and any(m != "plain" for m in methods):
        sys.exit("only --method plain runs under Tracy; the others are chrono measurements")

    out_dir = args.out_dir or (
        REPO / "tests/benchmark/results/tracy"
        / f"{datetime.now().strftime('%Y%m%d_%H%M%S')}-{args.mode}")
    out_dir.mkdir(parents=True, exist_ok=True)
    manifest = out_dir / "manifest.csv"
    done = set()
    fields = FIELDS
    if manifest.exists():
        # Keep an existing manifest's own header (it may predate a newer
        # column), so resumed rows stay aligned with it.
        reader = csv.DictReader(open(manifest))
        fields = reader.fieldnames or FIELDS
        done = {r["label"] for r in reader}
    else:
        with open(manifest, "w", newline="") as f:
            csv.DictWriter(f, fieldnames=FIELDS).writeheader()

    items = expand_queries(args.queries, args.query_dir, set(args.exclude))
    expected = {}
    if args.query_dir == "queries":
        for dataset in sorted({d for d, _ in items}):
            expected[dataset] = expected_counts(dataset)

    # Repeat-major order: every query/strategy runs once before any runs twice,
    # so slow drift in machine state spreads over all of them instead of one.
    # With several methods, their order rotates with the repeat number, so no
    # method always runs first (cold) or last after the same neighbour.
    def rotated(r):
        k = (r - 1) % len(methods)
        return methods[k:] + methods[:k]

    plan = [(r, d, q, s, m) for r in range(1, args.repeats + 1)
            for d, q in items for s in args.strategies for m in rotated(r)]
    for i, (repeat, dataset, query, strategy, method) in enumerate(plan, 1):
        args.method = method  # read by attempt() and the manifest row
        label = run_label(dataset, query, strategy, method, repeat)
        if label in done:
            continue
        status, summary = "not_run", None
        for tries in range(1, args.retries + 2):
            status, summary = attempt(args, out_dir, dataset, query, strategy, repeat, label)
            if summary is not None or status in ("timeout", "no_order_file"):
                break
            print(f"  {label}: {status}, retrying", flush=True)
        row = {"label": label, "dataset": dataset, "query": query,
               "query_dir": args.query_dir, "strategy": strategy, "method": args.method,
               "repeat": repeat, "status": status, "mode": args.mode,
               "build_dir": str(args.build_dir), "attempts": tries, "trace": ""}
        if summary is not None:
            row.update({k: v for k, v in summary.items() if k in FIELDS})
            row["status"] = status
        # expected_results holds full-file counts, so a run cut short with
        # --max-events cannot be checked against it.
        exp = expected.get(dataset, {}).get(query) if args.max_events == 0 else None
        if exp is not None and status == "ok" and row.get("matches") not in (None, ""):
            row["expected_matches"] = exp
            row["verified"] = str(int(row["matches"]) == exp)
        with open(manifest, "a", newline="") as f:
            csv.DictWriter(f, fieldnames=fields, extrasaction="ignore").writerow(row)
        flag = "" if row.get("verified", "True") == "True" else "  <-- MATCH MISMATCH"
        print(f"[{i}/{len(plan)}] {dataset}/{query} {strategy} r{repeat}: {status} "
              f"matches={row.get('matches', '')} loop={row.get('loop_s', '')}{flag}",
              flush=True)
    print(f"Done: {manifest}")


if __name__ == "__main__":
    main()
