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

S9, S7 and S8a again with the branch walk (night of 2026-12-04) are compared
with their own select-walk nights (20261203_s9, 20261130_s7s8); S9 per tree
option, S8a per switch set (its tree is _skip_obdd now, plain _merge then).

S14 (backlog item 55, the +lit engine switch) runs in three parts, each in
its own run dir. S14b (s14_real) and S14c (s14_syn) are S13's queries with
today's baseline and, with every switch, the baseline and S13's tree, each
with and without +lit; their `then` is the S13 night (20261204_s13). Besides
the three regimes (today's engine, the improved engine, the improved engine
with +lit), two "regimes" compare an engine with itself: `X+fold+ref+weak` vs
`X+fold+ref+weak+lit`, so their speedup is +lit's gain for that engine. S14a
(s14a_sh, s14a_tx, s14a_perf*) is the cost of one test: P - H, walk_eval and
hardware counters per query, with and without +lit (S14A_ANALYSIS.md).

S15 (backlog item 37, the equality switch `_nway<k>`) also runs in three
parts: S15a (s15a_syn, the families the switch targets), S15b (s15_real) and
S15c (s15_syn). Configs: today's baseline, the baseline and S14's tree with
every switch and +lit, and that tree with _nway2 and _nway4. `then` is the S14
run of the same queries, whose tree is the same one without the switch.

