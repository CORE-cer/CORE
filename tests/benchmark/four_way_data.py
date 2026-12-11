"""Build the data of the Four-Way Engine Comparison artifact from overnight runs.

The artifact (guides/artifact-sources/four_way/: template.html + data.json,
joined into index.html) compares four engines on every real and synthetic
query: the baseline and the minterm tree, each without and with the engine
switches (backlog items 18, 35, 8). Its numbers are the replay decomposition
of each query (decompose.py's decomposition.csv: whole event E, predicate,
automaton, output, harness H, compile, matches, events), so this script only
selects and renames; it computes nothing new.

Output (JSON, one object):
  real, syn  one row per query: {dataset, query, night, OB, NB, OT, NT[, x][, L]}
             OB/NB = baseline without/with the switches, OT/NT = the tree
             without/with them; each {E, pred, auto, out, H, c, m, n}.
             x = extra tree variants for the short-circuit section (taxis):
             T+all (tree + switches, no short-circuit), skip, obdd (each alone,
             with the switches), OT+sc (both, without the switches).
             L = tests per event from `core_bench --path-diff` (tree, skip,
             obdd, skip_obdd), the share of events whose path got longer (%)
             and the largest increase.
  abl        the switch ablation: {dataset, query, kind: real|syn, s: {name:
             {pred, E}}}, where name is "baseline" or "tree", plus the switch
             suffix ("+fold", ...).

A source is DIR:NIGHT:TREE_OFF:TREE_ON[:new]. DIR holds decomposition.csv,
NIGHT is the label shown in the artifact, TREE_OFF/TREE_ON are the tree's
strategy names without/with the switches. Sources are read in order and a
later one replaces an earlier one's row for the same query, unless it ends in
`:new` (then it only adds queries not seen yet).

Usage (the branch-walk data, S13; the extras and ablation from the night of
2026-12-04):
  .venv/bin/python tests/benchmark/four_way_data.py \\
    --real R/20261204_s13/s13_real_decomp:S13:$T13:$T13+fold+ref+weak \\
    --syn  R/20261204_s13/s13_corpus_decomp:S13:$T13:$T13+fold+ref+weak \\
    --extras R/20261204_s9b/s9_real_decomp R/20261204_s9b/s9_and_decomp \\
    --paths tests/benchmark/results/structure_s9/path_diff.jsonl \\
    --ablation R/20261205_s7s8a/s8a_ablation_real_decomp:real:$T13 \\
               R/20261205_s7s8a/s8a_ablation_decomp:syn:$T13 \\
    --out guides/artifact-sources/four_way/data.json
  (R = tests/benchmark/results/overnight, T13 = minterm_tree_interned_merge_skip_obdd)
"""

import argparse
import csv
import json
import sys
from pathlib import Path

SWITCHES = "+fold+ref+weak"
TM = "minterm_tree_interned_merge"
# The extra tree variants of the short-circuit section, by their key in `x`.
EXTRAS = {"T+all": TM + SWITCHES, "skip": TM + "_skip" + SWITCHES,
          "obdd": TM + "_obdd" + SWITCHES, "OT+sc": TM + "_skip_obdd"}
ABLATION_SWITCHES = ("", "+fold", "+ref", "+weak", "+fold+ref", SWITCHES)


def read(directory):
    """decomposition.csv as {(dataset, query without .txt, strategy): row}."""
    path = Path(directory) / "decomposition.csv"
    if not path.exists():
        sys.exit(f"no decomposition.csv in {directory} (run decompose.py on it first)")
    return {(r["dataset"], r["query"].removesuffix(".txt"), r["strategy"]): r
            for r in csv.DictReader(open(path))}


def cell(row):
    """One engine's numbers, rounded as the artifact shows them."""
    def num(key, digits=1):
        return round(float(row[key]), digits)
    return {"E": num("E_ns"), "pred": num("predicate_ns"), "auto": num("automaton_ns"),
            "out": num("output_ns"), "H": num("H_ns"), "c": num("compile_ms", 2),
            "m": int(row["matches"]), "n": int(row["events"])}


