"""S21 (backlog item 67): what every switch is worth, against both baselines.

The design (supervisor meeting 2026-12-16): start from the full configuration
and turn one switch off at a time ("leave-one-out"), which measures what each
switch gives in the configuration that would be shipped. Around it:
  * the endpoints: today's engine (everything off), the improved baseline
    (the baseline with every engine-only switch), the tree in today's engine,
    the full tree;
  * "alone" for the engine switches (one switch on, from all off). A switch's
    gain alone and its gain in context differ when it interacts with the
    others (`+fold`/`+ref` are worth more once `+weak` removed the name
    lookups); the ratio of the two is reported as the interaction.
Every combination (2^10) is out of reach, and leave-one-out + alone answers
the two questions the thesis asks.

This file is the ONE place the study is defined: the spec below generates
every configuration, run_overnight.sh reads them from `configs`, and the
analysis reads the same spec, so it never parses strategy names. To change
the study (new switch, different full tree), edit the spec and run `check`.

Subcommands:
  configs [--part baseline|tree|all]   print the strategy names, one per line
  check --build-dir DIR                every configuration parses and builds
                                       (core_bench --dump-tree on one query)
  eta --query-dir D --queries ... [--exclude ...] --configs N
                                       run count and a rough duration
  structure --build-dir DIR --out CSV --query-dir D --queries ... [--exclude ...]
                                       no timing: per tree configuration and
                                       query, trees, leaves and the event types
                                       evaluated directly (leaf cap etc.), from
                                       the evaluator's describe() line
  analyse RUN_DIR                      ABLATION.md + ablation.csv from the
                                       S21 stage directories under RUN_DIR

Numbers: the minimum over repeats of ns per event (tree_vs_baseline.py's
loaders). E = the whole run (plain), P-H = the predicate phase (predicate -
calib, one H per query). A gain is time without / time with, so above 1 the
switch helps.
"""

import argparse
import csv
import re
import statistics as st
import subprocess
import sys
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from tree_vs_baseline import MIN_PH_NS, TIE, Run, fmt, gmean, load  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent

# ---- The spec ---------------------------------------------------------------

# Engine switches (EngineOptions.switches), applied to both evaluators, in the
# order core_bench prints them. NEEDS: a switch that cannot exist without
# another (`+lit` refines `+weak`'s copies; core_bench refuses it alone).
ENGINE_SWITCHES = ["fold", "ref", "weak", "lit"]
NEEDS = {"lit": ["weak"]}

# The full tree, as core_bench's name parts (strategy_without_switches in
# src/tests/benchmarking/core_bench.cpp). "" = the option is off; layout ""
# is the default walk (the branch walk since 2026-12-04).
TREE_FULL = {
    "interned": True,         # _interned: string literals interned for Z3 (B3)
    "merge": True,            # _merge: identical opaque atoms merged (B4)
    "split": "",              # _pred / _hyb (B9); not in the full tree
    "short_circuit": "skip_obdd",  # _skip (B5) and _obdd (B6)
    "cap": False,             # _capP (item 65); not in the full tree
    "nway": "2i",             # _nway2i: integer equality switch (C5 / G's C6)
    "order": "",              # _ord<TAG> (B7); needs order files, not here
    "layout": "",             # "" = branch walk (C4); "select" = the old one
}


def _drop_short_circuit(part):
    def drop(opts):
        parts = [p for p in opts["short_circuit"].split("_") if p and p != part]
        return {**opts, "short_circuit": "_".join(parts)}
    return drop


# Tree options removed one at a time from the full tree. Each maps the full
# options to the options without it. `pair` names another drop to compare
# with as well: the branch walk can only be removed together with the
# equality switch (_nway needs the branch walk), so the walk's own effect is
# "without the switch" against "without the switch and the walk".
TREE_DROPS = {
    "interned": {"drop": lambda o: {**o, "interned": False}},
    "merge": {"drop": lambda o: {**o, "merge": False}},
    "skip": {"drop": _drop_short_circuit("skip")},
    "obdd": {"drop": _drop_short_circuit("obdd")},
    "nway": {"drop": lambda o: {**o, "nway": ""}},
    "branch": {"drop": lambda o: {**o, "layout": "select", "nway": ""}, "pair": "nway"},
}