S16 (item 37's follow-up, `_nway<k>i`: integer chains only) has the same three
parts and queries (s16a_syn, s16_real, s16_syn). Configs: the baseline and
S14's tree with every switch and +lit, and that tree with _nway2 and _nway2i.
`then` is the S15 run of the same queries (same baseline, tree and _nway2).

S17 (backlog items 20/57, the atom order found from event data by
order_search.py) has s17a_syn (the families an order can change), s17_real
and s17_today (the real queries in today's engine, stage "S17c"). Configs:
the baseline and S16's tree _nway2i with every switch and +lit, and that
tree in the orders _ordT, _ordC and _ordO.

S18 (backlog item 39, complex predicates) has s18a_taxis and s18b_homes (the
AND/OR families of gen_bool_families.py, stages "S18a" and "S18b"). Configs:
in the improved engine the baseline and minterm_tree_interned_merge_nway2i
without short-circuit, with _skip, _obdd and _skip_obdd; in today's engine the
baseline and the _skip_obdd tree.

S19 (backlog item 6, the tree split on whole predicates) has s19a_families
(S18's queries of both datasets) and s19b_real (the real queries). Configs, in
the improved engine: the baseline, the atom tree with _skip_obdd, and the
split trees _pred, _hyb_skip_obdd (s19b_real: the one chosen,
S19_SPLIT); in today's engine the baseline (s19b_real). Besides each tree
against the baseline, each split tree against the atom tree.

S20 (backlog item 65, the leaf-cap fallback) has s20a_capped (the 7 families
whose atom tree hits the cap, plus four controls) and s20b_real (the real
queries). Configs, improved engine: the baseline, the atom tree with
_skip_obdd (capped types evaluated directly, now through the baseline-like
direct plan), the same with _capP (capped types rebuilt with whole
predicates) and _pred (s20a_capped). `then` columns are S19, whose direct
path predates the plan.

S22 (backlog item 68, the equal-subtree reduction) has s22a_families (the
synthetic families where the census saw R2 remove a test, plus controls) and
s22b_real (the real taxis queries). Configs, improved engine: the baseline,
the tree _skip_obdd with and without _full, with _dag (s22a), _skip with and
without _full (s22a), and _full alone with interned strings and without
(minterm_tree_full); today's baseline too. Besides each tree against the
baseline, _full's own gain on each tree, _dag against _full, and solver-free
_full_skip against _skip_obdd. `then` is S20, for the probe ratio only.

  .venv/bin/python tests/benchmark/tree_vs_baseline.py <run dir> [--then DIR]

Analyses every stage found in the run dir; writes <stage>_ANALYSIS.md for each
and prints it.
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
TM = "minterm_tree_interned_merge"
S8_NIGHT = "tests/benchmark/results/overnight/20261130_s7s8"
S9_NIGHT = "tests/benchmark/results/overnight/20261203_s9"
S13_NIGHT = "tests/benchmark/results/overnight/20261204_s13"
LIT = ALL + "+lit"  # item 55: +lit refines +weak, so it comes with every switch
S14B_NIGHT = "tests/benchmark/results/overnight/20261205_s14b"
S14C_NIGHT = "tests/benchmark/results/overnight/20261205_s14c"
# Item 37: S14's tree with the equality switch for chains of 2+ and 4+ tests.
NWAY2 = T13 + "_nway2" + LIT
NWAY4 = T13 + "_nway4" + LIT
S15_REGIMES = [("today's engine (tree with +lit and the switch from 2)", "baseline", NWAY2,
                T13 + LIT),
               ("improved engine with +lit, no switch", "baseline" + LIT, T13 + LIT, T13 + LIT),
               ("improved engine with +lit, switch from 2", "baseline" + LIT, NWAY2, T13 + LIT),
               ("improved engine with +lit, switch from 4", "baseline" + LIT, NWAY4, T13 + LIT),
               ("the switch's gain on the tree, from 2 (speedup = without / with)",
                T13 + LIT, NWAY2, None),
               ("the switch's gain on the tree, from 4 (speedup = without / with)",
                T13 + LIT, NWAY4, None)]
# Item 37's follow-up: the switch on integer chains only (strings stay tests).
NWAY2I = T13 + "_nway2i" + LIT
S15A_NIGHT = "tests/benchmark/results/overnight/20261206_s15a"
S15B_NIGHT = "tests/benchmark/results/overnight/20261206_s15b"
S16_REGIMES = [("improved engine with +lit, no switch", "baseline" + LIT, T13 + LIT, T13 + LIT),
               ("improved engine with +lit, switch from 2 (every chain)", "baseline" + LIT,
                NWAY2, NWAY2),
               ("improved engine with +lit, switch from 2 (integer chains only)",
                "baseline" + LIT, NWAY2I, None),
               ("the integer-only switch's gain on the tree (speedup = without / with)",
                T13 + LIT, NWAY2I, None),
               ("integer-only against every chain (speedup = _nway2 / _nway2i)",
                NWAY2, NWAY2I, None)]
# S17 (items 20/57): the atom order found from event data (order_search.py),
# on S16's best tree. _ordT: fewest tests per event on a 10% prefix; _ordC:
# lowest summed test cost on the prefix; _ordO: fewest tests on the whole
# stream (the upper bound).
S16B_NIGHT = "tests/benchmark/results/overnight/20261211_s16b"
ORD = {tag: T13 + "_nway2i_ord" + tag + LIT for tag in "TCO"}
S17_REGIMES = [("improved engine with +lit, tree _nway2i in discovery order", "baseline" + LIT,
                NWAY2I, NWAY2I)]
for _tag, _what in (("T", "fewest tests, 10% prefix"), ("C", "lowest cost, 10% prefix"),
                    ("O", "fewest tests, whole stream")):
    S17_REGIMES.append((f"improved engine with +lit, order _ord{_tag} ({_what})",
                        "baseline" + LIT, ORD[_tag], None))
for _tag in "TCO":
    S17_REGIMES.append((f"the order's own gain, _ord{_tag} (speedup = discovery / ordered)",
                        NWAY2I, ORD[_tag], None))
S17_REGIMES.append(("cost against count (speedup = _ordT / _ordC)", ORD["T"], ORD["C"], None))
T17_TODAY = T13 + "_nway2i"
S17C_REGIMES = [("today's engine, tree _nway2i in discovery order", "baseline", T17_TODAY, None),
                ("today's engine, order _ordT", "baseline", T17_TODAY + "_ordT", None),
                ("today's engine, the order's own gain (speedup = discovery / _ordT)",
                 T17_TODAY, T17_TODAY + "_ordT", None)]
# S18 (item 39): the AND/OR families (gen_bool_families.py), the tree with
# each short-circuit option. `then` is S17a, for the probe ratio only.
S17A_NIGHT = "tests/benchmark/results/overnight/20261212_s17a"
MERGE18 = "minterm_tree_interned_merge"
M18 = MERGE18 + "_nway2i"  # no short-circuit
SC18 = {name: MERGE18 + suffix + "_nway2i" for name, suffix in
        (("skip", "_skip"), ("obdd", "_obdd"), ("skip_obdd", "_skip_obdd"))}
S18_REGIMES = [("improved engine with +lit, tree without short-circuit", "baseline" + LIT,
                M18 + LIT, None)]
for _name, _tree in SC18.items():
    S18_REGIMES.append((f"improved engine with +lit, tree with _{_name}", "baseline" + LIT,
                        _tree + LIT, None))
for _name, _tree in SC18.items():
    S18_REGIMES.append((f"the short-circuit's own gain, _{_name} (speedup = without / with)",
                        M18 + LIT, _tree + LIT, None))
S18_REGIMES.append(("today's engine, tree with _skip_obdd", "baseline", SC18["skip_obdd"], None))
# S19 (item 6): the tree split on whole predicates (_pred, _hyb) against the
# baseline and against the atom tree with _skip_obdd (S18's best). `then` is
# the S18 night, for the probe ratio only. A config a stage did not run shows
# as "-".
S18_NIGHT = "tests/benchmark/results/overnight/20261212_s18"
ATOMS19 = MERGE18 + "_skip_obdd_nway2i" + LIT
SPLIT19 = {name: MERGE18 + suffix + "_nway2i" + LIT for name, suffix in
           (("pred", "_pred"), ("hyb_skip_obdd", "_hyb_skip_obdd"))}
S19_REGIMES = [("improved engine with +lit, atom tree with _skip_obdd", "baseline" + LIT,
                ATOMS19, None)]
for _name, _tree in SPLIT19.items():
    S19_REGIMES.append((f"improved engine with +lit, split tree _{_name}", "baseline" + LIT,
                        _tree, None))
for _name, _tree in SPLIT19.items():
    S19_REGIMES.append((f"split _{_name} against the atom tree _skip_obdd "
                        "(speedup = atoms / split)", ATOMS19, _tree, None))
for _name, _tree in SPLIT19.items():
    S19_REGIMES.append((f"today's baseline against split _{_name} (improved engine)",
                        "baseline", _tree, None))
# S20 (item 65): the leaf-cap fallback. `then` is the S19 night (the direct
# path before item 65's plan; s19a_families holds S20a's queries too).
S19_NIGHT = "tests/benchmark/results/overnight/20261213_s19"
CAP20 = MERGE18 + "_skip_obdd_capP_nway2i" + LIT
S20_REGIMES = [
    ("improved engine with +lit, atom tree _skip_obdd (capped types direct)",
     "baseline" + LIT, ATOMS19, ATOMS19),
    ("improved engine with +lit, atom tree _skip_obdd_capP (capped types whole predicates)",
     "baseline" + LIT, CAP20, None),
    ("_capP against the direct fallback (speedup = direct / capP)", ATOMS19, CAP20, None),
    ("improved engine with +lit, split tree _pred", "baseline" + LIT, SPLIT19["pred"],
     SPLIT19["pred"]),
]
# S22 (item 68): equal subtrees removed (_full) or also shared (_dag). `then`
# is the S20 night, for the probe ratio only.
S20_NIGHT = "tests/benchmark/results/overnight/20261214_s20"
SKIP22 = MERGE18 + "_skip_nway2i" + LIT
FULL22 = {"full_skip_obdd": MERGE18 + "_full_skip_obdd_nway2i" + LIT,
          "dag_skip_obdd": MERGE18 + "_dag_skip_obdd_nway2i" + LIT,
          "full_skip": MERGE18 + "_full_skip_nway2i" + LIT,
          "full": MERGE18 + "_full_nway2i" + LIT,
          "plain_full": "minterm_tree_full_nway2i" + LIT}
S22_REGIMES = [
    ("improved engine with +lit, tree _skip_obdd (today's full tree)", "baseline" + LIT,
     ATOMS19, None),
    ("improved engine with +lit, tree _full_skip_obdd", "baseline" + LIT,
     FULL22["full_skip_obdd"], None),
    ("improved engine with +lit, tree _dag_skip_obdd (shared walk)", "baseline" + LIT,
     FULL22["dag_skip_obdd"], None),
    ("improved engine with +lit, tree _skip", "baseline" + LIT, SKIP22, None),
    ("improved engine with +lit, tree _full_skip", "baseline" + LIT, FULL22["full_skip"], None),
    ("improved engine with +lit, tree _full alone (interned strings)", "baseline" + LIT,
     FULL22["full"], None),
    ("improved engine with +lit, tree _full alone, strings not interned (minterm_tree_full)",
     "baseline" + LIT, FULL22["plain_full"], None),
    ("_full's own gain on _skip_obdd (speedup = without / with)", ATOMS19,
     FULL22["full_skip_obdd"], None),
    ("_full's own gain on _skip (speedup = without / with)", SKIP22, FULL22["full_skip"], None),
    ("_dag against _full, both _skip_obdd (speedup = full / dag)", FULL22["full_skip_obdd"],
     FULL22["dag_skip_obdd"], None),
    ("solver-free _full_skip against _skip_obdd (speedup = skip_obdd / full_skip)", ATOMS19,
     FULL22["full_skip"], None),
    ("today's baseline against the tree _full_skip_obdd (improved engine)", "baseline",
     FULL22["full_skip_obdd"], None),
]
# Per stage: its subdirectories ("real", "syn"; either may be missing), the
# select-walk night it is compared with and that night's subdirectories, and
# its regimes, each (name, baseline, tree now, tree on that night).
STAGES = {
    "S12": {"real": "s12_real", "syn": "s12_syn", "then": S8_NIGHT,
            "then_real": "s8b_real_decomp", "then_syn": "s8c_corpus_decomp",
            "regimes": [("improved engine", BASE, TREE, TREE)]},
    "S13": {"real": "s13_real_decomp", "syn": "s13_corpus_decomp", "then": S8_NIGHT,
            "then_real": "s8b_real_decomp", "then_syn": "s8c_corpus_decomp",
            "regimes": [("today's engine", "baseline", T13, TM),
                        ("improved engine", BASE, T13 + ALL, TREE)]},
    # S9, S7 and S8a again with the branch walk (item 62, night of
    # 2026-12-04): same strategy names as their select-walk nights, except
    # S8a's tree (now _skip_obdd, then plain _merge).
    "S9": {"real": "s9_real_decomp", "syn": "s9_and_decomp", "then": S9_NIGHT,
           "then_real": "s9_real_decomp", "then_syn": "s9_and_decomp",
           "regimes": [("today's engine", "baseline", TM, TM),
                       ("today's engine, short-circuit", "baseline", T13, T13)]
           + [(f"improved engine, tree{v or ''}", BASE, TM + (v or "") + ALL,
               TM + (v or "") + ALL) for v in (None, "_skip", "_obdd", "_skip_obdd")]},
    "S7": {"real": None, "syn": "s7_arith_decomp", "then": S8_NIGHT,
           "then_real": None, "then_syn": "s7_arith_decomp",
           "regimes": [("today's engine", "baseline", "minterm_tree", "minterm_tree"),
                       ("improved engine", BASE, "minterm_tree" + ALL, "minterm_tree" + ALL)]},
    "S8a": {"real": "s8a_ablation_real_decomp", "syn": "s8a_ablation_decomp",
            "then": S8_NIGHT, "then_real": "s8a_ablation_real_decomp",
            "then_syn": "s8a_ablation_decomp",
            "regimes": [(f"switches {sw or 'none'}", "baseline" + sw, T13 + sw, TM + sw)
                        for sw in ("", "+fold", "+ref", "+weak", "+fold+ref", ALL)]},
    # Item 55 (+lit). `then` is S13 (same tree, same queries, no +lit). The
    # last two compare one engine with and without +lit: "baseline" is the
    # engine without it, "tree" the same engine with it.
    "S14": {"real": "s14_real", "syn": "s14_syn", "then": S13_NIGHT,
            "then_real": "s13_real_decomp", "then_syn": "s13_corpus_decomp",
            "regimes": [("today's engine (tree with +lit)", "baseline", T13 + LIT, T13),
                        ("improved engine", BASE, T13 + ALL, T13 + ALL),
                        ("improved engine with +lit", "baseline" + LIT, T13 + LIT, None),
                        ("+lit's gain on the baseline (speedup = without / with)",
                         BASE, "baseline" + LIT, None),
                        ("+lit's gain on the tree (speedup = without / with)",
                         T13 + ALL, T13 + LIT, None)]},
    # Item 37 (the equality switch, _nway<k>). S15b/S15c compare with the S14
    # runs of the same queries (real in s14b, synthetic in s14c), S15a with
    # s14c; the `then` tree is S14's tree with +lit, i.e. the same tree
    # without the switch. The last two compare the tree with itself.
    "S15": {"real": "s15_real", "syn": "s15_syn", "then": S14B_NIGHT,
            "then_real": "s14_real", "then_syn": "../20261205_s14c/s14_syn",
            "regimes": S15_REGIMES},
    "S15a": {"real": None, "syn": "s15a_syn", "then": S14C_NIGHT,
             "then_real": None, "then_syn": "s14_syn",
             "regimes": S15_REGIMES},
    # Item 37's follow-up (_nway2i). `then` is S15 on the same queries: S16b
    # with s15b, S16c with s15c, S16a with s15a.
    "S16": {"real": "s16_real", "syn": "s16_syn", "then": S15B_NIGHT,
            "then_real": "s15_real", "then_syn": "../20261206_s15c/s15_syn",
            "regimes": S16_REGIMES},
    "S16a": {"real": None, "syn": "s16a_syn", "then": S15A_NIGHT,
             "then_real": None, "then_syn": "s15a_syn",
             "regimes": S16_REGIMES},
    # Items 20/57 (atom order from data). `then` is S16b, whose _nway2i is the
    # same tree in discovery order.
    "S17": {"real": "s17_real", "syn": "s17a_syn", "then": S16B_NIGHT,
            "then_real": "s16_real", "then_syn": None, "regimes": S17_REGIMES},
    "S17c": {"real": "s17_today", "syn": None, "then": S16B_NIGHT,
             "then_real": None, "then_syn": None, "regimes": S17C_REGIMES},
    # Item 39 (complex predicates): synthetic only, one entry per dataset.
    "S18a": {"real": None, "syn": "s18a_taxis", "then": S17A_NIGHT,
             "then_real": None, "then_syn": None, "regimes": S18_REGIMES},
    "S18b": {"real": None, "syn": "s18b_homes", "then": S17A_NIGHT,
             "then_real": None, "then_syn": None, "regimes": S18_REGIMES},
    # Item 6 (split on whole predicates): S19a item 39's families, S19b the
    # real queries; one entry, whichever parts exist.
    "S19": {"real": "s19b_real", "syn": "s19a_families", "then": S18_NIGHT,
            "then_real": None, "then_syn": None, "regimes": S19_REGIMES},
    # Item 65 (leaf-cap fallback): S20a the capped families, S20b the real
    # queries; `then` is S19 on the same queries.
    "S20": {"real": "s20b_real", "syn": "s20a_capped", "then": S19_NIGHT,
            "then_real": "s19b_real", "then_syn": "s19a_families", "regimes": S20_REGIMES},
    # Item 68 (equal-subtree reduction): S22a the families where R2 fires,
    # S22b the real taxis queries; `then` is S20, for the probe ratio only.
    "S22": {"real": "s22b_real", "syn": "s22a_families", "then": S20_NIGHT,
            "then_real": None, "then_syn": None, "regimes": S22_REGIMES},
}
TIE = 0.02  # |speedup - 1| below this counts as a tie
# P - H ratios are unstable when the predicate phase is tiny; such queries are
# left out of the P - H summaries (still listed per query).
MIN_PH_NS = 2.0
# A family name is the query name without its sizes: `and_rare_04x2`,
# `dnf_rare_08x2x4` (item 39: two size factors), `nest_04_d3` and
# `share_08x3_p06` (the depth and the pool size stay in the family name).
FAMILY = re.compile(r"^(.*?)_\d+(?:x\d+)*(_[dp]\d+)?(_guard)?\.txt$")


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
    return (m.group(1) + (m.group(2) or "") + (m.group(3) or "")) if m else q.removesuffix(".txt")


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


def sub(base_dir, name):
    return Run(load(base_dir / name / "manifest.csv")) if name else Run([])


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("run_dir", type=Path)
    ap.add_argument("--then", type=Path, default=None,
                    help="the night to compare with (default: the stage's own)")
    args = ap.parse_args()

    stages = [k for k, c in STAGES.items()
              if any(c[x] and (args.run_dir / c[x]).exists() for x in ("real", "syn"))]
    s14a = any((args.run_dir / d).exists() for d in S14A_DIRS)
    if not stages and not s14a:
        raise SystemExit(f"no S7, S8a, S9, S12, S13, S14, S15, S16, S17, S18, S19, S20 or S22 run under {args.run_dir}")
    if s14a:
        analyse_s14a(args.run_dir)
    for stage in stages:
        analyse(stage, STAGES[stage], args.run_dir, args.then or Path(STAGES[stage]["then"]))


def analyse(stage, cfg, run_dir, then_dir):
    real, syn = sub(run_dir, cfg["real"]), sub(run_dir, cfg["syn"])
    then_real, then_syn = sub(then_dir, cfg["then_real"]), sub(then_dir, cfg["then_syn"])
    has_select = any(r["strategy"] == SELECT for r in syn.rows)
    strategies = sorted({r["strategy"] for r in real.rows + syn.rows})
    then_name = f"then ({then_dir.name})"

    md = [f"# {stage}: the branch-walk tree against the baseline\n",
          f"Source: `{run_dir}`. Strategies: {', '.join(f'`{x}`' for x in strategies)}. "
          "Speedup = baseline / tree (above 1: the tree is faster), from the minimum over "
          "repeats of ns per event. E = the whole run (plain), P-H = the predicate phase "
          "(predicate - calib; one H per query, the minimum over strategies, since "
          "H has no evaluator in it). "
          f"Ties: within ±{TIE:.0%}. P-H summaries leave out "
          f"queries whose P-H is below {MIN_PH_NS} ns in either engine. `then` rows and "
          f"columns: the night `{then_dir.name}` (select walk), same queries; each regime "
          "names the tree it used.\n"]

    for regime, base, tree, then_tree in cfg["regimes"]:
        md.append(f"## {regime[0].upper() + regime[1:]}: `{base}` vs `{tree}` "
                  f"(then: `{then_tree}`)\n")
        # 1. Now vs then, per dataset.
        md.append("### 1. Per dataset\n")
        if then_tree is None:  # nothing to compare on that night
            then_real_r, then_syn_r = Run([]), Run([])
        else:
            then_real_r, then_syn_r = then_real, then_syn
        for name, now, then in (("Real queries", real, then_real_r),
                                ("Synthetic queries", syn, then_syn_r)):
            if not now.rows:
                continue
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
                            # Queries new since that night: compare like for like.
                            md.append(summary_row(f"{label}, now, then's {len(tq)} queries",
                                                  now, tq, tree, base))
                        md.append(summary_row(f"{label}, {then_name}", then, tq, then_tree, base))

        # 2. Synthetic families.
        md.append("\n### 2. Synthetic families\n")
        md.append("Per family: geomean over its queries. `then E` is the then night's E "
                  "speedup for the same queries"
                  + (". `branch / select` is the tree's own time with the branch walk over "
                     "the select walk, same night (below 1: the branch walk is faster)"
                     if has_select and tree == TREE else "") + ".\n")
        cols = ["E speedup", "P-H speedup"]
        if has_select and tree == TREE:
            cols += ["branch / select P-H", "branch / select E"]
        cols.append("then E speedup")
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
                               for x in qs]) if then_tree else None)
            md.append(f"| {d}/{f} | {len(qs)} | " + " | ".join(fmt(v) for v in vals) + " |")

        # 3. Real queries, one by one.
        md.append("\n### 3. Real queries, one by one\n")
        if not real.rows:
            md.append("")
            continue
        md.append("| query | E baseline | E tree | E speedup | then E speedup | P-H baseline | "
                  "P-H tree | P-H speedup |")
        md.append("|---|---|---|---|---|---|---|---|")
        for d, q in real.queries:
            eb, et = real.E(d, q, base), real.E(d, q, tree)
            pb, pt = real.PH(d, q, base), real.PH(d, q, tree)
            then_e = (speedup(then_real.E(d, q, base), then_real.E(d, q, then_tree))
                      if then_tree else None)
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
    # The probe needs only the then night's probe runs, not rows of this stage.
    ratio = probe_ratio(run_dir, then_dir) if then_dir is not None and then_dir.exists() else None
    md.append("## Checks\n")
    md.append("\n".join(f"* {c}" for c in checks) if checks else
              "* bitset checksums and match counts identical across strategies; "
              "H consistent across strategies")
    md.append(f"\nProbe ratio (this night / {then_dir.name}): {fmt(ratio, 3)}. "
              f"{len(real.rows) + len(syn.rows)} ok runs read.")

    text = "\n".join(md) + "\n"
    (run_dir / f"{stage}_ANALYSIS.md").write_text(text)
    print(text)