def rows_from(sources):
    out = {}
    for spec in sources:
        parts = spec.split(":")
        if len(parts) not in (4, 5) or (len(parts) == 5 and parts[4] != "new"):
            sys.exit(f"bad source '{spec}': expected DIR:NIGHT:TREE_OFF:TREE_ON[:new]")
        directory, night, tree_off, tree_on = parts[:4]
        only_new = len(parts) == 5
        table = read(directory)
        engines = {"OB": "baseline", "NB": "baseline" + SWITCHES, "OT": tree_off, "NT": tree_on}
        for dataset, query in sorted({(d, q) for d, q, _ in table}):
            if only_new and (dataset, query) in out:
                continue
            missing = [s for s in engines.values() if (dataset, query, s) not in table]
            if missing:
                sys.exit(f"{directory}: {dataset}/{query} has no {', '.join(missing)}")
            row = {"dataset": dataset, "query": query, "night": night}
            row.update({k: cell(table[(dataset, query, s)]) for k, s in engines.items()})
            out[(dataset, query)] = row
    return out


def add_extras(rows, directories):
    for directory in directories:
        table = read(directory)
        for (dataset, query), row in rows.items():
            found = {k: table.get((dataset, query, s)) for k, s in EXTRAS.items()}
            if all(found.values()):
                row["x"] = {k: cell(v) for k, v in found.items()}


def add_paths(rows, jsonl):
    """L from `core_bench --path-diff <tree>` runs: one line per variant."""
    per_query = {}
    for line in open(jsonl):
        r = json.loads(line)
        if r.get("status") != "ok":
            continue
        key = (r["dataset"], r["query"].removesuffix(".txt"))
        variant = r["strategy"].removesuffix(SWITCHES).removeprefix(TM).lstrip("_")
        n = r["event_count"]
        entry = per_query.setdefault(key, {"longer": {}, "maxinc": {}})
        entry["tree"] = round(r["other_decisions"] / n, 3)
        entry[variant] = round(r["decisions"] / n, 3)
        entry["longer"][variant] = round(100 * r["longer"] / n, 1)
        entry["maxinc"][variant] = r["max_increase"]
    for key, entry in per_query.items():
        if key in rows:
            rows[key]["L"] = entry


def ablation(specs):
    out = []
    for spec in specs:
        directory, kind, tree = spec.split(":")
        table = read(directory)
        for dataset, query in sorted({(d, q) for d, q, _ in table}):
            s = {}
            for name, strategy in (("baseline", "baseline"), ("tree", tree)):
                for sw in ABLATION_SWITCHES:
                    r = table.get((dataset, query, strategy + sw))
                    if r is None:
                        sys.exit(f"{directory}: {dataset}/{query} has no {strategy + sw}")
                    s[name + sw] = {"pred": round(float(r["predicate_ns"]), 1),
                                    "E": round(float(r["E_ns"]), 1)}
            out.append({"dataset": dataset, "query": query, "kind": kind, "s": s})
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--real", nargs="+", required=True, help="DIR:NIGHT:TREE_OFF:TREE_ON[:new]")
    ap.add_argument("--syn", nargs="+", required=True, help="DIR:NIGHT:TREE_OFF:TREE_ON[:new]")
    ap.add_argument("--extras", nargs="*", default=[],
                    help="decomposition dirs with the short-circuit variants (taxis)")
    ap.add_argument("--paths", type=Path, help="path_diff.jsonl from core_bench --path-diff")
    ap.add_argument("--ablation", nargs="*", default=[], help="DIR:KIND:TREE (KIND real or syn)")
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()

    real, syn = rows_from(args.real), rows_from(args.syn)
    for rows in (real, syn):
        add_extras(rows, args.extras)
        if args.paths:
            add_paths(rows, args.paths)
    data = {"real": list(real.values()), "syn": list(syn.values()),
            "abl": ablation(args.ablation)}
    args.out.write_text(json.dumps(data, separators=(",", ":")))
    print(f"{args.out}: {len(data['real'])} real, {len(data['syn'])} synthetic, "
          f"{len(data['abl'])} ablation rows; "
          f"{sum('x' in r for r in data['real'] + data['syn'])} with extras, "
          f"{sum('L' in r for r in data['real'] + data['syn'])} with path lengths")


if __name__ == "__main__":
    main()
