"""Structural pass for backlog item 39: tests per event, tree vs baseline.

For each query and each tree configuration, runs
    core_bench --strategy <tree> --path-diff <baseline>
which walks every event of the dataset through the minterm tree
(debug_path_length) and counts the atoms the baseline evaluates on it after
its And/Or stop early (PredicateEvaluator::debug_tests, checked against the
baseline's own bitsets). No timing. Also runs `core_bench --dump-tree` once per
query and configuration (tree_census.py's parser) for the leaves and the
predicates or event types evaluated directly.

Both sides use every engine switch (+fold+ref+weak+lit), so neither counts the
event-name checks, which are folded per event type.

Writes tests.csv (one row per query x configuration) and TESTS.md (per
query: L̄ of the baseline and of each configuration, events with more tests
than the baseline, the worst increase, the baseline's repeated atoms, leaves,
fallbacks) to --out-dir.

Usage:
    .venv/bin/python tests/benchmark/bool_families.py \
        --out-dir tests/benchmark/results/bool_families/<YYYYMMDD> \
        [--build-dir build/Release-opt] [--queries 'taxis/or_*' ...] [--jobs 2]
"""

import argparse
import csv
import fnmatch
import json
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import tree_census  # noqa: E402  (same directory)

ROOT = Path(__file__).resolve().parents[2]
EXPERIMENTS = ROOT / "src/targets/experiments"
SWITCHES = "+fold+ref+weak+lit"
BASELINE = "baseline" + SWITCHES
CONFIGS = {
    "tree": "minterm_tree_interned_merge_nway2i" + SWITCHES,
    "skip": "minterm_tree_interned_merge_skip_nway2i" + SWITCHES,
    "obdd": "minterm_tree_interned_merge_obdd_nway2i" + SWITCHES,
    "skip_obdd": "minterm_tree_interned_merge_skip_obdd_nway2i" + SWITCHES,
}
# The item 39 families (gen_bool_families.py) and S9/S17's controls.
DEFAULT_QUERIES = [
    "taxis/or_*", "taxis/dnf_*", "taxis/cnf_*", "taxis/nest_*", "taxis/share_*",
    "taxis/indep_*", "smart_homes/dnf_*", "smart_homes/cnf_*", "smart_homes/share_*",
    "taxis/and_rare_04x4", "taxis/and_common_04x4", "taxis/floor_01", "taxis/str_eq_ladder_08",
]


def queries(patterns):
    out = []
    for pattern in patterns:
        dataset, stem = pattern.split("/")
        folder = EXPERIMENTS / dataset / "queries_optimization"
        for path in sorted(folder.glob("*.txt")):
            if fnmatch.fnmatch(path.stem, stem):
                out.append((dataset, path.name))
    return out


def path_diff(build_dir, dataset, query, strategy):
    result = subprocess.run(
        [str(build_dir / "core_bench"), "--dataset", dataset, "--query-dir",
         "queries_optimization", "--query", query, "--strategy", strategy,
         "--path-diff", BASELINE],
        capture_output=True, text=True, timeout=3600)
    lines = [l for l in result.stdout.splitlines() if l.startswith("{")]
    if result.returncode != 0 or not lines:
        return {"status": "error", "reason": (result.stderr.strip().splitlines() or ["?"])[-1]}
    return json.loads(lines[-1])


def structure(build_dir, dataset, query, strategy):
    lines = tree_census.run_dump(build_dir, dataset, "queries_optimization", query, strategy)
    if isinstance(lines, str):
        return {"leaves": None, "direct_predicates": None, "direct_types": lines}
    _, predicates, trees = tree_census.parse_dump(lines)
    # Predicates of the filter evaluated outside the trees (the stream and
    # event-name checks are always direct, and not counted).
    direct = [text for _, text, how in predicates
              if how.startswith("direct") and not text.startswith("Check")]
    return {
        "leaves": sum(t.leaves_printed for t in trees if t.direct_reason is None),
        "direct_predicates": len(direct),
        "direct_types": "; ".join(f"{t.event_type}: {t.direct_reason}"
                                  for t in trees if t.direct_reason is not None),
    }