S14A_DIRS = ("s14a_sh", "s14a_tx", "s14a_perf", "s14a_perf_real")
N_OF = re.compile(r"^.*?_(\d+)(?:x(\d+))?(_guard)?\.txt$")


def predicates_in(q):
    """Predicates in a synthetic query, from its name (eq_ladder_16: 16,
    and_rare_08x4: 8; a _guard adds one), or None."""
    m = N_OF.match(q)
    return None if m is None else int(m.group(1)) + (1 if m.group(3) else 0)


def analyse_s14a(run_dir):
    """S14a: what one test costs with and without +lit (item 55)."""
    rows = []
    for d in S14A_DIRS:
        rows += load(run_dir / d / "manifest.csv")
    run = Run(rows)
    configs = [("baseline", BASE, "baseline" + LIT), ("tree", T13 + ALL, T13 + LIT)]
    # Tests per event on the tree's path: walk_decisions / event_count (the
    # same with or without +lit: +lit changes no tree).
    decisions = {}
    for r in rows:
        if r["method"] == "walk_eval" and r.get("walk_decisions"):
            decisions[(r["dataset"], r["query"], r["strategy"])] = (
                int(r["walk_decisions"]) / int(r["event_count"]))

    def tests_per_event(d, q):
        return decisions.get((d, q, T13 + LIT)) or decisions.get((d, q, T13 + ALL))

    md = ["# S14a: the cost of one test, with and without +lit (item 55)\n",
          f"Source: `{run_dir}`. ns per event, minimum over repeats. P-H = predicate "
          "- calib (one H per query, the minimum over strategies). `gain` = time "
          "without +lit / time with it (above 1: +lit is faster). L = tests per event "
          "on the tree's path (walk_decisions / events); n = predicates in the query "
          "(from its name), what the baseline evaluates per event when every "
          "predicate admits the event's type.\n",
          "## 1. Per query\n",
          "| query | n | L | P-H baseline | +lit | gain | P-H tree | +lit | gain | "
          "walk_eval tree | +lit | gain | ns/test baseline +lit (P-H/n) | "
          "ns/test tree +lit (walk_eval/L) |",
          "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|"]
    gains = defaultdict(lambda: defaultdict(list))
    for d, q in run.queries:
        if run.H(d, q) is None:
            continue
        n = predicates_in(q)
        L = tests_per_event(d, q)
        cells = [str(n) if n else "-", fmt(L)]
        fam = f"{d}/{family(q)}"
        for label, off, on in configs:
            a, b = run.PH(d, q, off), run.PH(d, q, on)
            g = speedup(a, b) if (a or 0) >= MIN_PH_NS and (b or 0) >= MIN_PH_NS else None
            gains[fam][f"P-H {label}"].append(g)
            cells += [fmt(a, 1), fmt(b, 1), fmt(g)]
        a, b = run.m(d, q, T13 + ALL, "walk_eval"), run.m(d, q, T13 + LIT, "walk_eval")
        g = speedup(a, b)
        gains[fam]["walk_eval tree"].append(g)
        cells += [fmt(a, 1), fmt(b, 1), fmt(g)]
        pb = run.PH(d, q, "baseline" + LIT)
        cells.append(fmt(pb / n, 2) if pb is not None and n else "-")
        cells.append(fmt(b / L, 2) if b is not None and L else "-")
        md.append(f"| {d}/{q} | " + " | ".join(cells) + " |")

    md += ["\n## 2. +lit's gain per family (geomean)\n",
           "| family | P-H baseline | P-H tree | walk_eval tree |", "|---|---|---|---|"]
    for fam in sorted(gains):
        g = gains[fam]
        md.append(f"| {fam} | {fmt(gmean(g['P-H baseline']))} | {fmt(gmean(g['P-H tree']))} "
                  f"| {fmt(gmean(g['walk_eval tree']))} |")

    # 3. Hardware counters: per event, predicate minus the same strategy's
    # calib (like H), and walk_eval as measured; per test where L or n is known.
    perf = [r for r in rows if r.get("perf_instructions")]
    if perf:
        cnt = defaultdict(list)
        cols = ("perf_cycles", "perf_instructions", "perf_branch_misses", "perf_l1d_misses")
        for r in perf:
            for col in cols:
                cnt[(r["dataset"], r["query"], r["strategy"], r["method"], col)].append(
                    int(r[col]) / int(r["event_count"]))

        def counter(d, q, s, method, col):
            v = cnt.get((d, q, s, method, col))
            return min(v) if v else None

        md += ["\n## 3. Hardware counters (minimum over repeats, per event)\n",
               "`predicate` has the same strategy's calib counts subtracted. ins/test: "
               "instructions per test (baseline: per predicate, n; tree: per decision, L).\n",
               "| query | strategy | method | cycles | instructions | ins/test | "
               "branch misses | L1d misses |",
               "|---|---|---|---|---|---|---|---|"]
        for d, q in sorted({(r["dataset"], r["query"]) for r in perf}):
            n = predicates_in(q)
            L = tests_per_event(d, q)
            for s in (BASE, "baseline" + LIT, T13 + ALL, T13 + LIT):
                for method in ("predicate", "walk_eval"):
                    vals = []
                    for col in cols:
                        v = counter(d, q, s, method, col)
                        if method == "predicate" and v is not None:
                            h = counter(d, q, s, "calib", col)
                            v = None if h is None else v - h
                        vals.append(v)
                    if vals[1] is None:
                        continue
                    per = n if s.startswith("baseline") else L
                    md.append(f"| {d}/{q} | `{s}` | {method} | {fmt(vals[0], 1)} | "
                              f"{fmt(vals[1], 1)} | {fmt(vals[1] / per, 1) if per else '-'} | "
                              f"{fmt(vals[2], 3)} | {fmt(vals[3], 2)} |")

    # 4. Checks: +lit must change no bitset, and walk_eval must walk the real tree.
    checks = []
    sums = defaultdict(set)
    for r in rows:
        if r.get("bitset_checksum"):
            sums[(r["dataset"], r["query"])].add(r["bitset_checksum"])
    for k, v in sums.items():
        if len(v) > 1:
            checks.append(f"FAIL {k}: bitset checksum differs across strategies")
    for r in rows:
        if r["method"] == "walk_eval" and r.get("walk_decisions") != r.get(
                "walk_expected_decisions"):
            checks.append(f"FAIL {r['label']}: walk_decisions != walk_expected_decisions")
    md.append("\n## Checks\n")
    md.append("\n".join(f"* {x}" for x in checks) if checks else
              "* bitset checksums identical across strategies; walk decision counts "
              "match the real walk")
    md.append(f"\n{len(rows)} ok runs read.")
    text = "\n".join(md) + "\n"
    (run_dir / "S14A_ANALYSIS.md").write_text(text)
    print(text)


if __name__ == "__main__":
    main()
