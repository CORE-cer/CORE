"""The tree against the baseline, per query, dataset and family (S12, S13).

S12 (backlog item 62, run_overnight.sh) times, with every engine switch on,
the baseline and the minterm tree (minterm_tree_interned_merge, branch walk:
the default since 2026-12-04) on the real queries (s12_real) and the
synthetic corpus (s12_syn, which also has the select walk, `_select`), with
three methods: plain (E: the whole run), predicate (P) and calib (H). P - H
is the predicate phase alone (guides/benchmarking/09-replay-decomposition.md);
H is taken once per query, the minimum over strategies (see Run.H).

Speedup = baseline time / tree time, so above 1 the tree is faster. Every
number is the minimum over repeats (the estimator used since item 26), ns per
event.

With --then <night dir> (default: the S8 night, 20261130_s7s8), the same
ratios are computed for that night's improved regime (s8b_real_decomp,
s8c_corpus_decomp), when the tree still used the select walk, so the two
stories sit side by side; both are same-night ratios, so no probe scaling is
needed for them. The probe ratio between the nights is printed for absolute
comparisons.

S13 (S8b and S8c again, backlog item 62) has both regimes, today's engine
(no switch) and the improved engine (every switch), with the short-circuit
tree minterm_tree_interned_merge_skip_obdd; the S8 night's tree was plain
minterm_tree_interned_merge, so its brackets compare the whole tree as it
was with the whole tree as it is (walk and short-circuit together). The stage
is recognised by the subdirectories present in the run dir.

  .venv/bin/python tests/benchmark/tree_vs_baseline.py <run dir> [--then DIR]

Writes S12_ANALYSIS.md or S13_ANALYSIS.md into the run dir and prints it.
"""

import argparse
import csv
import math
import re
import statistics as st
import sys
from collections import defaultdict
from pathlib import Path

ALL = "+fold+ref+weak"
BASE = "baseline" + ALL
TREE = "minterm_tree_interned_merge" + ALL
SELECT = "minterm_tree_interned_merge_select" + ALL
T13 = "minterm_tree_interned_merge_skip_obdd"
# Per stage: its subdirectories and its regimes, each (name, baseline, tree
# now, tree on the S8 night).
STAGES = {
    "S12": {"real": "s12_real", "syn": "s12_syn",
            "regimes": [("improved engine", BASE, TREE, TREE)]},
    "S13": {"real": "s13_real_decomp", "syn": "s13_corpus_decomp",
            "regimes": [("today's engine", "baseline", T13, "minterm_tree_interned_merge"),
                        ("improved engine", BASE, T13 + ALL, TREE)]},
}
TIE = 0.02  # |speedup - 1| below this counts as a tie
# P - H ratios are unstable when the predicate phase is tiny; such queries are
# left out of the P - H summaries (still listed per query).
MIN_PH_NS = 2.0
FAMILY = re.compile(r"^(.*?)_\d+(?:x\d+)?(_guard)?\.txt$")


def load(manifest):
    rows = []
    if manifest.exists():
        for r in csv.DictReader(open(manifest)):
            if r.get("status") == "ok" and r.get("event_count"):
                rows.append(r)
    return rows


def times(rows):
    """{(dataset, query, strategy, method): [ns/event per repeat]}"""
    out = defaultdict(list)
    for r in rows:
        out[(r["dataset"], r["query"], r["strategy"], r["method"])].append(
            float(r["loop_s"]) * 1e9 / int(r["event_count"]))
    return out


class Run:
    def __init__(self, rows):
        self.rows = rows
        self.t = times(rows)
        self.queries = sorted({(r["dataset"], r["query"]) for r in rows})

    def m(self, d, q, s, method):
        v = self.t.get((d, q, s, method))
        return min(v) if v else None

    def E(self, d, q, s):
        return self.m(d, q, s, "plain")

    def H(self, d, q):
        """One H per query: the minimum over every strategy and repeat.

        H (calib = w + r + s) contains no evaluator, so it is the same for
        every strategy by construction; when strategies disagree it is the
        process layout (item 34: ~49 vs ~60-80 ns per process), not the
        engine. Subtracting each strategy's own H would let one slow-layout
        calib process move that engine's P - H by 10-30 ns."""
        hs = [min(v) for (dd, qq, _, method), v in self.t.items()
              if dd == d and qq == q and method == "calib"]
        return min(hs) if hs else None

    def PH(self, d, q, s):
        p, h = self.m(d, q, s, "predicate"), self.H(d, q)
        return None if p is None or h is None else p - h


def speedup(base, tree):
    if base is None or tree is None or tree <= 0:
        return None
    return base / tree


def gmean(xs):
    xs = [x for x in xs if x is not None and x > 0]
    return math.exp(sum(math.log(x) for x in xs) / len(xs)) if xs else None


