"""The tree against the improved engine, per query, dataset and family (S12).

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

  .venv/bin/python tests/benchmark/tree_vs_baseline.py <S12 run dir> [--then DIR]

Writes S12_ANALYSIS.md into the run dir and prints it.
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


def summary_row(label, run, qs, tree=TREE, base=BASE):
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

    real = Run(load(args.run_dir / "s12_real" / "manifest.csv"))
    syn = Run(load(args.run_dir / "s12_syn" / "manifest.csv"))
    if not real.rows and not syn.rows:
        raise SystemExit(f"no ok S12 runs under {args.run_dir}")
    then_real = Run(load(args.then / "s8b_real_decomp" / "manifest.csv"))
    then_syn = Run(load(args.then / "s8c_corpus_decomp" / "manifest.csv"))

    md = ["# S12: the branch-walk tree against the improved engine\n",
          f"Source: `{args.run_dir}`. Every engine switch on (`{ALL}`). Speedup = "
          "baseline / tree (above 1: the tree is faster), from the minimum over repeats "
          "of ns per event. E = the whole run (plain), P-H = the predicate phase "
          "(predicate - calib; one H per query, the minimum over strategies, since "
          "H has no evaluator in it). Ties: within ±{TIE:.0%}. P-H summaries leave out "
          f"queries whose P-H is below {MIN_PH_NS} ns in either engine.\n"]

    # 1. Now (branch walk) vs then (select walk, S8 night), per dataset.
    md.append("## 1. The tree against the improved baseline, per dataset\n")
    for name, now, then in (("Real queries", real, then_real),
                            ("Synthetic corpus", syn, then_syn)):
        md.append(f"\n### {name}\n")
        md.append(SUMMARY_HEAD)
        datasets = sorted({d for d, _ in now.queries})
        for d in datasets + [None]:
            qs = [x for x in now.queries if d is None or x[0] == d]
            label = d or "**all**"
            md.append(summary_row(f"{label}, now (branch)", now, qs))
            if then.rows:
                tq = [x for x in qs if x in set(then.queries)]
                if tq:
                    if len(tq) < len(qs):
                        # New families since the S8 night: compare like for like.
                        md.append(summary_row(f"{label}, now, S8's {len(tq)} queries", now, tq))
                    md.append(summary_row(f"{label}, S8 night (select)", then, tq))

    # 2. Synthetic families: tree vs baseline now, and the walk's own gain.
    md.append("\n## 2. Synthetic families\n")
    md.append("Per family: geomean over its queries. `branch / select` is the "
              "tree's own P-H with the branch walk over the select walk, same night "
              "(below 1: the branch walk is faster). `S8 E` is the S8 night's E "
              "speedup for the same queries (select walk).\n")
    md.append("| family | queries | E speedup | P-H speedup | branch / select P-H | "
              "branch / select E | S8 E speedup |")
    md.append("|---|---|---|---|---|---|---|")
    fams = defaultdict(list)
    for d, q in syn.queries:
        fams[(d, family(q))].append((d, q))
    for (d, f), qs in sorted(fams.items()):
        e = gmean([speedup(syn.E(*x, BASE), syn.E(*x, TREE)) for x in qs])
        ph = gmean([speedup(syn.PH(*x, BASE), syn.PH(*x, TREE)) for x in qs
                    if (syn.PH(*x, BASE) or 0) >= MIN_PH_NS
                    and (syn.PH(*x, TREE) or 0) >= MIN_PH_NS])
        bs_ph = gmean([(syn.PH(*x, TREE) / syn.PH(*x, SELECT))
                       if (syn.PH(*x, TREE) or 0) >= MIN_PH_NS
                       and (syn.PH(*x, SELECT) or 0) >= MIN_PH_NS else None for x in qs])
        bs_e = gmean([(syn.E(*x, TREE) / syn.E(*x, SELECT))
                      if syn.E(*x, TREE) and syn.E(*x, SELECT) else None for x in qs])
        then_e = gmean([speedup(then_syn.E(*x, BASE), then_syn.E(*x, TREE)) for x in qs])
        md.append(f"| {d}/{f} | {len(qs)} | {fmt(e)} | {fmt(ph)} | {fmt(bs_ph)} | "
                  f"{fmt(bs_e)} | {fmt(then_e)} |")

    # 3. Real queries, one by one.
    md.append("\n## 3. Real queries, one by one\n")
    md.append("| query | E baseline | E tree | E speedup | S8 E speedup | P-H baseline | "
              "P-H tree | P-H speedup |")
    md.append("|---|---|---|---|---|---|---|---|")
    for d, q in real.queries:
        eb, et = real.E(d, q, BASE), real.E(d, q, TREE)
        pb, pt = real.PH(d, q, BASE), real.PH(d, q, TREE)
        then_e = speedup(then_real.E(d, q, BASE), then_real.E(d, q, TREE))
        md.append(f"| {d}/{q} | {fmt(eb, 1)} | {fmt(et, 1)} | {fmt(speedup(eb, et))} | "
                  f"{fmt(then_e)} | {fmt(pb, 1)} | {fmt(pt, 1)} | {fmt(speedup(pb, pt))} |")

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
        # ~60 ns); a spread between strategies moves P-H, not E.
        for d, q in run.queries:
            hs = [run.m(d, q, s, "calib") for s in (BASE, TREE, SELECT)]
            hs = [h for h in hs if h is not None]
            if len(hs) > 1 and max(hs) - min(hs) > 8:
                checks.append(f"WARN {name} {d}/{q}: H differs across strategies "
                              f"({', '.join(fmt(h, 1) for h in hs)} ns): process layout, "
                              "item 34; P-H uses the minimum")
    ratio = probe_ratio(args.run_dir, args.then) if then_real.rows or then_syn.rows else None
    md.append("\n## 4. Checks\n")
    md.append("\n".join(f"* {c}" for c in checks) if checks else
              "* bitset checksums and match counts identical across strategies; "
              "H consistent across strategies")
    md.append(f"\nProbe ratio (this night / {args.then.name}): {fmt(ratio, 3)}. "
              f"{len(real.rows) + len(syn.rows)} ok runs read.")

    text = "\n".join(md) + "\n"
    (args.run_dir / "S12_ANALYSIS.md").write_text(text)
    print(text)


if __name__ == "__main__":
    main()