def tree_name(o):
    name = "minterm_tree"
    if o["interned"]:
        name += "_interned"
    if o["merge"]:
        name += "_merge"
    if o["split"]:
        name += "_" + o["split"]
    if o["short_circuit"]:
        name += "_" + o["short_circuit"]
    if o["cap"]:
        name += "_capP"
    if o["nway"]:
        name += "_nway" + o["nway"]
    if o["order"]:
        name += "_ord" + o["order"]
    if o["layout"]:
        name += "_" + o["layout"]
    return name


def with_switches(prefix, switches):
    on = [s for s in ENGINE_SWITCHES if s in switches]
    return prefix + "".join("+" + s for s in on)


def closure(switches):
    """The switches plus what they need."""
    out = set(switches)
    for s in list(out):
        out |= set(NEEDS.get(s, []))
    return out


def without(switches, removed):
    """All switches but `removed` and every switch that needs it."""
    gone = {removed} | {s for s, needs in NEEDS.items() if removed in needs}
    return set(switches) - gone


@dataclass(frozen=True)
class Config:
    strategy: str
    evaluator: str  # "baseline" or "tree"
    role: str       # none, full, loo:<switch>, alone:<switch>, drop:<option>
    ref: str        # the role it is compared with (the gain's numerator's other side)


def configs(part="all"):
    full_sw = set(ENGINE_SWITCHES)
    out = []
    prefixes = []
    if part in ("baseline", "all"):
        prefixes.append(("baseline", "baseline"))
    if part in ("tree", "all"):
        prefixes.append(("tree", tree_name(TREE_FULL)))
    for evaluator, prefix in prefixes:
        out.append(Config(with_switches(prefix, set()), evaluator, "none", ""))
        out.append(Config(with_switches(prefix, full_sw), evaluator, "full", ""))
        for s in ENGINE_SWITCHES:
            out.append(Config(with_switches(prefix, without(full_sw, s)), evaluator,
                              f"loo:{s}", "full"))
        for s in ENGINE_SWITCHES:
            needs = closure(NEEDS.get(s, []))
            ref = f"alone:{NEEDS[s][-1]}" if needs else "none"
            out.append(Config(with_switches(prefix, closure({s})), evaluator,
                              f"alone:{s}", ref))
        if evaluator == "tree":
            for option, spec in TREE_DROPS.items():
                opts = spec["drop"](TREE_FULL)
                if opts == TREE_FULL:
                    continue  # the option is not in the full tree
                out.append(Config(with_switches(tree_name(opts), full_sw), "tree",
                                  f"drop:{option}", "full"))
    names = [c.strategy for c in out]
    dup = {n for n in names if names.count(n) > 1}
    if dup:
        raise SystemExit(f"the spec generates duplicate strategies: {sorted(dup)}")
    return out


def by_role(cfgs):
    return {(c.evaluator, c.role): c for c in cfgs}


# ---- check / structure (no timing) -----------------------------------------

CHECK_QUERY = ("taxis", "queries", "q1_any.txt")  # strings, ANDs: every option acts
SUMMARY = re.compile(r"(\d+) trees with (\d+) leaves in total")
DIRECT = re.compile(r"event type (\d+) evaluated directly \(([^)]*)\)")


def dump_tree(build_dir, dataset, query_dir, query, strategy, timeout=600):
    return subprocess.run(
        [str(build_dir / "core_bench"), "--dataset", dataset, "--query-dir", query_dir,
         "--query", query, "--strategy", strategy, "--dump-tree"],
        capture_output=True, text=True, timeout=timeout)


def cmd_check(args):
    bad = 0
    dataset, qdir, query = CHECK_QUERY
    for c in configs():
        r = dump_tree(args.build_dir, dataset, qdir, query, c.strategy)
        ok = r.returncode == 0
        bad += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {c.evaluator:8} {c.role:14} {c.strategy}")
        if not ok:
            print("     " + (r.stderr or r.stdout).strip().splitlines()[-1])
    print(f"{len(configs())} configurations, {bad} failed")
    return 1 if bad else 0


