"""Search the minterm tree's atom order from event data, per query (backlog
items 20 and 57), and summarise how much it can shorten the walk.

For each query and each variant this runs `core_bench --order-search` once
(see src/tests/benchmarking/order_search.hpp for the search itself) and keeps:
  <out>/<dataset>__<query stem>__<TAG>.order  the order, for timing it later
                                              (tracy_runs.py --atom-order-dir
                                              with strategy ..._ord<TAG>)
  <out>/<dataset>__<query stem>__<TAG>.json   core_bench's report
A variant is TAG:SCORE:FRACTION. The defaults:
  T:tests:0.1  fewest tests per event, searched on the first 10% of the
               stream (what a deployment could do: learn on a prefix)
  O:tests:1.0  the same on the whole stream: the upper bound ("oracle")
  C:cost:0.1   lowest summed test cost per event (item 57), on the prefix

The summary (also written to <out>/ORDER_SEARCH.md) gives, per query and
variant, the mean tests per event over the whole stream (L̄) in discovery
order and in the order found, the change, and the same on the held-out rest
of the stream, so over-fitting to the prefix shows.

Usage:
  order_search.py --queries 'taxis/*' 'stocks/*' --query-dir queries \
      --out-dir results/order_search/real [--jobs 3] [--search-seconds 180]
  order_search.py --report <out dir>      # only re-print the summary
"""

import argparse
import json
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tracy_runs import REPO, expand_queries  # noqa: E402
from tree_vs_baseline import family, gmean  # noqa: E402

DEFAULT_STRATEGY = "minterm_tree_interned_merge_skip_obdd_nway2i+fold+ref+weak+lit"
DEFAULT_VARIANTS = ["T:tests:0.1", "O:tests:1.0", "C:cost:0.1"]


def parse_variant(text):
    tag, score, fraction = text.split(":")
    if not tag.isalpha() or not tag.isupper() or score not in ("tests", "cost"):
        sys.exit(f"bad variant {text!r}: want TAG:tests|cost:FRACTION, TAG in capitals")
    return tag, score, float(fraction)


def run_one(args, dataset, query, variant):
    tag, score, fraction = variant
    stem = f"{dataset}__{Path(query).stem}__{tag}"
    order_path = args.out_dir / f"{stem}.order"
    json_path = args.out_dir / f"{stem}.json"
    if json_path.exists() and not args.force:
        return stem, "cached"
    cmd = [str(args.build_dir / "core_bench"), "--dataset", dataset, "--query", query,
           "--query-dir", args.query_dir, "--strategy", args.strategy,
           "--order-search", score, "--train-fraction", str(fraction),
           "--search-seconds", str(args.search_seconds),
           "--order-out", str(order_path), "--out-json", str(json_path)]
    done = subprocess.run(cmd, capture_output=True, text=True)
    if done.returncode != 0:
        (args.out_dir / f"{stem}.err").write_text(done.stdout + done.stderr)
        return stem, f"failed ({done.returncode})"
    return stem, "ok"


def load(out_dir):
    """{(dataset, query, tag): report} from every .json in out_dir."""
    reports = {}
    for path in sorted(out_dir.glob("*__*__*.json")):
        dataset, stem, tag = path.stem.split("__")
        report = json.loads(path.read_text())
        # core_bench writes a report without "types" for a query it cannot
        # search (status "unsupported", e.g. PARTITION BY): nothing to summarise.
        if "types" in report:
            reports[(dataset, stem + ".txt", tag)] = report
    return reports


def weighted(report, key, which):
    """Mean over the query's types, weighted by their events: `key` of the
    discovery start or of the best order, field `which` (all / rest /
    tests_all)."""
    total = weight = 0.0
    for t in report["types"]:
        if t["skipped"] or t["best"] is None:
            continue
        s = t["best"] if key == "best" else t["starts"][0]
        value = s[which]
        n = t["train_events"] + t["rest_events"] if which != "rest" else t["rest_events"]
        if value is None or n == 0:
            continue
        total += value * n
        weight += n
    return total / weight if weight else None


