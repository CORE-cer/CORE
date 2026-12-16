"""Structure census of the minterm trees (backlog item 51).

Answers, with numbers instead of guesses, the questions the decision-diagram
study (item 51) raises about the trees the engine actually builds:

  * Would OBDD rule R1 (share identical subgraphs, i.e. turn the tree into a
    DAG, as an ADD/MTBDD package does through its unique table) make the
    trees smaller? -> internal nodes before vs after hash-consing.
  * And with R2 applied too, at every level (backlog item 68)? `reduce()`
    only removes a node whose two children are LEAVES with the same answer;
    a node whose two children are equal SUBTREES is a test that cannot change
    any answer either. R1 + R2 bottom-up until nothing changes is the reduced
    OBDD: the unique smallest diagram for the function the tree computes and
    its order (Bryant). -> internal nodes and path depths after R2 alone (a
    smaller tree, shorter paths) and after R1 + R2 (the DAG).
  * How many different answers does a tree hold? -> distinct leaf bitsets
    (a lower bound on the terminals of ANY diagram for the same predicates,
    shared or not).
  * Are large trees products of unrelated groups of predicates? -> the atoms
    of each tree are split into independent groups (atoms linked when they
    read a common attribute; Z3 can only relate atoms through shared
    attributes), and the tree's paths are projected onto each group. If the
    tree is a product, its leaf count equals the product of the groups' path
    counts, and one tree per group would need only their SUM of leaves.
  * Which event types fell back to direct evaluation (leaf cap), and how
    their predicates split into attribute groups.

No engine change: it runs `core_bench --dump-tree` (build only, no events,
no timing; ~70 ms per query) and parses the printed trees (format:
`tree_printing.hpp`). No Z3 either, beyond what core_bench does to build.

Usage:
    .venv/bin/python tests/benchmark/tree_census.py \
        [--build-dir build/Release-opt] \
        [--strategies minterm_tree minterm_tree_interned_merge_skip_obdd] \
        [--out tests/benchmark/results/census/<YYYYMMDD>]

Writes census.csv (one row per query x strategy x event type) and CENSUS.md
(summaries) to --out.
"""

import argparse
import csv
import datetime
import math
import re
import subprocess
import sys
from collections import defaultdict
from dataclasses import dataclass, field
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
EXPERIMENTS = REPO / "src" / "targets" / "experiments"

# Real queries live in <dataset>/queries, synthetic ones in
# <dataset>/queries_optimization (stocks has no synthetic set).
QUERY_SETS = [
    ("smart_homes", "queries", "real"),
    ("stocks", "queries", "real"),
    ("taxis", "queries", "real"),
    ("smart_homes", "queries_optimization", "syn"),
    ("taxis", "queries_optimization", "syn"),
]

# Every dump line goes through the logger: "<time> [tid] file:line LOG_INFO
# <spaces> root" followed by exactly 9 spaces, then the printer's own text
# (whose leading spaces carry the tree's indentation, so they must be kept).
LOG_LINE = re.compile(r"LOG_\w+\s+root {9}(.*)$")
# A type rebuilt with whole predicates over the leaf cap (item 65) adds
# " (split on whole predicates: <reason>)".
EVENT_TYPE = re.compile(r"^Event type (\d+): (\d+) leaves, (\d+) atoms(?: \(.*\))?$")
EVENT_TYPE_DIRECT = re.compile(r"^Event type (\d+): evaluated directly \((.*)\)$")
SUMMARY = re.compile(r"(\d+) trees with (\d+) leaves in total")
PREDICATE = re.compile(r"^\s*\[(\d+)\] (.*?)\s+\((tree|direct.*)\)$")
# A child line: "|   " / "    " per level above it, then the branch marker.
CHILD = re.compile(r"^((?:[| ]   )*)(\+-- true:  |`-- false: )(.*)$")
LEAF = re.compile(r"^leaf #(\d+) -> (.*?)(?:\s{3}region: .*)?$")