def expand(args):
    import tracy_runs  # noqa: E402  (same directory; only for its query globbing)
    return tracy_runs.expand_queries(args.queries, args.query_dir, set(args.exclude))


# Seconds per core_bench process on past nights (S16-S20: ~19 min per
# configuration for 74 real queries x 3 methods x 3 repeats), for the ETA only.
SECONDS_PER_RUN = 1.7


def cmd_eta(args):
    runs = len(expand(args)) * args.configs * args.methods * args.repeats
    print(f"{runs} runs, about {runs * SECONDS_PER_RUN / 3600:.1f} h "
          f"(at {SECONDS_PER_RUN} s per run, before cool-downs)")
    return 0


def cmd_structure(args):
    queries = expand(args)
    rows = []
    for dataset, query in queries:
        for c in configs("tree"):
            r = dump_tree(args.build_dir, dataset, args.query_dir, query, c.strategy)
            text = r.stdout + r.stderr
            line = next((ln for ln in text.splitlines() if "Predicate evaluation:" in ln), "")
            m = SUMMARY.search(line)
            direct = DIRECT.findall(line)
            rows.append({
                "dataset": dataset, "query": query, "strategy": c.strategy,
                "role": c.role, "status": "ok" if r.returncode == 0 and m else "failed",
                "trees": m.group(1) if m else "", "leaves": m.group(2) if m else "",
                "direct_types": len(direct),
                "direct_reasons": "; ".join(f"type {t}: {why}" for t, why in direct),
                "split_on_predicates": line.count("split on whole predicates"),
            })
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with open(args.out, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]) if rows else ["dataset"])
        w.writeheader()
        w.writerows(rows)
    print(f"{len(rows)} rows -> {args.out}")
    return 0


# ---- analyse ---------------------------------------------------------------

# The S21 stage directories (run_overnight.sh), each analysed on its own.
STAGE_DIRS = [("S21a: real queries", "s21a_real"),
              ("S21b: synthetic, smart_homes", "s21b_syn_smart_homes"),
              ("S21c: synthetic, taxis", "s21c_syn_taxis")]


def ratios(run, qs, slow, fast, metric):
    """Per query slow / fast (above 1: `fast` is faster), for E or P-H."""
    out = []
    for d, q in qs:
        a = getattr(run, metric)(d, q, slow)
        b = getattr(run, metric)(d, q, fast)
        if a is None or b is None or b <= 0:
            continue
        if metric == "PH" and (a < MIN_PH_NS or b < MIN_PH_NS):
            continue
        out.append(a / b)
    return out


def stats(xs):
    if not xs:
        return "- | - | -"
    wins = sum(x > 1 + TIE for x in xs)
    losses = sum(x < 1 - TIE for x in xs)
    return f"{fmt(gmean(xs))} | {fmt(st.median(xs))} | {wins}/{len(xs) - wins - losses}/{losses}"


def groups(qs):
    out = [("all", qs)]
    for d in sorted({d for d, _ in qs}):
        out.append((d, [x for x in qs if x[0] == d]))
    return out


def gain_row(label, run, qs, slow, fast):
    e = ratios(run, qs, slow, fast, "E")
    ph = ratios(run, qs, slow, fast, "PH")
    return f"| {label} | {len(e)} | {stats(e)} | {stats(ph)} |", e, ph


GAIN_HEAD = ("| comparison | queries | E gain geomean | E median | E w/t/l | "
             "P-H gain geomean | P-H median | P-H w/t/l |\n|---|---|---|---|---|---|---|---|")


def correctness(run, cfgs):
    """Checksums and match counts must not depend on the configuration."""
    names = {c.strategy for c in cfgs}
    sums, matches = defaultdict(set), defaultdict(set)
    for r in run.rows:
        if r["strategy"] not in names:
            continue
        key = (r["dataset"], r["query"])
        if r.get("bitset_checksum"):
            sums[key].add(r["bitset_checksum"])
        if r["method"] == "plain" and r.get("matches") not in (None, ""):
            matches[key].add(r["matches"])
    fails = [f"FAIL checksum {d}/{q}: {len(v)} distinct"
             for (d, q), v in sums.items() if len(v) > 1]
    fails += [f"FAIL matches {d}/{q}: {sorted(v)}" for (d, q), v in matches.items() if len(v) > 1]
    return fails


