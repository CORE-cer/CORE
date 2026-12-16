"""What a tree decision costs now: the analysis of overnight stages S10 and S11.

Backlog items 50 (do the tree layouts matter once atoms are cheap?), 46 (why a
decision costs ~3x a baseline predicate) and 45 (obdd's shorter paths on
and_rare_x4 are not faster). Input: a run_overnight.sh output directory with
the S10a/S10b subdirectories (s10a_*_decomp, s10a_*_walk, s10b_perf*).

Per (dataset, query, strategy) and method, ns/event = loop_s / event_count, over
the repeats. Two estimators, as in backlog item 26: the minimum over repeats
(the code's own cost, the headline) and the median (a check).

  predicate ns  = P - H        (methods predicate and calib, same strategy)
  walk ns       = method walk       (the walk alone: atom outcomes from a mask)
  walk_eval ns  = method walk_eval  (the same loop, real atoms)
  L             = walk_decisions / event_count: exact tests per event

Fits (least squares) of ns/event against L for the trees, against n (the
number of predicates, from the query name) for the baseline. The slope is the
cost of one decision / one predicate. A decision splits into
  walk slope                     the walk itself
  walk_eval slope - walk slope   the atom, evaluated inside the chain
  predicate slope - walk_eval    the engine's work around the walk
next to the baseline's per-predicate slope (the same atoms, independent).

S10b adds hardware counters around the timed loop (tracy_runs.py --perf):
per event, and per decision for the trees, with the calib run's counts
subtracted from the predicate run's, as H is.

S11 (backlog item 53) runs the same methods for the branch walk (layout suffix
`_branch`, TreeLayoutStrategy::PointerBranch) next to the select walk
(`_select`, PointerDirectEval) on the same night; section 7 compares the two
query by query.

S23 (backlog items 45, 56, 58, 59) runs S10's questions again in today's
improved engine (every switch and +lit, the tree with _skip_obdd), the branch
and select walks side by side; section 9 lists each item's numbers. With
`--then <older run>` (e.g. the S11 directory) section 9 puts the older run's
numbers next to them. Strategies carry any engine switches (`+fold+ref+weak`,
`+fold+ref+weak+lit`, none): the regime column names them.

Layout names: the branch walk is the default since 2026-12-04; before, the
select walk was. S10 and S11 runs up to that day name the select walk with no
suffix, later runs name it `_select`. load() makes every tree's layout
explicit from the run directory's date (YYYYMMDD_...), so the tables always
say which walk a row is.

  .venv/bin/python tests/benchmark/decision_cost.py <OUT_DIR> [--then <OLD_DIR>]

Writes S10_ANALYSIS.md (S11_ANALYSIS.md for an S11 run, S23_ANALYSIS.md for an
S23 run) into OUT_DIR and prints it.
"""

import argparse
import csv
import math
import re
import statistics as st
from collections import defaultdict
from pathlib import Path

ALL = "+fold+ref+weak"
TREE = "minterm_tree_interned_merge"
LAYOUTS = [("_checked", "pointer, checked"), ("_select", "pointer, select"),
           ("_array", "compact array"), ("_array_implicit", "implicit array"),
           ("_branch", "pointer, branch")]
# Runs dated up to this day used the select walk when a tree had no layout
# suffix; later runs use the branch walk (the default since then).
LAST_SELECT_DEFAULT_DAY = 20261204
PERF = ["perf_cycles", "perf_instructions", "perf_branches", "perf_branch_misses",
        "perf_l1d_misses"]