@dataclass
class Node:
    """One parsed tree node. A leaf has `answer` (the printed predicate list,
    e.g. "p2 p3" or "(none)"); an internal node has `atom` and two children."""

    atom: str | None = None
    answer: str | None = None
    true: "Node | None" = None
    false: "Node | None" = None

    def is_leaf(self) -> bool:
        return self.answer is not None


@dataclass
class EventTypeTree:
    event_type: int
    leaves_printed: int
    atoms_printed: int
    root: Node | None = None
    direct_reason: str | None = None  # set when the type fell back
    lines: list[str] = field(default_factory=list)


def attribute_names(dataset: str) -> list[str]:
    """Attribute names declared for the dataset (`name:type` in its
    declaration.core), longest first so `plug_timestamp` wins over `plug`."""
    text = (EXPERIMENTS / dataset / "declaration.core").read_text()
    names = set(re.findall(r"([A-Za-z_][A-Za-z0-9_]*)\s*:\s*[A-Za-z]+", text))
    return sorted(names, key=len, reverse=True)


def attributes_in(text: str, names: list[str]) -> frozenset[str]:
    """The declared attributes an atom or predicate text reads. Matched as
    whole words; the printer shows a comparison as `attr==value`, and string
    values are unquoted, so a value equal to an attribute name would be a
    false link (harmless: it can only merge groups, never split them)."""
    found = set()
    for name in names:
        if re.search(rf"(?<![A-Za-z0-9_]){re.escape(name)}(?![A-Za-z0-9_])", text):
            found.add(name)
    return frozenset(found)


def run_dump(build_dir: Path, dataset: str, query_dir: str, query: str,
             strategy: str) -> list[str] | str:
    """The printer's lines for one query (log prefixes removed), or the
    error core_bench printed when it cannot run the query (e.g. PARTITION BY,
    backlog item 28), so the census lists it instead of stopping."""
    result = subprocess.run(
        [str(build_dir / "core_bench"), "--dataset", dataset,
         "--query-dir", query_dir, "--query", query,
         "--strategy", strategy, "--dump-tree"],
        capture_output=True, text=True, timeout=600,
    )
    if result.returncode != 0:
        return (result.stderr.strip().splitlines() or ["exit %d" % result.returncode])[-1]
    lines = []
    for raw in result.stdout.splitlines():
        m = LOG_LINE.search(raw)
        if m:
            lines.append(m.group(1))
    return lines


def parse_tree(lines: list[str]) -> Node:
    """Rebuilds a tree from its printed lines. The root line has no marker;
    every other line's depth is its marker's position / 4 + 1, and its parent
    is the last node seen one level up (the printer writes true before false,
    pre-order)."""
    def make(content: str) -> Node:
        content = content.strip()
        leaf = LEAF.match(content)
        if leaf:
            return Node(answer=leaf.group(2).strip())
        if not content.endswith(" ?"):
            raise ValueError(f"unexpected tree line: {content!r}")
        return Node(atom=content[:-2])

    root = make(lines[0])
    stack = [root]  # stack[d] = last node seen at depth d
    for line in lines[1:]:
        m = CHILD.match(line)
        if not m:
            raise ValueError(f"unexpected tree line: {line!r}")
        depth = len(m.group(1)) // 4 + 1
        node = make(m.group(3))
        parent = stack[depth - 1]
        if m.group(2).startswith("+"):
            parent.true = node
        else:
            parent.false = node
        del stack[depth:]
        stack.append(node)
    return root


