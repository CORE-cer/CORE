"""Synthetic AND/OR query families for backlog item 39 (complex predicates).

The real queries have at most a two-atom AND per predicate, and the earlier
synthetic families (`and_{rare,common}_*`, item 36) only plain AND chains. This
script writes families with ORs, ORs of ANDs, ANDs of ORs, nesting, and atoms
shared across predicates, on the taxis and smart_homes data, so that the
minterm tree and its short-circuit variants (items 36/38) can be compared with
the baseline's own short-circuit (And stops at the first false child, Or at
the first true one).

The constants come from the data: each atom's probability of being true
(P) is measured on the whole CSV, and atoms are picked by target P:
  * a "rare" atom is a zone (taxis) or household (smart_homes) equality,
    P about 0.005-0.04, or a threshold with P about 0.05;
  * a "common" atom is a threshold with P about 0.90-0.97.
"rare" families put rare atoms first (the baseline stops an AND early, or
walks a whole OR); "common" ones put common atoms first (the opposite).

Deterministic (fixed seed). Writes the queries into
src/targets/experiments/<dataset>/queries_optimization/ and FAMILIES.md (each
query's atoms with their measured P) into --report-dir.

Usage:
    .venv/bin/python tests/benchmark/gen_bool_families.py \
        [--report-dir tests/benchmark/results/bool_families]
"""

import argparse
import bisect
import csv
import random
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EXPERIMENTS = ROOT / "src/targets/experiments"
SEED = 39

# CSV column -> attribute name in the stream declaration (taxis' CSV calls
# long_time_in_secs trip_time_in_secs; the declaration reads by position).
TAXI_NUMERIC = {
    "fare_amount": ("fare_amount", float),
    "total_amount": ("total_amount", float),
    "trip_distance": ("trip_distance", float),
    "tip_amount": ("tip_amount", float),
    "tolls_amount": ("tolls_amount", float),
    "surcharge": ("surcharge", float),
    "long_time_in_secs": ("trip_time_in_secs", int),
}


class Data:
    """Column values of one dataset, for measuring atoms' P(true)."""

    def __init__(self, csv_path, numeric, strings):
        self.n = 0
        self.numeric = {name: [] for name in numeric}
        self.kinds = {name: kind for name, (_, kind) in numeric.items()}
        self.strings = {name: Counter() for name in strings}
        with open(csv_path, newline="") as f:
            for row in csv.DictReader(f):
                self.n += 1
                for name, (column, kind) in numeric.items():
                    self.numeric[name].append(kind(row[column]))
                for name in strings:
                    self.strings[name][row[name]] += 1
        self.sorted = {name: sorted(values) for name, values in self.numeric.items()}

    def p_greater(self, attribute, constant):
        values = self.sorted[attribute]
        return (len(values) - bisect.bisect_right(values, constant)) / self.n

    def p_less(self, attribute, constant):
        return bisect.bisect_left(self.sorted[attribute], constant) / self.n

    def p_equal(self, attribute, value):
        if attribute in self.strings:
            return self.strings[attribute][value] / self.n
        values = self.sorted[attribute]
        return (bisect.bisect_right(values, value) - bisect.bisect_left(values, value)) / self.n

    def threshold(self, attribute, p_target):
        """A constant c with P(attribute > c) close to p_target, rounded."""
        values = self.sorted[attribute]
        index = min(len(values) - 1, max(0, int(round((1 - p_target) * len(values)))))
        c = values[index]
        return round(c, 2) if self.kinds[attribute] is float else int(c)


class Atom:
    def __init__(self, text, p):
        self.text = text
        self.p = p


def literal(value, kind):
    return f"{value:.2f}" if kind is float else str(int(value))


def greater(data, attribute, p_target):
    c = data.threshold(attribute, p_target)
    return Atom(f"{attribute} > {literal(c, data.kinds[attribute])}", data.p_greater(attribute, c))


def equal(data, attribute, value):
    shown = f"'{value}'" if attribute in data.strings else str(value)
    return Atom(f"{attribute} = {shown}", data.p_equal(attribute, value))