def analyse_stage(title, stage_dir, md, csv_rows):
    run = Run(load(stage_dir / "manifest.csv"))
    cfgs = configs()
    roles = by_role(cfgs)
    present = {r["strategy"] for r in run.rows}
    missing = [c for c in cfgs if c.strategy not in present]
    qs = run.queries
    s = lambda ev, role: roles[(ev, role)].strategy  # noqa: E731

    md.append(f"## {title}\n\nSource: `{stage_dir}`, {len(qs)} queries, "
              f"{len(present & {c.strategy for c in cfgs})} of {len(cfgs)} configurations.\n")
    fails = correctness(run, cfgs)
    md.append("\n".join(fails) + "\n" if fails else "Correctness: PASS (one bitset checksum "
              "and one match count per query across every configuration).\n")
    if missing:
        md.append("Missing configurations (their rows show `-`): "
                  + ", ".join(f"`{c.strategy}` ({c.evaluator} {c.role})" for c in missing) + "\n")

    # 1. The four engines.
    md.append("### 1. The four engines\n")
    pairs = [("improved baseline vs today's baseline", ("baseline", "none"), ("baseline", "full")),
             ("full tree vs today's baseline", ("baseline", "none"), ("tree", "full")),
             ("full tree vs improved baseline", ("baseline", "full"), ("tree", "full")),
             ("tree in today's engine vs today's baseline", ("baseline", "none"), ("tree", "none")),
             ("full tree vs tree in today's engine", ("tree", "none"), ("tree", "full"))]
    for gname, gqs in groups(qs):
        md.append(f"**{gname}**\n\n{GAIN_HEAD}")
        for label, slow, fast in pairs:
            md.append(gain_row(label, run, gqs, s(*slow), s(*fast))[0])
        md.append("")

    # 2. Engine switches, per evaluator.
    md.append("### 2. Engine switches: alone, in context, interaction\n\n"
              "alone = without it / with it, starting from all off (for a switch that "
              "needs another, from that one alone); in context = full without it / full; "
              "interaction = in context / alone (above 1: worth more with the others on). "
              "Removing a switch also removes the switches that need it.\n")
    for evaluator in ("baseline", "tree"):
        md.append(f"**{evaluator}**\n\n| switch | alone E | alone P-H | in context E | "
                  "in context P-H | interaction E | interaction P-H |\n"
                  "|---|---|---|---|---|---|---|")
        for sw in ENGINE_SWITCHES:
            a = roles[(evaluator, f"alone:{sw}")]
            ref = s(evaluator, a.ref)
            alone_e = gmean(ratios(run, qs, ref, a.strategy, "E"))
            alone_ph = gmean(ratios(run, qs, ref, a.strategy, "PH"))
            ctx_e = gmean(ratios(run, qs, s(evaluator, f"loo:{sw}"), s(evaluator, "full"), "E"))
            ctx_ph = gmean(ratios(run, qs, s(evaluator, f"loo:{sw}"), s(evaluator, "full"), "PH"))
            inter = lambda c, al: None if c is None or not al else c / al  # noqa: E731
            md.append(f"| `+{sw}` | {fmt(alone_e)} | {fmt(alone_ph)} | {fmt(ctx_e)} | "
                      f"{fmt(ctx_ph)} | {fmt(inter(ctx_e, alone_e))} | "
                      f"{fmt(inter(ctx_ph, alone_ph))} |")
        md.append("")

    # 3. Tree options, removed one at a time from the full tree.
    md.append("### 3. Tree options, each removed from the full tree\n\n"
              "gain = full tree without the option / full tree.\n")
    for gname, gqs in groups(qs):
        md.append(f"**{gname}**\n\n{GAIN_HEAD}")
        for option, spec in TREE_DROPS.items():
            if ("tree", f"drop:{option}") not in roles:
                continue
            md.append(gain_row(f"`{option}`", run, gqs, s("tree", f"drop:{option}"),
                               s("tree", "full"))[0])
            if "pair" in spec:
                md.append(gain_row(f"`{option}` alone (vs without `{spec['pair']}`)", run, gqs,
                                   s("tree", f"drop:{option}"),
                                   s("tree", f"drop:{spec['pair']}"))[0])
        md.append("")

    # 4. Structure (no timing): event types that got no tree.
    structure = stage_dir / "structure.csv"
    if structure.exists():
        md.append("### 4. Trees and fallbacks per tree configuration (no timing)\n\n"
                  "| configuration | queries | leaves (sum) | event types evaluated directly | "
                  "queries with one |\n|---|---|---|---|---|")
        srows = list(csv.DictReader(open(structure)))
        for c in configs("tree"):
            rows = [r for r in srows if r["strategy"] == c.strategy and r["status"] == "ok"]
            leaves = sum(int(r["leaves"]) for r in rows if r["leaves"])
            direct = sum(int(r["direct_types"]) for r in rows)
            with_direct = sum(int(r["direct_types"]) > 0 for r in rows)
            md.append(f"| {c.role} | {len(rows)} | {leaves} | {direct} | {with_direct} |")
        md.append("")

    for d, q in qs:
        for c in cfgs:
            csv_rows.append({"stage": stage_dir.name, "dataset": d, "query": q,
                             "evaluator": c.evaluator, "role": c.role, "strategy": c.strategy,
                             "E_ns": fmt(run.E(d, q, c.strategy), 3),
                             "PH_ns": fmt(run.PH(d, q, c.strategy), 3)})