def fmt(v, d=2):
    return "-" if v is None else f"{v:.{d}f}"


def family(q):
    m = FAMILY.match(q)
    return (m.group(1) + (m.group(2) or "")) if m else q.removesuffix(".txt")


def summary_row(label, run, qs, tree, base):
    e = [speedup(run.E(d, q, base), run.E(d, q, tree)) for d, q in qs]
    ph = [speedup(run.PH(d, q, base), run.PH(d, q, tree)) for d, q in qs
          if (run.PH(d, q, base) or 0) >= MIN_PH_NS and (run.PH(d, q, tree) or 0) >= MIN_PH_NS]
    e = [x for x in e if x is not None]
    ph = [x for x in ph if x is not None]
    wins = sum(x > 1 + TIE for x in e)
    losses = sum(x < 1 - TIE for x in e)
    return (f"| {label} | {len(e)} | {fmt(gmean(e))} | {fmt(st.median(e) if e else None)} | "
            f"{fmt(min(e) if e else None)} - {fmt(max(e) if e else None)} | "
            f"{wins} / {len(e) - wins - losses} / {losses} | {fmt(gmean(ph))} | "
            f"{fmt(st.median(ph) if ph else None)} | {len(ph)} |")


SUMMARY_HEAD = ("| group | queries | E speedup geomean | E median | E range | "
                "E wins / ties / losses | P-H speedup geomean | P-H median | P-H queries |\n"
                "|---|---|---|---|---|---|---|---|---|")