# Families whose baseline evaluates n predicates per event, n read from the name.
N_FAMILIES = re.compile(r"^(rep_eq|eq_ladder|eq_never|thr_ladder)_(\d+)(_guard)?\.txt$")
# What one test is in each synthetic family (item 56: a cost per kind of test).
# A family is the query name without its size (`rep_eq_16.txt` -> `rep_eq`).
FAMILY_KINDS = {
    "rep_eq": "integer equality (repeated)",
    "eq_ladder": "integer equality (chain, varied outcomes)",
    "eq_ladder_guard": "integer equality (chain) + guard",
    "eq_never": "integer equality (never true)",
    "thr_ladder": "integer threshold",
    "worst_mix": "integer mix",
    "str_rep_eq": "interned string equality",
    "arith3_rep": "integer arithmetic (3 attributes)",
    "arith3d_ladder": "double arithmetic (opaque)",
    "and_rare": "string equality AND double comparison",
    "and_common": "string equality AND double comparison",
}


def split_switches(name):
    """'baseline+fold+ref+weak+lit' -> ('baseline', '+fold+ref+weak+lit')."""
    i = name.find("+")
    return (name, "") if i < 0 else (name[:i], name[i:])


def regime_name(switches):
    """The engine a strategy ran in, from its switches."""
    if not switches:
        return "today"
    if switches == ALL:
        return "improved"
    if switches == ALL + "+lit":
        return "improved+lit"
    return switches


def explicit_layout(name, default_suffix):
    """A tree strategy without a layout suffix gets the default it ran with."""
    if not name.startswith("minterm_tree"):
        return name
    base, tail = split_switches(name)
    if any(base.endswith(suffix) for suffix, _ in LAYOUTS):
        return name
    return base + default_suffix + tail


def run_day(out_dir):
    m = re.match(r"^(\d{8})_", out_dir.resolve().name)
    return int(m.group(1)) if m else None


def load(out_dir):
    rows = []
    manifests = [m for prefix in ("s10", "s11", "s23")
                 for m in sorted(out_dir.glob(f"{prefix}*/manifest.csv"))]
    day = run_day(out_dir)
    default_suffix = ("_select" if day is not None and day <= LAST_SELECT_DEFAULT_DAY
                      else "_branch")
    for manifest in manifests:
        for r in csv.DictReader(open(manifest)):
            if r.get("status") == "ok" and r.get("event_count"):
                r["_stage"] = manifest.parent.name
                r["strategy"] = explicit_layout(r["strategy"], default_suffix)
                rows.append(r)
    return rows


def split_strategy(name):
    """-> (switches, variant, layout suffix). variant: baseline, T, T_skip, T_obdd...

    switches is the engine-switch tail ('' for today's engine); regime_name()
    turns it into a label.
    """
    base, switches = split_switches(name)
    if base == "baseline":
        return switches, "baseline", None
    for suffix, _ in sorted(LAYOUTS, key=lambda x: -len(x[0])):
        if suffix and base.endswith(suffix):
            return switches, base[: -len(suffix)], suffix
    return switches, base, ""


def family_of(query):
    """'rep_eq_16.txt' -> 'rep_eq'; 'eq_ladder_08_guard.txt' -> 'eq_ladder_guard'."""
    stem = query[:-4] if query.endswith(".txt") else query
    guard = stem.endswith("_guard")
    if guard:
        stem = stem[: -len("_guard")]
    stem = re.sub(r"_\d+(x\d+)*$", "", stem)
    return stem + ("_guard" if guard else "")


def fit(points):
    """[(x, y)] -> (slope, intercept, r2, n) or None."""
    pts = [(x, y) for x, y in points if x is not None and y is not None
           and not math.isnan(y)]
    if len(pts) < 2 or len({x for x, _ in pts}) < 2:
        return None
    n = len(pts)
    mx = sum(x for x, _ in pts) / n
    my = sum(y for _, y in pts) / n
    sxx = sum((x - mx) ** 2 for x, _ in pts)
    sxy = sum((x - mx) * (y - my) for x, y in pts)
    slope = sxy / sxx
    icpt = my - slope * mx
    ss_tot = sum((y - my) ** 2 for _, y in pts)
    ss_res = sum((y - (icpt + slope * x)) ** 2 for x, y in pts)
    r2 = 1 - ss_res / ss_tot if ss_tot > 0 else float("nan")
    return slope, icpt, r2, n