def summarise(out_dir):
    reports = load(out_dir)
    lines = ["# Atom-order search (backlog items 20/57)", "",
             f"Reports in `{out_dir}`. L̄ = mean tests per event (an equality switch "
             "is one test); `cost` = mean summed atom cost per event, ns (item 57). "
             "`disc` = discovery order (as written), `found` = the order the search "
             "kept, `rest` = on the held-out part of the stream (after the training "
             "prefix). Change = found / disc - 1.", ""]
    tags = sorted({tag for _, _, tag in reports})
    for tag in tags:
        rows = sorted((d, q) for d, q, t in reports if t == tag)
        if not rows:
            continue
        sample = reports[(rows[0][0], rows[0][1], tag)]
        score = sample["order_search"]
        lines += [f"## {tag}: score {score}, training fraction {sample['train_fraction']}", "",
                  "| query | atoms | builds | budget hit | disc | found | change | "
                  "disc rest | found rest | change rest | L̄ disc | L̄ found |",
                  "|---|---|---|---|---|---|---|---|---|---|---|---|"]
        ratios, rest_ratios = {}, {}
        for d, q in rows:
            r = reports[(d, q, tag)]
            searched = [t for t in r["types"] if not t["skipped"]]
            atoms = "+".join(str(t["atoms"]) for t in r["types"])
            builds = sum(t["builds"] for t in r["types"])
            hit = any(t["budget_hit"] for t in r["types"])
            if not searched:
                lines.append(f"| {d}/{q} | {atoms} | 0 | - | - | - | - | - | - | - | - | - |")
                continue
            disc, found = weighted(r, "start", "all"), weighted(r, "best", "all")
            disc_rest, found_rest = weighted(r, "start", "rest"), weighted(r, "best", "rest")
            lt_disc = weighted(r, "start", "tests_all")
            lt_found = weighted(r, "best", "tests_all")

            def change(a, b):
                return None if not a or b is None else b / a - 1

            c, cr = change(disc, found), change(disc_rest, found_rest)
            ratios.setdefault(family(q), []).append(found / disc if disc else None)
            if cr is not None:
                rest_ratios.setdefault(family(q), []).append(found_rest / disc_rest)

            def f(v, pct=False):
                return "-" if v is None else (f"{100 * v:+.1f}%" if pct else f"{v:.3f}")

            lines.append(f"| {d}/{q} | {atoms} | {builds} | {'yes' if hit else ''} | "
                         f"{f(disc)} | {f(found)} | {f(c, True)} | {f(disc_rest)} | "
                         f"{f(found_rest)} | {f(cr, True)} | {f(lt_disc)} | {f(lt_found)} |")
        lines += ["", f"Per family (geomean of found / disc, whole stream; rest):", "",
                  "| family | queries | found / disc | rest |", "|---|---|---|---|"]
        for fam in sorted(ratios):
            g, gr = gmean(ratios[fam]), gmean(rest_ratios.get(fam, []))
            lines.append(f"| {fam} | {len(ratios[fam])} | {'-' if g is None else f'{g:.3f}'} | "
                         f"{'-' if gr is None else f'{gr:.3f}'} |")
        lines.append("")
    text = "\n".join(lines)
    (out_dir / "ORDER_SEARCH.md").write_text(text + "\n")
    print(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--queries", nargs="+", default=[])
    parser.add_argument("--query-dir", default="queries_optimization")
    parser.add_argument("--exclude", nargs="*", default=[])
    parser.add_argument("--strategy", default=DEFAULT_STRATEGY,
                        help="the tree strategy the order is searched for (no _ord)")
    parser.add_argument("--variants", nargs="+", default=DEFAULT_VARIANTS)
    parser.add_argument("--search-seconds", type=float, default=180)
    parser.add_argument("--jobs", type=int, default=3,
                        help="searches run at once (each is one core_bench, single-threaded)")
    parser.add_argument("--build-dir", type=Path, default=REPO / "build/Release-opt")
    parser.add_argument("--out-dir", type=Path)
    parser.add_argument("--force", action="store_true", help="redo searches already on disk")
    parser.add_argument("--report", type=Path, help="only summarise this directory")
    args = parser.parse_args()
    if args.report:
        summarise(args.report)
        return
    if not args.out_dir or not args.queries:
        sys.exit("--queries and --out-dir are required (or --report DIR)")
    args.out_dir.mkdir(parents=True, exist_ok=True)
    variants = [parse_variant(v) for v in args.variants]
    jobs = [(d, q, v) for d, q in expand_queries(args.queries, args.query_dir, set(args.exclude))
            for v in variants]
    print(f"{len(jobs)} searches, {args.jobs} at a time", flush=True)
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for stem, status in pool.map(lambda j: run_one(args, *j), jobs):
            print(f"  {stem}: {status}", flush=True)
    summarise(args.out_dir)


if __name__ == "__main__":
    main()