def parse_dump(lines: list[str]):
    """Splits a dump into (summary line, predicates, per-event-type trees)."""
    summary = next((l for l in lines if "MintermTreeEvaluator:" in l), "")
    predicates = []
    trees: list[EventTypeTree] = []
    current: EventTypeTree | None = None
    for line in lines:
        stripped = line.strip()
        pm = PREDICATE.match(line)
        if pm and current is None:
            predicates.append((int(pm.group(1)), pm.group(2), pm.group(3)))
            continue
        em = EVENT_TYPE.match(stripped)
        if em:
            current = EventTypeTree(int(em.group(1)), int(em.group(2)), int(em.group(3)))
            trees.append(current)
            continue
        dm = EVENT_TYPE_DIRECT.match(stripped)
        if dm:
            trees.append(EventTypeTree(int(dm.group(1)), 0, 0, direct_reason=dm.group(2)))
            current = None
            continue
        if current is not None:
            if stripped == "":
                current = None
            else:
                current.lines.append(line[2:] if line.startswith("  ") else line)
    for t in trees:
        if t.direct_reason is None:
            t.root = parse_tree(t.lines)
    return summary, predicates, trees


def paths(node: Node, prefix=()):
    """Every root-to-leaf path as a tuple of (atom, outcome)."""
    if node.is_leaf():
        yield prefix, node.answer
        return
    yield from paths(node.true, prefix + ((node.atom, True),))
    yield from paths(node.false, prefix + ((node.atom, False),))


def hash_consed_size(root: Node) -> tuple[int, int]:
    """(internal nodes, leaves) of the same diagram with R1 applied: equal
    leaves (same answer) and equal internal nodes (same atom, same children
    after sharing) are stored once. This is what an MTBDD package's unique
    table would keep for this exact order and shape."""
    unique: dict[tuple, int] = {}

    def visit(node: Node) -> int:
        if node.is_leaf():
            key = ("leaf", node.answer)
        else:
            key = ("node", node.atom, visit(node.true), visit(node.false))
        if key not in unique:
            unique[key] = len(unique)
        return unique[key]

    visit(root)
    leaves = sum(1 for k in unique if k[0] == "leaf")
    return len(unique) - leaves, leaves


def fully_reduced(root: Node) -> tuple[Node, int, int]:
    """R1 + R2 applied bottom-up until nothing changes (backlog item 68).

    One post-order pass with a unique table, as a BDD package builds: each
    subtree gets an id, equal leaves (same answer) and equal nodes (same
    atom, same child ids) get the same id (R1), and a node whose two
    children get the same id IS that child (R2: its test cannot change any
    answer). Because ids are given after the children are reduced, one pass
    reaches the fixpoint: an R2 removal that makes two subtrees equal is seen
    by their parent.

    Returns (the R2-reduced tree, rebuilt as a tree so its paths can be
    counted, internal nodes of the DAG after R1 + R2, its leaves). Atoms are
    identified by their printed text: two atoms printed alike are taken as
    the same test (they are the same condition), which is what an engine
    pass keyed on the atom's formula would do too."""
    unique: dict[tuple, int] = {}
    rebuilt: dict[int, Node] = {}

    def visit(node: Node) -> int:
        if node.is_leaf():
            key = ("leaf", node.answer)
        else:
            t, f = visit(node.true), visit(node.false)
            if t == f:
                return t  # R2: the test does not matter here
            key = ("node", node.atom, t, f)
        if key not in unique:
            unique[key] = len(unique)
            rebuilt[unique[key]] = (Node(answer=node.answer) if node.is_leaf()
                                    else Node(atom=node.atom, true=rebuilt[key[2]],
                                              false=rebuilt[key[3]]))
        return unique[key]

    root_id = visit(root)
    # Every id in the table is part of the DAG: each one is either the root,
    # a child in its parent's key, or handed up unchanged by an R2 removal.
    leaves = sum(1 for k in unique if k[0] == "leaf")
    return rebuilt[root_id], len(unique) - leaves, leaves