class Pool:
    """Hands out distinct values of one attribute with P in [lo, hi]."""

    def __init__(self, data, attribute, lo, hi, rng, values=None, refill=False):
        if values is None:
            counts = data.strings[attribute].items()
        else:
            counts = ((v, data.p_equal(attribute, v) * data.n) for v in values)
        # A quote would end the CEQL string literal ("Prince's Bay"): skipped.
        self.all = sorted(v for v, c in counts
                          if lo <= c / data.n <= hi and "'" not in str(v))
        self.values = []
        self.data, self.attribute, self.rng, self.refill = data, attribute, rng, refill
        self._fill()

    def _fill(self):
        self.values = list(self.all)
        self.rng.shuffle(self.values)

    def take(self):
        """The next value. With `refill` (smart_homes: only 17 households and
        14 plugs), an exhausted pool starts over, so values repeat across
        predicates; callers draw one predicate's values from one pass."""
        if not self.values:
            if not self.refill:
                raise RuntimeError(f"no values of {self.attribute} left in the P band")
            self._fill()
        return equal(self.data, self.attribute, self.values.pop())


# ---- query text -------------------------------------------------------------


def taxis_query(predicates):
    """One pattern variable per predicate, as and_rare_04x2.txt, plus a guard
    that is never true so the output stays empty."""
    names = [f"A{i + 1}" for i in range(len(predicates))]
    where = "; ".join(f"TRIP as {n}" for n in names + ["G1"])
    lines = [f"    {n}[{p}] AND" for n, p in zip(names, predicates)]
    lines.append("    G1[total_amount < 0]")
    return ("SELECT * FROM S\n"
            f"WHERE ({where})\n"
            "FILTER\n" + "\n".join(lines) + "\n"
            "WITHIN 1000 EVENTS\nCONSUME BY ANY\nLIMIT 1000\n")


def smart_homes_query(predicates):
    names = [f"A{i + 1}" for i in range(len(predicates))]
    where = "; ".join(f"LOAD as {n}" for n in names + ["G1"])
    lines = [f"    {n}[{p}] AND" for n, p in zip(names, predicates)]
    lines.append("    G1[value < 0]")
    return ("SELECT * FROM S\n"
            f"WHERE ({where})\n"
            "FILTER\n" + "\n".join(lines) + "\n"
            "WITHIN 2 [plug_timestamp]\nCONSUME BY ANY\nLIMIT 1000\n")


def join(op, parts):
    return f" {op} ".join(parts)


def group(op, parts):
    return "(" + join(op, parts) + ")"


def distinct(pool, n):
    """n different values from a refilling pool, for one predicate."""
    out = []
    while len(out) < n:
        atom = pool.take()
        if all(atom.text != a.text for a in out):
            out.append(atom)
    return out


def share_family(pool, rng, make_query):
    """8 predicates, each an AND of 3 atoms of `pool`: the least used atoms
    first (ties broken at random), so every atom ends up in 24/len(pool)
    predicates and no two predicates are the same set. Each predicate lists its
    atoms most likely first, so the baseline evaluates several of them."""
    uses, chosen, preds, atoms = Counter(), set(), [], []
    while len(preds) < 8:
        order = sorted(range(len(pool)), key=lambda i: (uses[i], rng.random()))
        subset = tuple(sorted(order[:3]))
        if subset in chosen:
            subset = tuple(sorted(rng.sample(range(len(pool)), 3)))
            if subset in chosen:
                continue
        chosen.add(subset)
        for i in subset:
            uses[i] += 1
        parts = sorted((pool[i] for i in subset), key=lambda a: -a.p)
        atoms += parts
        preds.append(join("AND", [a.text for a in parts]))
    return make_query(preds), atoms


# ---- taxis families -----------------------------------------------------------

COMMON_ATTRS = ["fare_amount", "long_time_in_secs", "trip_distance", "total_amount"]