def probe_ratio(now_dir, then_dir):
    sys.path.insert(0, str(Path(__file__).parent))
    import decompose  # noqa: E402  (same directory)
    return decompose.probe_ratio(now_dir, then_dir)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("run_dir", type=Path)
    ap.add_argument("--then", type=Path,
                    default=Path("tests/benchmark/results/overnight/20261130_s7s8"))
    args = ap.parse_args()

    stage = next((k for k, c in STAGES.items()
                  if (args.run_dir / c["real"]).exists() or (args.run_dir / c["syn"]).exists()),
                 None)
    if stage is None:
        raise SystemExit(f"no S12 or S13 run under {args.run_dir}")
    cfg = STAGES[stage]
    real = Run(load(args.run_dir / cfg["real"] / "manifest.csv"))
    syn = Run(load(args.run_dir / cfg["syn"] / "manifest.csv"))
    then_real = Run(load(args.then / "s8b_real_decomp" / "manifest.csv"))
    then_syn = Run(load(args.then / "s8c_corpus_decomp" / "manifest.csv"))
    has_select = any(r["strategy"] == SELECT for r in syn.rows)
    strategies = sorted({r["strategy"] for r in real.rows + syn.rows})

    md = [f"# {stage}: the branch-walk tree against the baseline\n",
          f"Source: `{args.run_dir}`. Strategies: {', '.join(f'`{x}`' for x in strategies)}. "
          "Speedup = baseline / tree (above 1: the tree is faster), from the minimum over "
          "repeats of ns per event. E = the whole run (plain), P-H = the predicate phase "
          "(predicate - calib; one H per query, the minimum over strategies, since "
          "H has no evaluator in it). "
          f"Ties: within ±{TIE:.0%}. P-H summaries leave out "
          f"queries whose P-H is below {MIN_PH_NS} ns in either engine. Brackets / `S8` "
          f"columns: the S8 night (`{args.then.name}`, select walk"
          + (", tree without short-circuit" if stage == "S13" else "") + "), same queries.\n"]

    for regime, base, tree, then_tree in cfg["regimes"]:
        md.append(f"## {regime.capitalize()}: `{base}` vs `{tree}`\n")
        # 1. Now vs then, per dataset.
        md.append("### 1. Per dataset\n")
        for name, now, then in (("Real queries", real, then_real),
                                ("Synthetic corpus", syn, then_syn)):
            md.append(f"\n#### {name}\n")
            md.append(SUMMARY_HEAD)
            datasets = sorted({d for d, _ in now.queries})
            for d in datasets + [None]:
                qs = [x for x in now.queries if d is None or x[0] == d]
                label = d or "**all**"
                md.append(summary_row(f"{label}, now", now, qs, tree, base))
                if then.rows:
                    tq = [x for x in qs if x in set(then.queries)]
                    if tq:
                        if len(tq) < len(qs):
                            # New families since the S8 night: compare like for like.
                            md.append(summary_row(f"{label}, now, S8's {len(tq)} queries",
                                                  now, tq, tree, base))
                        md.append(summary_row(f"{label}, S8 night", then, tq, then_tree, base))

        # 2. Synthetic families.
        md.append("\n### 2. Synthetic families\n")
        md.append("Per family: geomean over its queries. `S8 E` is the S8 night's E speedup "
                  "for the same queries"
                  + (". `branch / select` is the tree's own time with the branch walk over "
                     "the select walk, same night (below 1: the branch walk is faster)"
                     if has_select and tree == TREE else "") + ".\n")
        cols = ["E speedup", "P-H speedup"]
        if has_select and tree == TREE:
            cols += ["branch / select P-H", "branch / select E"]
        cols.append("S8 E speedup")
        md.append("| family | queries | " + " | ".join(cols) + " |")
        md.append("|---|---|" + "---|" * len(cols))
        fams = defaultdict(list)
        for d, q in syn.queries:
            fams[(d, family(q))].append((d, q))
        for (d, f), qs in sorted(fams.items()):
            vals = [gmean([speedup(syn.E(*x, base), syn.E(*x, tree)) for x in qs]),
                    gmean([speedup(syn.PH(*x, base), syn.PH(*x, tree)) for x in qs
                           if (syn.PH(*x, base) or 0) >= MIN_PH_NS
                           and (syn.PH(*x, tree) or 0) >= MIN_PH_NS])]
            if has_select and tree == TREE:
                vals.append(gmean([(syn.PH(*x, TREE) / syn.PH(*x, SELECT))
                                   if (syn.PH(*x, TREE) or 0) >= MIN_PH_NS
                                   and (syn.PH(*x, SELECT) or 0) >= MIN_PH_NS else None
                                   for x in qs]))
                vals.append(gmean([(syn.E(*x, TREE) / syn.E(*x, SELECT))
                                   if syn.E(*x, TREE) and syn.E(*x, SELECT) else None
                                   for x in qs]))
            vals.append(gmean([speedup(then_syn.E(*x, base), then_syn.E(*x, then_tree))
                               for x in qs]))
            md.append(f"| {d}/{f} | {len(qs)} | " + " | ".join(fmt(v) for v in vals) + " |")

        # 3. Real queries, one by one.
        md.append("\n### 3. Real queries, one by one\n")
        md.append("| query | E baseline | E tree | E speedup | S8 E speedup | P-H baseline | "
                  "P-H tree | P-H speedup |")
        md.append("|---|---|---|---|---|---|---|---|")
        for d, q in real.queries:
            eb, et = real.E(d, q, base), real.E(d, q, tree)
            pb, pt = real.PH(d, q, base), real.PH(d, q, tree)
            then_e = speedup(then_real.E(d, q, base), then_real.E(d, q, then_tree))
            md.append(f"| {d}/{q} | {fmt(eb, 1)} | {fmt(et, 1)} | {fmt(speedup(eb, et))} | "
                      f"{fmt(then_e)} | {fmt(pb, 1)} | {fmt(pt, 1)} | {fmt(speedup(pb, pt))} |")
        md.append("")

    # 4. Checks.
    checks = []
    for name, run in (("real", real), ("syn", syn)):
        sums = defaultdict(set)
        for r in run.rows:
            if r.get("bitset_checksum"):
                sums[(r["dataset"], r["query"])].add(r["bitset_checksum"])
        for k, v in sums.items():
            if len(v) > 1:
                checks.append(f"FAIL {name} {k}: bitset checksum differs across strategies")
        matches = defaultdict(set)
        for r in run.rows:
            if r["method"] == "plain":
                matches[(r["dataset"], r["query"])].add(r["matches"])
        for k, v in matches.items():
            if len(v) > 1:
                checks.append(f"FAIL {name} {k}: match count differs across strategies: {v}")
        # Item 34: a calib process can land on a different layout (H ~49 vs
        # ~60-80 ns); a spread between strategies moves P-H, not E.
        for d, q in run.queries:
            hs = [run.m(d, q, s, "calib") for s in strategies]
            hs = [h for h in hs if h is not None]
            if len(hs) > 1 and max(hs) - min(hs) > 8:
                checks.append(f"WARN {name} {d}/{q}: H differs across strategies "
                              f"({', '.join(fmt(h, 1) for h in hs)} ns): process layout, "
                              "item 34; P-H uses the minimum")
    ratio = probe_ratio(args.run_dir, args.then) if then_real.rows or then_syn.rows else None
    md.append("## Checks\n")
    md.append("\n".join(f"* {c}" for c in checks) if checks else
              "* bitset checksums and match counts identical across strategies; "
              "H consistent across strategies")
    md.append(f"\nProbe ratio (this night / {args.then.name}): {fmt(ratio, 3)}. "
              f"{len(real.rows) + len(syn.rows)} ok runs read.")

    text = "\n".join(md) + "\n"
    (args.run_dir / f"{stage}_ANALYSIS.md").write_text(text)
    print(text)


if __name__ == "__main__":
    main()