def components(items: list, links) -> list[list]:
    """Connected components (union-find) of `items`, where links(a) gives the
    keys an item carries and two items sharing a key are connected."""
    parent = list(range(len(items)))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    owner: dict = {}
    for i, item in enumerate(items):
        keys = links(item) or {("alone", i)}  # no attribute: its own group
        for key in keys:
            if key in owner:
                parent[find(i)] = find(owner[key])
            else:
                owner[key] = i
    groups = defaultdict(list)
    for i, item in enumerate(items):
        groups[find(i)].append(item)
    return list(groups.values())


def census_row(tree: EventTypeTree, names: list[str]) -> dict:
    """The numbers for one event type's tree (see the module docstring)."""
    all_paths = list(paths(tree.root))
    depths = [len(p) for p, _ in all_paths]
    leaves = len(all_paths)
    internal = leaves - 1  # a full binary tree
    shared_internal, shared_leaves = hash_consed_size(tree.root)
    r2_root, full_internal, full_leaves = fully_reduced(tree.root)
    r2_depths = [len(p) for p, _ in paths(r2_root)]
    atoms = sorted({a for p, _ in all_paths for a, _ in p})
    groups = components(atoms, lambda a: attributes_in(a, names))
    # Each group's path count: the distinct projections of the tree's paths
    # onto the group's atoms. For a tree that is a product of independent
    # groups, leaves == product, and a tree per group needs sum leaves.
    group_paths = []
    for group in groups:
        members = set(group)
        projections = {tuple(step for step in p if step[0] in members)
                       for p, _ in all_paths}
        group_paths.append(len(projections))
    product = math.prod(group_paths) if group_paths else 1
    return {
        "leaves": leaves,
        "internal": internal,
        "max_depth": max(depths),
        "mean_depth": round(sum(depths) / leaves, 2),
        "distinct_answers": len({a for _, a in all_paths}),
        "shared_internal": shared_internal,
        "shared_leaves": shared_leaves,
        "r2_internal": len(r2_depths) - 1,
        "r2_mean_depth": round(sum(r2_depths) / len(r2_depths), 2),
        "r2_max_depth": max(r2_depths),
        "full_internal": full_internal,
        "full_leaves": full_leaves,
        "atoms": len(atoms),
        "groups": len(groups),
        "group_sizes": " ".join(str(len(g)) for g in sorted(groups, key=len, reverse=True)),
        "group_paths": " ".join(str(n) for n in sorted(group_paths, reverse=True)),
        "product_of_groups": product,
        "sum_of_groups": sum(group_paths),
    }


def direct_row(predicates, names) -> dict:
    """For an event type that fell back: how the query's tree predicates
    split into attribute groups (the tree itself was never kept). Predicates
    are not tied to event types in the dump, so this covers all of them."""
    tree_preds = [text for _, text, kind in predicates if kind == "tree"]
    groups = components(tree_preds, lambda t: attributes_in(t, names))
    return {
        "groups": len(groups),
        "group_sizes": " ".join(str(len(g)) for g in sorted(groups, key=len, reverse=True)),
    }