def fmt(v, digits=1):
    if v is None or (isinstance(v, float) and math.isnan(v)):
        return "-"
    return f"{v:.{digits}f}"


class Run:
    """One overnight output directory: ns per event, counters and L, indexed.

    ns per event per (dataset, query, strategy, method) over the repeats;
    counters per event the same way; L per (dataset, query, tree variant) from
    the walk methods' exact decision counts.
    """

    def __init__(self, out_dir):
        self.out_dir = out_dir
        self.rows = load(out_dir)
        self.ns = defaultdict(list)
        self.counts = defaultdict(lambda: defaultdict(list))
        self.lbar = {}
        self.checks = []
        for r in self.rows:
            key = (r["dataset"], r["query"], r["strategy"], r["method"])
            events = int(r["event_count"])
            self.ns[key].append(float(r["loop_s"]) * 1e9 / events)
            for c in PERF:
                if r.get(c):
                    self.counts[key][c].append(int(r[c]) / events)
            if r["method"] in ("walk", "walk_eval") and r.get("walk_decisions"):
                done, expected = int(r["walk_decisions"]), int(r["walk_expected_decisions"])
                if done != expected:
                    self.checks.append(f"FAIL walk decisions {r['label']}: {done} != {expected}")
                _, variant, _ = split_strategy(r["strategy"])
                lk = (r["dataset"], r["query"], variant)
                value = done / events
                if lk in self.lbar and abs(self.lbar[lk] - value) > 1e-9:
                    self.checks.append(f"FAIL L differs across layouts/regimes for {lk}: "
                                       f"{self.lbar[lk]:.4f} vs {value:.4f}")
                self.lbar.setdefault(lk, value)
        self.queries = sorted({(r["dataset"], r["query"]) for r in self.rows})
        self.strategies = sorted({r["strategy"] for r in self.rows})
        self.stage = ("S23" if any(r["_stage"].startswith("s23") for r in self.rows) else
                      "S11" if any(r["_stage"].startswith("s11") for r in self.rows) else
                      "S10")

    def stat(self, key, how="min"):
        v = self.ns.get(key)
        if not v:
            return None
        return min(v) if how == "min" else st.median(v)

    def pred(self, d, q, s, how="min"):
        """P - H: the predicate phase alone, ns per event."""
        p, h = self.stat((d, q, s, "predicate"), how), self.stat((d, q, s, "calib"), how)
        return None if p is None or h is None else p - h

    def L(self, d, q, s):
        _, variant, _ = split_strategy(s)
        return self.lbar.get((d, q, variant))

    def cmin(self, key, c):
        v = self.counts.get(key, {}).get(c)
        return min(v) if v else None

    def counter(self, d, q, s, method, c):
        """A counter per event; for `predicate`, net of the calib run (like H)."""
        v = self.cmin((d, q, s, method), c)
        if v is not None and method == "predicate":
            h = self.cmin((d, q, s, "calib"), c)
            v = None if h is None else v - h
        return v

    def tree_strategy(self, suffix, switches):
        """The run's main tree in a walk: _skip_obdd if it ran, else the plain tree.

        On smart_homes and taxis' one-atom families both are the same tree (the
        short-circuit options change only predicates combining atoms).
        """
        for variant in (TREE + "_skip_obdd", TREE):
            s = variant + suffix + switches
            if s in self.strategies:
                return s
        return None

    def improved_switches(self):
        """The improved engine's switches in this run: with +lit if it ran."""
        sws = {split_switches(s)[1] for s in self.strategies}
        return ALL + "+lit" if ALL + "+lit" in sws else ALL


def n_of(q):
    m = N_FAMILIES.match(q)
    return None if m is None else int(m.group(2)) + (1 if m.group(3) else 0)