def cmd_analyse(args):
    md = ["# S21: ablation of every switch, against both baselines\n",
          "Configurations (from `tests/benchmark/ablation.py`): "
          + ", ".join(f"`{c.strategy}`" for c in configs()) + ".\n",
          f"Ties within ±{TIE:.0%}; P-H comparisons leave out queries whose P-H is below "
          f"{MIN_PH_NS} ns on either side.\n"]
    csv_rows = []
    found = 0
    for title, name in STAGE_DIRS:
        if (args.run_dir / name / "manifest.csv").exists():
            found += 1
            analyse_stage(title, args.run_dir / name, md, csv_rows)
    if not found:
        raise SystemExit(f"no S21 stage directory ({', '.join(n for _, n in STAGE_DIRS)}) "
                         f"under {args.run_dir}")
    (args.run_dir / "ABLATION.md").write_text("\n".join(md) + "\n")
    with open(args.run_dir / "ablation.csv", "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(csv_rows[0]))
        w.writeheader()
        w.writerows(csv_rows)
    print(f"wrote {args.run_dir / 'ABLATION.md'} and ablation.csv")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sp = ap.add_subparsers(dest="cmd", required=True)
    p = sp.add_parser("configs")
    p.add_argument("--part", choices=["baseline", "tree", "all"], default="all")
    p = sp.add_parser("check")
    p.add_argument("--build-dir", type=Path, default=REPO / "build/Release-opt")
    p = sp.add_parser("structure")
    p.add_argument("--build-dir", type=Path, default=REPO / "build/Release-opt")
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--query-dir", default="queries_optimization")
    p.add_argument("--queries", nargs="+", required=True)
    p.add_argument("--exclude", nargs="*", default=[])
    p = sp.add_parser("eta")
    p.add_argument("--query-dir", default="queries_optimization")
    p.add_argument("--queries", nargs="+", required=True)
    p.add_argument("--exclude", nargs="*", default=[])
    p.add_argument("--configs", type=int, required=True)
    p.add_argument("--methods", type=int, default=3)
    p.add_argument("--repeats", type=int, default=3)
    p = sp.add_parser("analyse")
    p.add_argument("run_dir", type=Path)
    args = ap.parse_args()
    if args.cmd == "configs":
        print("\n".join(c.strategy for c in configs(args.part)))
        return 0
    return {"check": cmd_check, "structure": cmd_structure, "eta": cmd_eta,
            "analyse": cmd_analyse}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())