FIELDS = ["set", "dataset", "query", "strategy", "event_type", "status",
          "leaves", "internal", "max_depth", "mean_depth", "distinct_answers",
          "shared_internal", "shared_leaves", "r2_internal", "r2_mean_depth",
          "r2_max_depth", "full_internal", "full_leaves", "atoms", "groups", "group_sizes",
          "group_paths", "product_of_groups", "sum_of_groups", "reason"]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--build-dir", default=str(REPO / "build" / "Release-opt"))
    parser.add_argument("--strategies", nargs="+",
                        default=["minterm_tree", "minterm_tree_interned_merge_skip_obdd"])
    parser.add_argument("--out", default=str(
        REPO / "tests/benchmark/results/census" / datetime.date.today().strftime("%Y%m%d")))
    args = parser.parse_args()
    build_dir = Path(args.build_dir)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)

    rows = []
    for dataset, query_dir, set_name in QUERY_SETS:
        names = attribute_names(dataset)
        for query_file in sorted((EXPERIMENTS / dataset / query_dir).glob("*.txt")):
            for strategy in args.strategies:
                lines = run_dump(build_dir, dataset, query_dir, query_file.name, strategy)
                if isinstance(lines, str):
                    rows.append({"set": set_name, "dataset": dataset,
                                 "query": query_file.stem, "strategy": strategy,
                                 "status": "skipped", "reason": lines})
                    continue
                summary, predicates, trees = parse_dump(lines)
                # Self-check: the parsed leaves must add up to describe()'s total.
                m = SUMMARY.search(summary)
                parsed = sum(len(list(paths(t.root))) for t in trees if t.root)
                if not m or int(m.group(2)) != parsed:
                    raise SystemExit(f"{dataset}/{query_file.name} {strategy}: parsed "
                                     f"{parsed} leaves, describe() says {summary!r}")
                for t in trees:
                    base = {"set": set_name, "dataset": dataset,
                            "query": query_file.stem, "strategy": strategy,
                            "event_type": t.event_type}
                    if t.root is None:
                        rows.append({**base, "status": "direct", "reason": t.direct_reason,
                                     **direct_row(predicates, names)})
                    else:
                        row = census_row(t, names)
                        if row["leaves"] != t.leaves_printed:
                            raise SystemExit(f"{dataset}/{query_file.name}: leaf count mismatch")
                        rows.append({**base, "status": "tree", **row})
            print(f"{dataset}/{query_dir}/{query_file.name}", file=sys.stderr)

    with open(out / "census.csv", "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=FIELDS)
        writer.writeheader()
        writer.writerows(rows)
    (out / "CENSUS.md").write_text(report(rows, args.strategies))
    print(f"wrote {out / 'census.csv'} and {out / 'CENSUS.md'} ({len(rows)} rows)")
    return 0


def report(rows: list[dict], strategies: list[str]) -> str:
    """CENSUS.md: per strategy and query set, what R1 sharing and a
    per-group decomposition would change, plus every fallback."""
    md = ["# Minterm tree structure census (backlog items 51 and 68)", "",
          "Per event type's tree. `R1` = internal nodes after sharing identical "
          "subtrees (a DAG / MTBDD with the same order), as a share of the tree's. "
          "`groups` = independent atom groups (no shared attribute). "
          "`product` = product of the groups' path counts (= leaves when the tree "
          "is a product of the groups); `sum` = leaves of one tree per group.", ""]
    for strategy in strategies:
        md += [f"## `{strategy}`", ""]
        md += ["| set | trees | fallbacks | leaves median / max | internal nodes, all trees | after R1 | distinct answers / leaves | trees with >1 group | leaves of those -> one tree per group |",
               "|---|---|---|---|---|---|---|---|---|"]
        for set_name in ("real", "syn"):
            sel = [r for r in rows if r["strategy"] == strategy and r["set"] == set_name]
            trees = [r for r in sel if r["status"] == "tree"]
            direct = [r for r in sel if r["status"] == "direct"]
            if not trees:
                continue
            leaves = sorted(r["leaves"] for r in trees)
            internal = sum(r["internal"] for r in trees)
            shared = sum(r["shared_internal"] for r in trees)
            answers = sum(r["distinct_answers"] for r in trees)
            multi = [r for r in trees if r["groups"] > 1]
            md.append(
                f"| {set_name} | {len(trees)} | {len(direct)} | "
                f"{leaves[len(leaves) // 2]} / {leaves[-1]} | {internal} | "
                f"{shared} ({shared / max(internal, 1):.0%}) | "
                f"{answers} / {sum(leaves)} | {len(multi)} | "
                f"{sum(r['leaves'] for r in multi)} -> {sum(r['sum_of_groups'] for r in multi)} |")
        md.append("")
        # Item 68: R2 at every level, and R1 + R2 (the reduced OBDD).
        md += ["Full reduction (item 68): internal nodes after R2 at every level "
               "(still a tree) and after R1 + R2 (the DAG); mean depth is over the "
               "tree's paths, unweighted (no events).", "",
               "| set | trees | internal | after R1 | after R2 | after R1 + R2 | "
               "trees where R2 fires | tree nodes removed by R2 | mean depth -> after R2 |",
               "|---|---|---|---|---|---|---|---|---|"]
        for set_name in ("real", "syn"):
            trees = [r for r in rows if r["strategy"] == strategy and r["set"] == set_name
                     and r["status"] == "tree"]
            if not trees:
                continue
            internal = sum(r["internal"] for r in trees)
            r1 = sum(r["shared_internal"] for r in trees)
            r2 = sum(r["r2_internal"] for r in trees)
            full = sum(r["full_internal"] for r in trees)
            fired = [r for r in trees if r["r2_internal"] < r["internal"]]
            depth = sum(r["mean_depth"] for r in trees) / len(trees)
            r2_depth = sum(r["r2_mean_depth"] for r in trees) / len(trees)
            pct = lambda n: f"{n} ({n / max(internal, 1):.0%})"  # noqa: E731
            md.append(f"| {set_name} | {len(trees)} | {internal} | {pct(r1)} | {pct(r2)} | "
                      f"{pct(full)} | {len(fired)} | {internal - r2} | "
                      f"{depth:.2f} -> {r2_depth:.2f} |")
        md.append("")
        fired = sorted((r for r in rows if r["strategy"] == strategy and r["status"] == "tree"
                        and r["r2_internal"] < r["internal"]),
                       key=lambda r: r["internal"] - r["r2_internal"], reverse=True)[:15]
        if fired:
            md += ["Trees where R2 removes most tests:", "",
                   "| query | type | internal | after R2 | after R1 + R2 | mean / max depth | "
                   "after R2 |", "|---|---|---|---|---|---|---|"]
            for r in fired:
                md.append(f"| {r['dataset']}/{r['query']} | {r['event_type']} | {r['internal']} | "
                          f"{r['r2_internal']} | {r['full_internal']} | "
                          f"{r['mean_depth']} / {r['max_depth']} | "
                          f"{r['r2_mean_depth']} / {r['r2_max_depth']} |")
            md.append("")
        big = sorted((r for r in rows if r["strategy"] == strategy and r["status"] == "tree"),
                     key=lambda r: r["leaves"], reverse=True)[:15]
        md += ["Largest trees:", "",
               "| query | type | leaves | internal | after R1 | distinct answers | mean / max depth | groups (atoms) | group paths | product | sum |",
               "|---|---|---|---|---|---|---|---|---|---|---|"]
        for r in big:
            md.append(f"| {r['dataset']}/{r['query']} | {r['event_type']} | {r['leaves']} | "
                      f"{r['internal']} | {r['shared_internal']} | {r['distinct_answers']} | "
                      f"{r['mean_depth']} / {r['max_depth']} | {r['groups']} ({r['group_sizes']}) | "
                      f"{r['group_paths']} | {r['product_of_groups']} | {r['sum_of_groups']} |")
        md.append("")
        direct = [r for r in rows if r["strategy"] == strategy and r["status"] == "direct"]
        if direct:
            md += ["Event types evaluated directly (fallback):", "",
                   "| query | type | reason | predicate groups (sizes) |", "|---|---|---|---|"]
            for r in direct:
                md.append(f"| {r['dataset']}/{r['query']} | {r['event_type']} | {r['reason']} | "
                          f"{r['groups']} ({r['group_sizes']}) |")
            md.append("")
    skipped = sorted({f"{r['dataset']}/{r['query']}: {r['reason']}"
                      for r in rows if r["status"] == "skipped"})
    if skipped:
        md += ["## Queries core_bench cannot build", ""] + [f"* {s}" for s in skipped] + [""]
    return "\n".join(md) + "\n"


if __name__ == "__main__":
    sys.exit(main())