def common_atom(data, i):
    """The i-th common atom: attributes rotate, P steps through 0.90-0.97, so
    no two atoms of a query are identical (sharing is its own family)."""
    attribute = COMMON_ATTRS[i % len(COMMON_ATTRS)]
    return greater(data, attribute, 0.90 + 0.01 * ((i // len(COMMON_ATTRS)) % 8))


def taxis_families(data, rng):
    zones = lambda: (Pool(data, "pickup_zone", 0.005, 0.04, rng),  # noqa: E731
                     Pool(data, "dropoff_zone", 0.005, 0.04, rng))
    out = {}

    # or_{rare,common}_{m}x{k}: an OR of k atoms per predicate. rare: all
    # zones (the baseline evaluates all k); common: a common threshold first
    # (the baseline stops after 1).
    for variant in ("rare", "common"):
        for m in (4, 8):
            for k in (2, 4):
                pick, drop = zones()
                preds, atoms, c = [], [], 0
                for _ in range(m):
                    parts = []
                    if variant == "common":
                        parts.append(common_atom(data, c))
                        c += 1
                    while len(parts) < k:
                        parts.append((pick if len(parts) % 2 == 0 else drop).take())
                    atoms += parts
                    preds.append(join("OR", [a.text for a in parts]))
                out[f"taxis/or_{variant}_{m:02d}x{k}"] = (taxis_query(preds), atoms)

    # dnf_{rare,common}_{m}x2x{k}: (t1) OR (t2), each term an AND of k atoms:
    # a pickup and a dropoff zone, plus k-2 common thresholds; rare puts the
    # zones first, common the thresholds.
    for variant in ("rare", "common"):
        for m in (4, 8):
            for k in (2, 4):
                pick, drop = zones()
                preds, atoms, c = [], [], 0
                for _ in range(m):
                    terms = []
                    for _ in range(2):
                        rare = [pick.take(), drop.take()]
                        common = [common_atom(data, c + j) for j in range(k - 2)]
                        c += k - 2
                        term = rare + common if variant == "rare" else common + rare
                        atoms += term
                        terms.append(group("AND", [a.text for a in term]))
                    preds.append(join("OR", terms))
                out[f"taxis/dnf_{variant}_{m:02d}x2x{k}"] = (taxis_query(preds), atoms)

    # cnf_{rare,common}_{m}x2x{k}: (pickup in k zones) AND (dropoff in k
    # zones), IN-list style; common starts each clause with a common threshold.
    for variant in ("rare", "common"):
        for m in (4, 8):
            for k in (2, 4):
                pick, drop = zones()
                preds, atoms, c = [], [], 0
                for _ in range(m):
                    clauses = []
                    for pool in (pick, drop):
                        clause = []
                        if variant == "common":
                            clause.append(common_atom(data, c))
                            c += 1
                        while len(clause) < k:
                            clause.append(pool.take())
                        atoms += clause
                        clauses.append(group("OR", [a.text for a in clause]))
                    preds.append(join("AND", clauses))
                out[f"taxis/cnf_{variant}_{m:02d}x2x{k}"] = (taxis_query(preds), atoms)

    # nest_{m}_d{d}: left-deep alternation ((((a AND b) OR c) AND d) OR e):
    # a, b zones, c a rare threshold, d a common one, e a zone. With a false
    # the baseline skips b but still evaluates c: the case where a skip that
    # waits for the whole predicate to be decided could test more.
    for m in (4, 8):
        for d in (3, 5):
            pick, drop = zones()
            preds, atoms = [], []
            rare_attrs = ["fare_amount", "tip_amount", "trip_distance", "tolls_amount"]
            for i in range(m):
                level = [pick.take(), drop.take(),
                         greater(data, rare_attrs[i % 4], 0.05 - 0.004 * (i // 4)),
                         common_atom(data, i), pick.take()][:d]
                atoms += level
                expr = level[0].text
                for j, atom in enumerate(level[1:], start=1):
                    op = "AND" if j % 2 == 1 else "OR"
                    expr = f"({expr} {op} {atom.text})"
                preds.append(expr[1:-1] if expr.startswith("(") else expr)
            out[f"taxis/nest_{m:02d}_d{d}"] = (taxis_query(preds), atoms)

    # share_08x3_p{p}: 8 predicates, each an AND of 3 atoms drawn from a pool
    # of p, so each atom sits in 24/p predicates (p = 24: none shared). The
    # pool's atoms are thresholds with P 0.5-0.95 (the baseline evaluates
    # several per predicate), written most likely first.
    attrs = ["fare_amount", "trip_distance", "long_time_in_secs", "total_amount", "tip_amount"]
    for p in (24, 12, 6):
        pool = [greater(data, attrs[i % len(attrs)], 0.95 - 0.45 * i / (p - 1)) for i in range(p)]
        out[f"taxis/share_08x3_p{p:02d}"] = share_family(pool, rng, taxis_query)

    # indep_dnf_{m}x2x2: (fare > a AND tip > b) OR (distance > c AND tolls > d)
    # with P 0.3-0.6 per atom and constants varying per predicate: numeric
    # thresholds Z3 cannot rule out against each other across attributes, so
    # the tree is close to a product of the predicates (leaf cap, compile time).
    for m in (4, 8):
        preds, atoms = [], []
        for i in range(m):
            q = 0.3 + 0.3 * i / max(1, m - 1)
            term1 = [greater(data, "fare_amount", q), greater(data, "tip_amount", min(q, 0.45))]
            term2 = [greater(data, "trip_distance", q), greater(data, "long_time_in_secs", q)]
            atoms += term1 + term2
            preds.append(join("OR", [group("AND", [a.text for a in t]) for t in (term1, term2)]))
        out[f"taxis/indep_dnf_{m:02d}x2x2"] = (taxis_query(preds), atoms)
    return out


# ---- smart_homes families -------------------------------------------------------


def smart_homes_families(data, rng):
    households = sorted(set(data.numeric["household_id"]))
    plugs = sorted(set(data.numeric["plug_id"]))
    out = {}

    def pools():
        return (Pool(data, "household_id", 0.005, 0.2, rng, households, refill=True),
                Pool(data, "plug_id", 0.005, 0.5, rng, plugs, refill=True))

    def value_atom(i, p_target):
        return greater(data, "value", p_target - 0.01 * i)

    # dnf: (household = h1 AND plug = p1) OR (household = h2 AND value > v).
    for m in (4, 8):
        house, plug = pools()
        preds, atoms = [], []
        for i in range(m):
            h1, h2 = distinct(house, 2)
            t1 = [h1, plug.take()]
            t2 = [h2, value_atom(i, 0.3)]
            atoms += t1 + t2
            preds.append(join("OR", [group("AND", [a.text for a in t]) for t in (t1, t2)]))
        out[f"smart_homes/dnf_rare_{m:02d}x2x2"] = (smart_homes_query(preds), atoms)

    # cnf: (household = h1 OR household = h2) AND (plug = p1 OR value > v).
    for m in (4, 8):
        house, plug = pools()
        preds, atoms = [], []
        for i in range(m):
            c1 = distinct(house, 2)
            c2 = [plug.take(), value_atom(i, 0.3)]
            atoms += c1 + c2
            preds.append(join("AND", [group("OR", [a.text for a in c]) for c in (c1, c2)]))
        out[f"smart_homes/cnf_rare_{m:02d}x2x2"] = (smart_homes_query(preds), atoms)

    # share: as taxis' share family, with a pool alternating thresholds on
    # value (P 0.95 down to 0.5) and on household_id (`household_id < h`, P
    # about the same), most likely first.
    for p in (24, 12, 6):
        pool = []
        for i in range(p):
            target = 0.95 - 0.45 * i / (p - 1)
            if i % 2 == 0:
                pool.append(greater(data, "value", target))
            else:
                values = data.sorted["household_id"]
                h = values[min(len(values) - 1, int(target * len(values)))] + 1
                pool.append(Atom(f"household_id < {h}", data.p_less("household_id", h)))
        out[f"smart_homes/share_08x3_p{p:02d}"] = share_family(pool, rng, smart_homes_query)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--report-dir", type=Path,
                        default=ROOT / "tests/benchmark/results/bool_families")
    args = parser.parse_args()
    rng = random.Random(SEED)

    taxis = Data(EXPERIMENTS / "taxis/taxi_data.csv", TAXI_NUMERIC,
                 ["pickup_zone", "dropoff_zone", "payment_type"])
    assert taxis.p_less("total_amount", 0) == 0, "the taxis guard would hold"
    homes = Data(EXPERIMENTS / "smart_homes/smart_homes_data.csv",
                 {"value": ("value", float), "household_id": ("household_id", int),
                  "plug_id": ("plug_id", int)}, [])
    assert homes.p_less("value", 0) == 0, "the smart_homes guard would hold"

    families = {**taxis_families(taxis, rng), **smart_homes_families(homes, rng)}
    report = ["# Item 39 query families", "",
              f"Generated by `tests/benchmark/gen_bool_families.py` (seed {SEED}). "
              "P = measured probability that the atom is true, over the whole CSV.", ""]
    for name, (text, atoms) in families.items():
        dataset, stem = name.split("/")
        path = EXPERIMENTS / dataset / "queries_optimization" / f"{stem}.txt"
        path.write_text(text)
        report += [f"## {name}", "", "```", text.rstrip(), "```", "",
                   "| atom | P |", "|---|---|"]
        report += [f"| `{a.text}` | {a.p:.3f} |" for a in atoms] + [""]
    args.report_dir.mkdir(parents=True, exist_ok=True)
    (args.report_dir / "FAMILIES.md").write_text("\n".join(report))
    print(f"wrote {len(families)} queries; report in {args.report_dir / 'FAMILIES.md'}")


if __name__ == "__main__":
    main()
