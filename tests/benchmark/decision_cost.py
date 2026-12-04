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

Layout names: the branch walk is the default since 2026-12-04; before, the
select walk was. S10 and S11 runs up to that day name the select walk with no
suffix, later runs name it `_select`. load() makes every tree's layout
explicit from the run directory's date (YYYYMMDD_...), so the tables always
say which walk a row is.

  .venv/bin/python tests/benchmark/decision_cost.py <OUT_DIR>

Writes S10_ANALYSIS.md (S11_ANALYSIS.md for an S11 run) into OUT_DIR and
prints it.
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


def explicit_layout(name, default_suffix):
    """A tree strategy without a layout suffix gets the default it ran with."""
    if not name.startswith("minterm_tree"):
        return name
    base, tail = (name[: -len(ALL)], ALL) if name.endswith(ALL) else (name, "")
    if any(base.endswith(suffix) for suffix, _ in LAYOUTS):
        return name
    return base + default_suffix + tail


def run_day(out_dir):
    m = re.match(r"^(\d{8})_", out_dir.resolve().name)
    return int(m.group(1)) if m else None


def load(out_dir):
    rows = []
    manifests = sorted(out_dir.glob("s10*/manifest.csv")) + sorted(
        out_dir.glob("s11*/manifest.csv"))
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
    """-> (regime, variant, layout suffix). variant: baseline, T, T_skip, T_obdd..."""
    regime = "improved" if name.endswith(ALL) else "today"
    base = name[: -len(ALL)] if name.endswith(ALL) else name
    if base == "baseline":
        return regime, "baseline", None
    for suffix, _ in sorted(LAYOUTS, key=lambda x: -len(x[0])):
        if suffix and base.endswith(suffix):
            return regime, base[: -len(suffix)], suffix
    return regime, base, ""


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


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("out_dir", type=Path)
    args = ap.parse_args()
    rows = load(args.out_dir)
    if not rows:
        raise SystemExit(f"no ok S10/S11 runs under {args.out_dir}")
    stage_name = "S11" if any(r["_stage"].startswith("s11") for r in rows) else "S10"

    # ns/event per (dataset, query, strategy, method) over repeats; perf counts
    # per event the same way (minimum over repeats, like the time).
    ns = defaultdict(list)
    counts = defaultdict(lambda: defaultdict(list))
    lbar = {}
    checks = []
    for r in rows:
        key = (r["dataset"], r["query"], r["strategy"], r["method"])
        events = int(r["event_count"])
        ns[key].append(float(r["loop_s"]) * 1e9 / events)
        for c in PERF:
            if r.get(c):
                counts[key][c].append(int(r[c]) / events)
        if r["method"] in ("walk", "walk_eval") and r.get("walk_decisions"):
            done, expected = int(r["walk_decisions"]), int(r["walk_expected_decisions"])
            if done != expected:
                checks.append(f"FAIL walk decisions {r['label']}: {done} != {expected}")
            _, variant, _ = split_strategy(r["strategy"])
            lk = (r["dataset"], r["query"], variant)
            value = done / events
            if lk in lbar and abs(lbar[lk] - value) > 1e-9:
                checks.append(f"FAIL L differs across layouts/regimes for {lk}: "
                              f"{lbar[lk]:.4f} vs {value:.4f}")
            lbar.setdefault(lk, value)

    def stat(key, how):
        v = ns.get(key)
        if not v:
            return None
        return min(v) if how == "min" else st.median(v)

    def pred(d, q, s, how):
        p, h = stat((d, q, s, "predicate"), how), stat((d, q, s, "calib"), how)
        return None if p is None or h is None else p - h

    def L(d, q, s):
        _, variant, _ = split_strategy(s)
        return lbar.get((d, q, variant))

    def n_of(q):
        m = N_FAMILIES.match(q)
        return None if m is None else int(m.group(2)) + (1 if m.group(3) else 0)

    queries = sorted({(r["dataset"], r["query"]) for r in rows})
    strategies = sorted({r["strategy"] for r in rows})
    groups = {
        "smart_homes (integer comparisons)": [x for x in queries if x[0] == "smart_homes"],
        "taxis (interned strings, AND, real)": [x for x in queries if x[0] == "taxis"],
    }

    md = [f"# {stage_name}: what a tree decision costs now\n",
          f"Source: `{args.out_dir}`. ns per event; slopes are ns per decision (trees) "
          "or per predicate (baseline). **min** = minimum over repeats (headline, "
          "item 26's estimator), **med** = median over repeats (check). "
          "Ratios and fits use the same estimator throughout.\n"]

    # 1. ns per decision, per regime x variant x layout, per query group.
    md.append("## 1. Predicate time per decision, by layout (items 50, 46)\n")
    md.append("Fit of P - H against the exact tests per event L, over a group's "
              "queries.\n")
    for gname, qs in groups.items():
        md.append(f"\n### {gname}\n")
        md.append("| regime | tree | layout | slope min | slope med | fixed min | R² | points |")
        md.append("|---|---|---|---|---|---|---|---|")
        for s in strategies:
            regime, variant, suffix = split_strategy(s)
            if variant == "baseline":
                continue
            f_min = fit([(L(d, q, s), pred(d, q, s, "min")) for d, q in qs])
            f_med = fit([(L(d, q, s), pred(d, q, s, "med")) for d, q in qs])
            if f_min is None:
                continue
            label = dict(LAYOUTS)[suffix]
            md.append(f"| {regime} | {variant} | {label} | {fmt(f_min[0], 2)} | "
                      f"{fmt(f_med[0] if f_med else None, 2)} | {fmt(f_min[1])} | "
                      f"{fmt(f_min[2], 3)} | {f_min[3]} |")
        # Baseline per predicate, from the families whose n is in the name.
        for regime in ("today", "improved"):
            s = "baseline" + (ALL if regime == "improved" else "")
            f_min = fit([(n_of(q), pred(d, q, s, "min")) for d, q in qs if n_of(q)])
            if f_min:
                md.append(f"\nBaseline, {regime}: **{fmt(f_min[0], 2)} ns per predicate** "
                          f"(fixed {fmt(f_min[1])}, R² {fmt(f_min[2], 3)}, "
                          f"{f_min[3]} queries).")

    # 2. The walk alone and walk + atoms, per layout.
    md.append("\n## 2. The walk alone (`walk`) and walk + real atoms (`walk_eval`)\n")
    for gname, qs in groups.items():
        md.append(f"\n### {gname}\n")
        md.append("| regime | tree | layout | walk slope | walk_eval slope | "
                  "walk_eval - walk |")
        md.append("|---|---|---|---|---|---|")
        for s in strategies:
            regime, variant, suffix = split_strategy(s)
            if variant == "baseline":
                continue
            fw = fit([(L(d, q, s), stat((d, q, s, "walk"), "min")) for d, q in qs])
            fe = fit([(L(d, q, s), stat((d, q, s, "walk_eval"), "min")) for d, q in qs])
            if fw is None and fe is None:
                continue
            diff = fe[0] - fw[0] if fw and fe else None
            md.append(f"| {regime} | {variant} | {dict(LAYOUTS)[suffix]} | "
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
            regime, variant, suffix = split_strategy(s)
            if variant == "baseline" or suffix not in ("_select", "_branch"):
                continue
            fw = fit([(L(d, q, s), stat((d, q, s, "walk"), "min")) for d, q in qs])
            fe = fit([(L(d, q, s), stat((d, q, s, "walk_eval"), "min")) for d, q in qs])
            fp = fit([(L(d, q, s), pred(d, q, s, "min")) for d, q in qs])
            b = "baseline" + (ALL if regime == "improved" else "")
            fb = fit([(n_of(q), pred(d, q, b, "min")) for d, q in qs if n_of(q)])
            if not (fw and fe and fp):
                continue
            md.append(f"| {gname.split(' ')[0]} | {regime} | {variant}{suffix} | "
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
        regime, variant, suffix = split_strategy(s)
        if suffix not in (None, "_select", "_branch"):
            continue
        for fam in ("eq_never", "eq_ladder"):
            qs = [(d, q) for d, q in queries
                  if re.match(rf"^{fam}_\d+\.txt$", q) and d == "smart_homes"]
            x = (lambda d, q: n_of(q)) if variant == "baseline" else (lambda d, q: L(d, q, s))
            fp = fit([(x(d, q), pred(d, q, s, "min")) for d, q in qs])
            fw = fit([(x(d, q), stat((d, q, s, "walk"), "min")) for d, q in qs])
            fe = fit([(x(d, q), stat((d, q, s, "walk_eval"), "min")) for d, q in qs])
            if fp or fw or fe:
                md.append(f"| {s} | {fam} | {fmt(fp[0] if fp else None, 2)} | "
                          f"{fmt(fw[0] if fw else None, 2)} | "
                          f"{fmt(fe[0] if fe else None, 2)} |")

    # 5. Hardware counters (S10b).
    perf_keys = [k for k in counts if counts[k]]
    if perf_keys:
        md.append("\n## 5. Hardware counters per event (S10b, minimum over repeats)\n")
        md.append("`predicate` rows have the calib run's counts subtracted (like H). "
                  "Per decision = per event / L.\n")
        md.append("| query | strategy | method | L | cycles | IPC | branches | "
                  "branch misses | misses / decision | L1d misses |")
        md.append("|---|---|---|---|---|---|---|---|---|---|")

        def cmin(key, c):
            v = counts.get(key, {}).get(c)
            return min(v) if v else None

        for (d, q, s, m) in sorted(perf_keys):
            if m == "calib":
                continue
            vals = {c: cmin((d, q, s, m), c) for c in PERF}
            if m == "predicate":
                for c in PERF:
                    h = cmin((d, q, s, "calib"), c)
                    if vals[c] is not None and h is not None:
                        vals[c] -= h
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

    # 6. Item 45: and_rare_x4, skip vs obdd.
    md.append("\n## 6. Item 45: and_rare_x4, skip vs obdd (every switch, select walk)\n")
    md.append("| query | strategy | L | predicate | walk | walk_eval | branch misses / event |")
    md.append("|---|---|---|---|---|---|---|")
    for d, q in queries:
        if not q.startswith("and_rare_") or not q.endswith("x4.txt"):
            continue
        for s in ("baseline" + ALL, TREE + "_select" + ALL, TREE + "_skip_select" + ALL,
                  TREE + "_obdd_select" + ALL):
            p = pred(d, q, s, "min")
            if p is None:
                continue
            bm = counts.get((d, q, s, "predicate"), {}).get("perf_branch_misses")
            bh = counts.get((d, q, s, "calib"), {}).get("perf_branch_misses")
            misses = min(bm) - min(bh) if bm and bh else None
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
                  "runs' counters (measured directly, no subtraction), when S11's perf "
                  "part ran.\n")
        md.append("| query | select strategy | L | predicate select | predicate branch | "
                  "ratio | walk_eval select | walk_eval branch | ratio | walk select | "
                  "walk branch | misses/event select | misses/event branch |")
        md.append("|---|---|---|---|---|---|---|---|---|---|---|---|---|")

        def ratio(a, b):
            return b / a if a and b is not None and a > 0 else None

        def misses(d, q, s):
            v = counts.get((d, q, s, "walk_eval"), {}).get("perf_branch_misses")
            return min(v) if v else None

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
    for r in rows:
        if r.get("bitset_checksum"):
            checksums[(r["dataset"], r["query"])].add(r["bitset_checksum"])
    for k, v in checksums.items():
        if len(v) > 1:
            checks.append(f"FAIL bitset checksum differs across strategies for {k}: {v}")
    md.append("\n## 8. Checks\n")
    md.append("\n".join(f"* {c}" for c in checks) if checks else
              "* all walk decision counts equal the real walk's; L identical across "
              "layouts and regimes; bitset checksums identical across strategies")
    md.append(f"\n{len(rows)} ok runs read.")

    text = "\n".join(md) + "\n"
    (args.out_dir / f"{stage_name}_ANALYSIS.md").write_text(text)
    print(text)


if __name__ == "__main__":
    main()