def item_metrics(run):
    """The numbers backlog items 45, 56, 58 and 59 are about, for one run.

    -> [(item, metric, value, unit)]. Names do not depend on the run, so two
    runs' lists can be joined (--then). The tree is the run's main tree
    (Run.tree_strategy) in the improved engine (with +lit when the run has it).
    """
    out = []
    sw = run.improved_switches()
    base = "baseline" + sw
    sh = [x for x in run.queries if x[0] == "smart_homes"]
    tx = [x for x in run.queries if x[0] == "taxis"]

    # 59: the fixed cost per event. floor_01's P - H is it alone (one trivial
    # predicate); the intercept of P - H against L is the same thing estimated
    # from every query of the dataset.
    for walk in ("_branch", "_select"):
        t = run.tree_strategy(walk, sw)
        if t is None:
            continue
        for ds, qs in (("smart_homes", sh), ("taxis", tx)):
            f = fit([(run.L(d, q, t), run.pred(d, q, t)) for d, q in qs])
            if f:
                out.append(("59", f"{ds}: fixed cost per event, tree {walk[1:]} walk "
                            "(intercept of P - H vs L)", f[1], "ns"))
    for ds in ("smart_homes", "taxis"):
        for label, s in (("baseline", base), ("tree, branch walk",
                                              run.tree_strategy("_branch", sw))):
            if s is None:
                continue
            v = run.pred(ds, "floor_01.txt", s)
            if v is not None:
                out.append(("59", f"{ds} floor_01: P - H, {label}", v, "ns/event"))
    for d, q in (("smart_homes", "floor_01.txt"), ("taxis", "floor_01.txt"),
                 ("taxis", "q1_any.txt")):
        for label, s in (("baseline", base), ("tree, branch walk",
                                              run.tree_strategy("_branch", sw))):
            if s is None:
                continue
            v = run.counter(d, q, s, "predicate", "perf_l1d_misses")
            if v is not None:
                out.append(("59", f"{d} {q}: L1d misses per event, {label}", v, "/event"))

    # 58: the work around the walk, per decision: the real predicate pass's
    # slope minus the walk_eval loop's (same atoms, same tree).
    for walk in ("_branch", "_select"):
        t = run.tree_strategy(walk, sw)
        if t is None:
            continue
        for ds, qs in (("smart_homes", sh), ("taxis", tx)):
            fp = fit([(run.L(d, q, t), run.pred(d, q, t)) for d, q in qs])
            fe = fit([(run.L(d, q, t), run.stat((d, q, t, "walk_eval"))) for d, q in qs])
            fw = fit([(run.L(d, q, t), run.stat((d, q, t, "walk"))) for d, q in qs])
            if fp:
                out.append(("58", f"{ds}: one decision, tree {walk[1:]} walk "
                            "(slope of P - H)", fp[0], "ns"))
            if fp and fe:
                out.append(("58", f"{ds}: around the walk per decision, {walk[1:]} walk "
                            "(P - H slope - walk_eval slope)", fp[0] - fe[0], "ns"))
            if fe and fw:
                out.append(("58", f"{ds}: atom in the chain, {walk[1:]} walk "
                            "(walk_eval slope - walk slope)", fe[0] - fw[0], "ns"))
    fb = fit([(n_of(q), run.pred(d, q, base)) for d, q in sh if n_of(q)])
    if fb:
        out.append(("58", "smart_homes: baseline per predicate (slope)", fb[0], "ns"))

    # 56: a cost per kind of test: per family, walk_eval against L (branch walk).
    t = run.tree_strategy("_branch", sw)
    if t is not None:
        fams = defaultdict(list)
        for d, q in run.queries:
            fams[(d, family_of(q))].append((d, q))
        for (d, fam), qs in sorted(fams.items()):
            if fam not in FAMILY_KINDS:
                continue
            f = fit([(run.L(dd, q, t), run.stat((dd, q, t, "walk_eval"))) for dd, q in qs])
            if f:
                out.append(("56", f"{d} {fam} ({FAMILY_KINDS[fam]}): cost per test "
                            f"(walk_eval slope, {f[3]} queries)", f[0], "ns"))
                out.append(("56", f"{d} {fam}: fixed (walk_eval intercept)", f[1], "ns"))

    # 45: and_rare / and_common, obdd's shorter paths against skip's.
    for d, q in run.queries:
        if not (q.startswith("and_rare_") or q.startswith("and_common_")):
            continue
        for walk in ("_branch", "_select"):
            skip = TREE + "_skip" + walk + sw
            obdd = TREE + "_obdd" + walk + sw
            ps, po = run.pred(d, q, skip), run.pred(d, q, obdd)
            if ps is None or po is None:
                continue
            out.append(("45", f"{q}: L skip / obdd",
                        None if not run.L(d, q, obdd) else
                        run.L(d, q, skip) / run.L(d, q, obdd), "x"))
            out.append(("45", f"{q}: P - H skip, {walk[1:]} walk", ps, "ns"))
            out.append(("45", f"{q}: P - H obdd, {walk[1:]} walk", po, "ns"))
            out.append(("45", f"{q}: obdd / skip time, {walk[1:]} walk", po / ps, "x"))
    # Drop the duplicate "L skip / obdd" rows (one per walk), keep the first.
    seen, unique = set(), []
    for row in out:
        if (row[0], row[1]) in seen:
            continue
        seen.add((row[0], row[1]))
        unique.append(row)
    return unique


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("out_dir", type=Path)
    ap.add_argument("--then", type=Path, default=None,
                    help="an older S10/S11/S23 directory: section 9 shows its numbers too")
    args = ap.parse_args()
    run = Run(args.out_dir)
    if not run.rows:
        raise SystemExit(f"no ok S10/S11/S23 runs under {args.out_dir}")
    stage_name = run.stage
    stat, pred, L, counts = run.stat, run.pred, run.L, run.counts
    queries, strategies, checks = run.queries, run.strategies, run.checks

    groups = {
        "smart_homes (integer comparisons)": [x for x in queries if x[0] == "smart_homes"],
        "taxis (interned strings, AND, real)": [x for x in queries if x[0] == "taxis"],
    }
    baseline_switches = sorted({split_strategy(s)[0] for s in strategies
                                if split_strategy(s)[1] == "baseline"})

    md = [f"# {stage_name}: what a tree decision costs now\n",
          f"Source: `{args.out_dir}`. ns per event; slopes are ns per decision (trees) "
          "or per predicate (baseline). **min** = minimum over repeats (headline, "
          "item 26's estimator), **med** = median over repeats (check). "
          "Ratios and fits use the same estimator throughout. Regime: today = no "
          "engine switch, improved = +fold+ref+weak, improved+lit = with +lit too.\n"]

    # 1. ns per decision, per regime x variant x layout, per query group.
    md.append("## 1. Predicate time per decision, by layout (items 50, 46)\n")
    md.append("Fit of P - H against the exact tests per event L, over a group's "
              "queries.\n")
    for gname, qs in groups.items():
        md.append(f"\n### {gname}\n")
        md.append("| regime | tree | layout | slope min | slope med | fixed min | R² | points |")
        md.append("|---|---|---|---|---|---|---|---|")
        for s in strategies:
            sw, variant, suffix = split_strategy(s)
            if variant == "baseline":
                continue
            f_min = fit([(L(d, q, s), pred(d, q, s, "min")) for d, q in qs])
            f_med = fit([(L(d, q, s), pred(d, q, s, "med")) for d, q in qs])
            if f_min is None:
                continue
            label = dict(LAYOUTS)[suffix]
            md.append(f"| {regime_name(sw)} | {variant} | {label} | {fmt(f_min[0], 2)} | "
                      f"{fmt(f_med[0] if f_med else None, 2)} | {fmt(f_min[1])} | "
                      f"{fmt(f_min[2], 3)} | {f_min[3]} |")
        # Baseline per predicate, from the families whose n is in the name.
        for sw in baseline_switches:
            s = "baseline" + sw
            f_min = fit([(n_of(q), pred(d, q, s, "min")) for d, q in qs if n_of(q)])
            if f_min:
                md.append(f"\nBaseline, {regime_name(sw)}: **{fmt(f_min[0], 2)} ns per "
                          f"predicate** (fixed {fmt(f_min[1])}, R² {fmt(f_min[2], 3)}, "
                          f"{f_min[3]} queries).")

    # 2. The walk alone and walk + atoms, per layout.
    md.append("\n## 2. The walk alone (`walk`) and walk + real atoms (`walk_eval`)\n")
    for gname, qs in groups.items():
        md.append(f"\n### {gname}\n")
        md.append("| regime | tree | layout | walk slope | walk_eval slope | "
                  "walk_eval - walk |")
        md.append("|---|---|---|---|---|---|")
        for s in strategies:
            sw, variant, suffix = split_strategy(s)
            if variant == "baseline":
                continue
            fw = fit([(L(d, q, s), stat((d, q, s, "walk"), "min")) for d, q in qs])
            fe = fit([(L(d, q, s), stat((d, q, s, "walk_eval"), "min")) for d, q in qs])
            if fw is None and fe is None:
                continue
            diff = fe[0] - fw[0] if fw and fe else None
            md.append(f"| {regime_name(sw)} | {variant} | {dict(LAYOUTS)[suffix]} | "
                      f"{fmt(fw[0] if fw else None, 2)} | {fmt(fe[0] if fe else None, 2)} | "
                      f"{fmt(diff, 2)} |")

    # 3. One decision, split (the select and branch walks).
    md.append("\n## 3. One decision, split (select and branch walks, minimum over "
              "repeats)\n")
    md.append("| group | regime | tree | walk | atom in the chain | around the walk | "
              "decision (total) | baseline per predicate |")
    md.append("|---|---|---|---|---|---|---|---|")
    for gname, qs in groups.items():
        for s in strategies:
            sw, variant, suffix = split_strategy(s)
            if variant == "baseline" or suffix not in ("_select", "_branch"):
                continue
            fw = fit([(L(d, q, s), stat((d, q, s, "walk"), "min")) for d, q in qs])
            fe = fit([(L(d, q, s), stat((d, q, s, "walk_eval"), "min")) for d, q in qs])
            fp = fit([(L(d, q, s), pred(d, q, s, "min")) for d, q in qs])
            b = "baseline" + sw
            fb = fit([(n_of(q), pred(d, q, b, "min")) for d, q in qs if n_of(q)])
            if not (fw and fe and fp):
                continue
            md.append(f"| {gname.split(' ')[0]} | {regime_name(sw)} | {variant}{suffix} | "
                      f"{fmt(fw[0], 2)} | "
                      f"{fmt(fe[0] - fw[0], 2)} | {fmt(fp[0] - fe[0], 2)} | "
                      f"{fmt(fp[0], 2)} | {fmt(fb[0] if fb else None, 2)} |")

    # 4. Predictable (eq_never) vs unpredictable (eq_ladder) chains.
    md.append("\n## 4. Predictable vs varied branches: eq_never vs eq_ladder\n")
    md.append("eq_never: every test false for every event (perfectly predicted). "
              "eq_ladder: the same shape, outcomes vary per event. Slopes per decision "
              "(trees) or per predicate (baseline), minimum over repeats.\n")
    md.append("| strategy | family | predicate | walk | walk_eval |")
    md.append("|---|---|---|---|---|")
    for s in strategies:
        sw, variant, suffix = split_strategy(s)
        if suffix not in (None, "_select", "_branch"):
            continue
        for fam in ("eq_never", "eq_ladder"):
            qs = [(d, q) for d, q in queries
                  if re.match(rf"^{fam}_\d+\.txt$", q) and d == "smart_homes"]
            x = ((lambda d, q: n_of(q)) if variant == "baseline"
                 else (lambda d, q, s=s: L(d, q, s)))
            fp = fit([(x(d, q), pred(d, q, s, "min")) for d, q in qs])
            fw = fit([(x(d, q), stat((d, q, s, "walk"), "min")) for d, q in qs])
            fe = fit([(x(d, q), stat((d, q, s, "walk_eval"), "min")) for d, q in qs])
            if fp or fw or fe:
                md.append(f"| {s} | {fam} | {fmt(fp[0] if fp else None, 2)} | "
                          f"{fmt(fw[0] if fw else None, 2)} | "
                          f"{fmt(fe[0] if fe else None, 2)} |")

    # 5. Hardware counters (S10b, S11, S23).
    perf_keys = [k for k in counts if counts[k]]
    if perf_keys:
        md.append("\n## 5. Hardware counters per event (minimum over repeats)\n")
        md.append("`predicate` rows have the calib run's counts subtracted (like H). "
                  "Per decision = per event / L.\n")
        md.append("| query | strategy | method | L | cycles | IPC | branches | "
                  "branch misses | misses / decision | L1d misses |")
        md.append("|---|---|---|---|---|---|---|---|---|---|")
        for (d, q, s, m) in sorted(perf_keys):
            if m == "calib":
                continue
            vals = {c: run.counter(d, q, s, m, c) for c in PERF}
            lv = L(d, q, s)
            ipc = (vals["perf_instructions"] / vals["perf_cycles"]
                   if vals["perf_cycles"] and vals["perf_instructions"] is not None
                   and vals["perf_cycles"] > 0 else None)
            per_dec = (vals["perf_branch_misses"] / lv
                       if lv and vals["perf_branch_misses"] is not None else None)
            md.append(f"| {d}/{q} | {s} | {m} | {fmt(lv, 2)} | "
                      f"{fmt(vals['perf_cycles'])} | {fmt(ipc, 2)} | "
                      f"{fmt(vals['perf_branches'])} | {fmt(vals['perf_branch_misses'], 3)} | "
                      f"{fmt(per_dec, 3)} | {fmt(vals['perf_l1d_misses'], 3)} |")

    # 6. Item 45: the AND families, every tree that ran on them.
    md.append("\n## 6. Item 45: the AND families, every strategy\n")
    md.append("| query | strategy | L | predicate | walk | walk_eval | branch misses / event |")
    md.append("|---|---|---|---|---|---|---|")
    for d, q in queries:
        if not (q.startswith("and_rare_") or q.startswith("and_common_")):
            continue
        for s in strategies:
            p = pred(d, q, s, "min")
            if p is None:
                continue
            misses = run.counter(d, q, s, "predicate", "perf_branch_misses")
            md.append(f"| {q} | {s} | {fmt(L(d, q, s), 2)} | {fmt(p)} | "
                      f"{fmt(stat((d, q, s, 'walk'), 'min'))} | "
                      f"{fmt(stat((d, q, s, 'walk_eval'), 'min'))} | {fmt(misses, 3)} |")

    # 7. Item 53: the branch walk against the select walk, per query.
    pairs = [(s, s.replace(v + "_select", v + "_branch", 1)) for s in strategies
             for (_, v, suffix) in [split_strategy(s)]
             if v != "baseline" and suffix == "_select" and
             s.replace(v + "_select", v + "_branch", 1) in strategies]
    if pairs:
        md.append("\n## 7. Item 53: branch walk vs select walk\n")
        md.append("ns per event, minimum over repeats; ratio = branch / select (below 1: "
                  "the branch is faster). Branch misses per event from the walk_eval "
                  "runs' counters (measured directly, no subtraction), when the run's "
                  "perf part ran.\n")
        md.append("| query | select strategy | L | predicate select | predicate branch | "
                  "ratio | walk_eval select | walk_eval branch | ratio | walk select | "
                  "walk branch | misses/event select | misses/event branch |")
        md.append("|---|---|---|---|---|---|---|---|---|---|---|---|---|")

        def ratio(a, b):
            return b / a if a and b is not None and a > 0 else None

        def misses(d, q, s):
            return run.cmin((d, q, s, "walk_eval"), "perf_branch_misses")

        for d, q in queries:
            for sel, br in pairs:
                ps, pb = pred(d, q, sel, "min"), pred(d, q, br, "min")
                es, eb = stat((d, q, sel, "walk_eval"), "min"), stat((d, q, br, "walk_eval"),
                                                                     "min")
                if ps is None and es is None:
                    continue
                md.append(f"| {d}/{q} | {sel} | {fmt(L(d, q, sel), 2)} | {fmt(ps)} | "
                          f"{fmt(pb)} | {fmt(ratio(ps, pb), 2)} | {fmt(es)} | {fmt(eb)} | "
                          f"{fmt(ratio(es, eb), 2)} | "
                          f"{fmt(stat((d, q, sel, 'walk'), 'min'))} | "
                          f"{fmt(stat((d, q, br, 'walk'), 'min'))} | "
                          f"{fmt(misses(d, q, sel), 3)} | {fmt(misses(d, q, br), 3)} |")

    # 8. Checks.
    checksums = defaultdict(set)
    for r in run.rows:
        if r.get("bitset_checksum"):
            checksums[(r["dataset"], r["query"])].add(r["bitset_checksum"])
    for k, v in checksums.items():
        if len(v) > 1:
            checks.append(f"FAIL bitset checksum differs across strategies for {k}: {v}")
    md.append("\n## 8. Checks\n")
    md.append("\n".join(f"* {c}" for c in checks) if checks else
              "* all walk decision counts equal the real walk's; L identical across "
              "layouts and regimes; bitset checksums identical across strategies")
    md.append(f"\n{len(run.rows)} ok runs read.")

    # 9. The backlog items' numbers, next to an older run's (--then).
    then = Run(args.then) if args.then else None
    now_m = item_metrics(run)
    then_m = {(i, n): v for i, n, v, _ in item_metrics(then)} if then else {}
    md.append("\n## 9. Backlog items 45, 56, 58, 59: the numbers\n")
    md.append(f"Tree: {run.tree_strategy('_branch', run.improved_switches()) or '-'} "
              f"(and its `_select` twin). Minimum over repeats. "
              + (f"**then** = `{args.then}` ({then.stage}, tree "
                 f"{then.tree_strategy('_branch', then.improved_switches()) or '-'}; "
                 "engine switches as that run had them, so +lit is new since S11)."
                 if then else "Pass `--then <older run>` to compare."))
    for item, title in (("59", "Item 59: the fixed cost per event"),
                        ("58", "Item 58: the work around the walk"),
                        ("56", "Item 56: a cost per kind of test"),
                        ("45", "Item 45: shorter paths that are not faster")):
        rows9 = [(n, v, u) for i, n, v, u in now_m if i == item]
        if not rows9:
            continue
        md.append(f"\n### {title}\n")
        md.append("| metric | now | then | unit |" if then else "| metric | now | unit |")
        md.append("|---|---|---|---|" if then else "|---|---|---|")
        for n, v, u in rows9:
            digits = 2 if u in ("x", "/event") else 1
            if then:
                md.append(f"| {n} | {fmt(v, digits)} | {fmt(then_m.get((item, n)), digits)} "
                          f"| {u} |")
            else:
                md.append(f"| {n} | {fmt(v, digits)} | {u} |")

    text = "\n".join(md) + "\n"
    (args.out_dir / f"{stage_name}_ANALYSIS.md").write_text(text)
    print(text)


if __name__ == "__main__":
    main()