def one(build_dir, dataset, query, name, strategy):
    row = {"dataset": dataset, "query": query, "config": name, "strategy": strategy}
    diff = path_diff(build_dir, dataset, query, strategy)
    row["status"] = diff.get("status")
    row["reason"] = diff.get("reason", "")
    if diff.get("status") == "ok":
        n = diff["event_count"]
        row.update({
            "events": n,
            "tree_mean": diff["decisions"] / n,
            "baseline_mean": diff["other_decisions"] / n,
            "baseline_repeats_mean": diff["other_repeats"] / n,
            "fewer": diff["shorter"], "equal": diff["equal"], "more": diff["longer"],
            "max_increase": diff["max_increase"], "max_decrease": diff["max_decrease"],
        })
    row.update(structure(build_dir, dataset, query, strategy))
    return row


def fmt(v, d=2):
    return "-" if v is None or v == "" else (f"{v:.{d}f}" if isinstance(v, float) else str(v))


def report(rows):
    by_query = {}
    for r in rows:
        by_query.setdefault((r["dataset"], r["query"]), {})[r["config"]] = r
    md = ["# Item 39: tests per event, minterm tree vs baseline", "",
          f"Both sides with `{SWITCHES}`. L̄ = mean tests per event over the whole "
          "dataset (the tree's path, the baseline's atoms after And/Or stop early). "
          "`more` = events on which the configuration tests more atoms than the "
          "baseline (worst increase in brackets). `rep` = the baseline's atoms "
          "evaluated again on the same event (shared atoms), per event.", "",
          "| query | baseline L̄ | rep | " + " | ".join(
              f"{c} L̄ | {c} more" for c in CONFIGS) + " | leaves (skip_obdd) | fallbacks |",
          "|---|---|---|" + "---|---|" * len(CONFIGS) + "---|---|"]
    for (dataset, query), configs in by_query.items():
        any_ok = next((r for r in configs.values() if r.get("status") == "ok"), None)
        cells = [f"{dataset}/{query.removesuffix('.txt')}",
                 fmt(any_ok and any_ok["baseline_mean"]),
                 fmt(any_ok and any_ok["baseline_repeats_mean"])]
        for c in CONFIGS:
            r = configs.get(c, {})
            if r.get("status") != "ok":
                cells += ["err", "-"]
                continue
            total = r["events"]
            cells += [fmt(r["tree_mean"]),
                      f"{100 * r['more'] / total:.1f}% (+{r['max_increase']})" if r["more"]
                      else "0"]
        so = configs.get("skip_obdd", {})
        cells += [fmt(so.get("leaves")), so.get("direct_types") or "-"]
        md.append("| " + " | ".join(cells) + " |")
    errors = [r for r in rows if r.get("status") != "ok"]
    if errors:
        md += ["", "## Errors", ""] + [
            f"* {r['dataset']}/{r['query']} {r['config']}: {r['reason']}" for r in errors]
    return "\n".join(md) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/Release-opt")
    parser.add_argument("--queries", nargs="+", default=DEFAULT_QUERIES)
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()

    work = [(d, q, name, s) for d, q in queries(args.queries) for name, s in CONFIGS.items()]
    print(f"{len(work)} runs", flush=True)
    rows = []
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for row in pool.map(lambda w: one(args.build_dir, *w), work):
            rows.append(row)
            print(f"{row['dataset']}/{row['query']} {row['config']}: {row['status']} "
                  f"{fmt(row.get('tree_mean'))} vs {fmt(row.get('baseline_mean'))}", flush=True)
    args.out_dir.mkdir(parents=True, exist_ok=True)
    fields = sorted({k for r in rows for k in r})
    with open(args.out_dir / "tests.csv", "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)
    (args.out_dir / "TESTS.md").write_text(report(rows))
    print(f"wrote {args.out_dir / 'TESTS.md'}")


if __name__ == "__main__":
    main()
