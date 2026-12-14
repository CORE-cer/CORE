"""Structural pass for backlog items 39 and 6: tests per event, tree vs baseline.

For each query and each tree configuration, runs
    core_bench --strategy <tree> --path-diff <baseline>
which walks every event of the dataset through the minterm tree and counts
the atoms it evaluates (debug_path_tests: a test of a whole predicate, item
6's `_pred`/`_hyb`, costs the atoms its And/Or reach), and the atoms the
baseline evaluates on it after its And/Or stop early
(PredicateEvaluator::debug_tests, checked against the baseline's own
bitsets). No timing; the tree's compile time comes with it. Also runs `core_bench --dump-tree` once per
query and configuration (tree_census.py's parser) for the leaves and the
predicates or event types evaluated directly.

Both sides use every engine switch (+fold+ref+weak+lit), so neither counts the
event-name checks, which are folded per event type.

Writes tests.csv (one row per query x configuration) and TESTS.md (per
query: L̄ of the baseline and of each configuration, events with more tests
than the baseline, the worst increase, the baseline's repeated atoms, leaves,
fallbacks; then, per configuration, the decisions, the tree's own repeats,
leaves and compile time) to --out-dir.

A query pattern is `dataset/stem` (in queries_optimization/) or
`dataset/folder/stem` (e.g. `taxis/queries/*` for the real queries).

Usage:
    .venv/bin/python tests/benchmark/bool_families.py \
        --out-dir tests/benchmark/results/bool_families/<YYYYMMDD> \
        [--build-dir build/Release-opt] [--queries 'taxis/or_*' ...] \
        [--configs tree skip_obdd pred ...] [--jobs 2]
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
    # Backlog item 6: compound predicates tested whole (pred), or only those
    # that share no atom with another predicate (hyb).
    "pred": "minterm_tree_interned_merge_pred_nway2i" + SWITCHES,
    "pred_obdd": "minterm_tree_interned_merge_pred_obdd_nway2i" + SWITCHES,
    "hyb_skip_obdd": "minterm_tree_interned_merge_hyb_skip_obdd_nway2i" + SWITCHES,
    # Backlog item 65: the atom tree, a type over the leaf cap rebuilt with
    # whole-predicate tests instead of evaluated directly.
    "skip_obdd_capP": "minterm_tree_interned_merge_skip_obdd_capP_nway2i" + SWITCHES,
}
ITEM39_CONFIGS = ["tree", "skip", "obdd", "skip_obdd"]
# The item 39 families (gen_bool_families.py) and S9/S17's controls.
DEFAULT_QUERIES = [
    "taxis/or_*", "taxis/dnf_*", "taxis/cnf_*", "taxis/nest_*", "taxis/share_*",
    "taxis/indep_*", "smart_homes/dnf_*", "smart_homes/cnf_*", "smart_homes/share_*",
    "taxis/and_rare_04x4", "taxis/and_common_04x4", "taxis/floor_01", "taxis/str_eq_ladder_08",
]


def queries(patterns):
    """(dataset, query folder, query file) for every pattern."""
    out = []
    for pattern in patterns:
        parts = pattern.split("/")
        dataset, stem = parts[0], parts[-1]
        query_dir = parts[1] if len(parts) == 3 else "queries_optimization"
        folder = EXPERIMENTS / dataset / query_dir
        for path in sorted(folder.glob("*.txt")):
            if fnmatch.fnmatch(path.stem, stem):
                out.append((dataset, query_dir, path.name))
    return out


def path_diff(build_dir, dataset, query_dir, query, strategy):
    result = subprocess.run(
        [str(build_dir / "core_bench"), "--dataset", dataset, "--query-dir",
         query_dir, "--query", query, "--strategy", strategy,
         "--path-diff", BASELINE],
        capture_output=True, text=True, timeout=3600)
    lines = [l for l in result.stdout.splitlines() if l.startswith("{")]
    if result.returncode != 0 or not lines:
        return {"status": "error", "reason": (result.stderr.strip().splitlines() or ["?"])[-1]}
    return json.loads(lines[-1])


def structure(build_dir, dataset, query_dir, query, strategy):
    lines = tree_census.run_dump(build_dir, dataset, query_dir, query, strategy)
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


def one(build_dir, dataset, query_dir, query, name, strategy):
    row = {"dataset": dataset, "query_dir": query_dir, "query": query, "config": name,
           "strategy": strategy}
    diff = path_diff(build_dir, dataset, query_dir, query, strategy)
    row["status"] = diff.get("status")
    row["reason"] = diff.get("reason", "")
    if diff.get("status") == "ok":
        n = max(diff["event_count"], 1)
        # `tests` (item 6) counts every atom the tree evaluates; older binaries
        # only had `decisions`, the same thing for an atom tree.
        row.update({
            "events": diff["event_count"],
            "tree_mean": diff.get("tests", diff["decisions"]) / n,
            "tree_decisions_mean": diff["decisions"] / n,
            "tree_repeats_mean": diff.get("my_repeats", 0) / n,
            "baseline_mean": diff.get("other_tests", diff["other_decisions"]) / n,
            "baseline_repeats_mean": diff["other_repeats"] / n,
            "fewer": diff["shorter"], "equal": diff["equal"], "more": diff["longer"],
            "max_increase": diff["max_increase"], "max_decrease": diff["max_decrease"],
            "compile_s": diff.get("compile_s"),
        })
    row.update(structure(build_dir, dataset, query_dir, query, strategy))
    return row


def fmt(v, d=2):
    return "-" if v is None or v == "" else (f"{v:.{d}f}" if isinstance(v, float) else str(v))


def report(rows, configs):
    by_query = {}
    for r in rows:
        by_query.setdefault((r["dataset"], r["query_dir"], r["query"]), {})[r["config"]] = r
    leaves_of = "skip_obdd" if "skip_obdd" in configs else configs[-1]
    md = ["# Items 39 and 6: tests per event, minterm tree vs baseline", "",
          f"Both sides with `{SWITCHES}`. L̄ = mean tests per event over the whole "
          "dataset (the tree's path, the baseline's atoms after And/Or stop early). "
          "`more` = events on which the configuration tests more atoms than the "
          "baseline (worst increase in brackets). `rep` = the baseline's atoms "
          "evaluated again on the same event (shared atoms), per event.", "",
          "| query | baseline L̄ | rep | " + " | ".join(
              f"{c} L̄ | {c} more" for c in configs)
          + f" | leaves ({leaves_of}) | fallbacks ({leaves_of}) |",
          "|---|---|---|" + "---|---|" * len(configs) + "---|---|"]
    for (dataset, query_dir, query), by_config in by_query.items():
        any_ok = next((r for r in by_config.values() if r.get("status") == "ok"), None)
        prefix = "" if query_dir == "queries_optimization" else query_dir + "/"
        cells = [f"{dataset}/{prefix}{query.removesuffix('.txt')}",
                 fmt(any_ok and any_ok["baseline_mean"]),
                 fmt(any_ok and any_ok["baseline_repeats_mean"])]
        for c in configs:
            r = by_config.get(c, {})
            if r.get("status") != "ok":
                cells += ["err", "-"]
                continue
            total = r["events"]
            cells += [fmt(r["tree_mean"]),
                      f"{100 * r['more'] / total:.1f}% (+{r['max_increase']})" if r["more"]
                      else "0"]
        so = by_config.get(leaves_of, {})
        cells += [fmt(so.get("leaves")), so.get("direct_types") or "-"]
        md.append("| " + " | ".join(cells) + " |")
    md += item6_section(by_query, configs)
    errors = [r for r in rows if r.get("status") != "ok"]
    if errors:
        md += ["", "## Errors", ""] + [
            f"* {r['dataset']}/{r['query']} {r['config']}: {r['reason']}" for r in errors]
    return "\n".join(md) + "\n"


def item6_section(by_query, configs):
    """Per query, for each configuration: decisions and tests per event, the
    tree's own repeats (an atom evaluated again on the same event: what
    testing whole predicates pays for shared atoms), leaves and compile time."""
    md = ["", "## Decisions, tests, repeats, leaves, compile time", "",
          "Per configuration: `dec` = nodes walked per event, `L̄` = atoms "
          "evaluated per event (as above), `rep` = the tree's own repeated atoms per "
          "event, `leaves`, `s` = compile time of the query (seconds, the whole "
          "build).", "",
          "| query | " + " | ".join(f"{c} dec / L̄ / rep / leaves / s" for c in configs) + " |",
          "|---|" + "---|" * len(configs)]
    for (dataset, query_dir, query), by_config in by_query.items():
        prefix = "" if query_dir == "queries_optimization" else query_dir + "/"
        cells = [f"{dataset}/{prefix}{query.removesuffix('.txt')}"]
        for c in configs:
            r = by_config.get(c, {})
            if r.get("status") != "ok":
                cells.append("err")
                continue
            cells.append(" / ".join([fmt(r["tree_decisions_mean"]), fmt(r["tree_mean"]),
                                     fmt(r["tree_repeats_mean"]), fmt(r.get("leaves")),
                                     fmt(r.get("compile_s"))]))
        md.append("| " + " | ".join(cells) + " |")
    return md


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/Release-opt")
    parser.add_argument("--queries", nargs="+", default=DEFAULT_QUERIES)
    parser.add_argument("--configs", nargs="+", choices=list(CONFIGS), default=list(CONFIGS),
                        help="tree configurations to run (default: all; item 39's pass "
                             "was " + " ".join(ITEM39_CONFIGS) + ")")
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()

    work = [(d, qd, q, name, CONFIGS[name]) for d, qd, q in queries(args.queries)
            for name in args.configs]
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
    (args.out_dir / "TESTS.md").write_text(report(rows, args.configs))
    print(f"wrote {args.out_dir / 'TESTS.md'}")


if __name__ == "__main__":
    main()
