# Plan: NEXT and LAST find the first and the last event an atomic formula captures

**Spec**: [spec.md](spec.md) | **Tasks**: [tasks.md](tasks.md) | **Written**: 2026-12-19

## Approach

The work lands in the Query language and in the step that turns a formula into its automaton; evaluation changes in
one place, the building of an automaton that captures nothing (D5, P7). Each operator is a grammar alternative, a formula class and one method in each formula visitor:

- **The grammar** (`CEQLQueryParser.g4`) gains `K_NEXT ( atomic_cel_formula )` and `K_LAST ( atomic_cel_formula )` as
  alternatives of `cel_formula`, beside `not_cel_formula` (D2, D6). `atomic_cel_formula` already holds what goes inside
  `NOT`, so everything US3 rejects is rejected with no further rule: it has no `;`, `:`, `+`, `:+`, `NOT`, `NEXT` or
  `LAST`. The selection strategy stays `K_SELECT selection_strategy?` and is never reached from `WHERE` (D3).
- **The formula** keeps α as written: `NextFormula` and `LastFormula` hold α, so the query's text, which the catalog
  lists (`quarantiner.hpp:60-66` stores `parsed_query.to_string()`), shows `NEXT(α)` (D4).
- **The automaton** is the expansion's, built in `FormulaToLogicalCEA` from the constructions the hand-written
  expansion uses: `NotAtomic`, `ContiguousIteration`, `ContiguousSequencing`, `Union` (D1, D5).
- **The other visitors** (`GetAllASVariablesVisitor`, `GetAllAtomicFilters`) visit α. Without it a variable inside
  `NEXT` gets no marking (`query_catalog.cpp:481-486`, US1.5) and a filter inside gets no physical predicate
  (`annotate_predicates_with_new_physical_predicates.hpp:45`, US1.2). `FormulaVisitor`'s defaults throw, so a visitor
  that misses one fails loudly.

The stories keep the spec's order: US1 builds `NEXT` and the test runner the others use; US2 mirrors it for `LAST`;
US3 adds only tests, and needs both operators (US3.5 uses `NEXT`, US3.6 `LAST`).

### Technical choices

- **P1. One formula class per operator, `NextFormula` (`formula/next_formula.hpp`) and `LastFormula`
  (`formula/last_formula.hpp`), each owning α as `formula`, as `NotFormula` does.** One class with a direction would
  save a file but make every visitor branch on it; the formula classes are one per operator everywhere else.
- **P2. `FormulaToLogicalCEA` visits α once and copies its automaton**: `NEXT` is
  `Union(ContiguousSequencing(ContiguousIteration(NotAtomic(α)), α), α)`, `LAST` is
  `Union(ContiguousSequencing(α, ContiguousIteration(NotAtomic(α))), α)`. `LogicalCEA` has a copy constructor
  (`logical_cea.hpp:51`); each of α's three uses gets its own copy, since the constructions move from their arguments
  (`logical_cea_transformer.hpp:14-16`) and `ContiguousIteration` changes its own in place. Weighed: rewriting the formula into its expansion
  before compiling, which clones α three times and with it α's atomic filters, each then given a physical predicate
  of its own. Cost if wrong: small, the evaluation tests compare with the spec's checks, which were verified against
  the hand-written expansion, except those with `AND` inside the operator (US1.12, US1.13, US2.8, US2.9, US3.6),
  which can't be written by hand outside `NOT` and follow from the paper and decision 0001.
- **P3. The grammar labels are `next_cel_formula` and `last_cel_formula`**, after `not_cel_formula`. Their parentheses
  delimit them, so where they sit among `cel_formula`'s alternatives doesn't change how anything binds (D6).
- **P4. The text is `NEXT(` α `)` and `LAST(` α `)`**, α's own text inside, with no parentheses added around the
  operator: its own delimit it (D4, the Query language rule on a formula's text).
- **P5. The evaluation tests go in a new `evaluation/evaluation_algorithm/next-last-eval.cpp`, through
  `not-eval.cpp`'s `NotQueryRunner` moved to `common.hpp`/`common.cpp` as `QueryRunner`**, with `SELL`, `BUY` and
  `POST`. Its `last_output_is` checks a single complex event; the spec's checks have up to two at one event, so
  the runner gains a check of the last output's complex events as a set of intervals with their bound events, in any
  order. Copying the runner was weighed and dropped: two copies of the same stream setup drift.
- **P6. The benchmark runs against `main`.** Constitution II asks for one when `src/core_server/internal/evaluation/`
  changes, and P7 changes it. The pull request's benchmark job (`.github/workflows/benchmark.yaml`) times only the
  branch, so the comparison is T025's: `make pycer BUILD_TYPE=Release`, then `.venv/bin/python
  tests/benchmark/benchmark_queries.py --dataset stocks`, on `main` and on the branch, each in its own checkout; the
  two commits and their times go in `reviews.md` and in the merge request. The automaton of `NEXT(α)`
  holds α's three times and is built once per query. `AND` inside `NEXT`
  and `LAST` (D2) is outside `NOT`, which the Evaluation rules say is benchmarked when its construction runs per event;
  here it doesn't: α is atomic, so its `Intersection` product runs once, when the query is compiled, as under `NOT`
  (Evaluation, Constructions that grow with the query, first bullet). Close updates that rule's "outside `NOT`" to
  "outside an atomic formula", beside the Query language rule D2 names.
- **P7. `CEA`'s constructor (`evaluation/cea/cea.hpp:36-46`) accepts a logical automaton that removing useless states
  leaves with no initial state**: it gets one non-final initial state with no transitions, instead of the assert at
  `cea.hpp:45` and the read of an empty list at `cea.hpp:46`. An α that captures nothing (D5; `NOT`'s own guard is
  `not_atomic.hpp:61`) makes all of `NEXT(α)`'s automaton useless, and in `NEXT(α) OR BUY` only the `BUY` side
  survives, which needs nothing new. Weighed: a guard in `FormulaToLogicalCEA` for `NEXT` and `LAST` only, which
  leaves the constructor's assert for the next construction that can be empty. Cost if wrong: the evaluator may
  expect a transition from the initial state; US1's checkpoint confirms the empty query runs over events
  (US1.12).

## Principles

- **I. Exact, reproducible output.** No e2e query writes `NEXT(` or `LAST(` in `WHERE`, which is a syntax error today;
  `stocks` `q12_*` and others use `SELECT LAST`, which the grammar change must keep parsing. The e2e check runs in
  full after each grammar change (US1.11).
- **II. Per-event cost stays bounded.** The new automata are built from existing constructions at compile time, and
  the one change under `evaluation/` (P7) runs when a query is compiled, never per event; benchmarked against `main`
  all the same (P6).
- **III. Memory and thread safe.** The new formulas own α through `unique_ptr`, as `NotFormula` does; the automaton is
  copied by value. The sanitizers run in full on each story that adds one (Extra checks); valgrind runs on the unit
  tests in CI (`.github/workflows/valgrind-checks.yaml`), and at `/5-converge` with `make valgrind`. Nothing touches
  threads.
- **IV. Semantics follow the papers.** The operators are the expansions of `docs/papers/Operators_report.pdf`,
  Section 3 (D1). Nothing deviates.

## What changes

**Interfaces others depend on**: CEQL, for query authors: `NEXT(α)` and `LAST(α)` in `WHERE`, and their text in the
listed queries. No C++ or Python interface changes.

**Files**:

- Evaluation: `src/core_server/internal/evaluation/cea/cea.hpp` (P7).
- Query language: `src/core_server/internal/parsing/ceql_query/CEQLQueryParser.g4`, its regenerated
  `autogenerated/` files, `visitors/where_visitor.hpp`.
- Formulas: `src/core_server/internal/ceql/cel_formula/formula/` gains `next_formula.hpp` and `last_formula.hpp`;
  `visitors/formula_visitor.hpp`, `formula_to_logical_cea.hpp`, `get_all_as_variables_visitor.hpp` and
  `get_all_atomic_filters.hpp` learn both.
- Tests: `src/tests/unit_tests/core_server/internal/` `parsing/where.cpp`; `evaluation/evaluation_algorithm/`
  `common.hpp`, `common.cpp`, `not-eval.cpp` (the runner moves out) and the new `next-last-eval.cpp`.

## What is tested where

- The parsed formula's shape, and that the text parses back to an equal formula whose text is the same, since two
  `AS` formulas compare equal whatever their variable (`as_formula.hpp:24-26`): unit, `parsing/where.cpp`.
- `NEXT` and `LAST` beside the selection strategies (US1.6, US2.5): unit, `next-last-eval.cpp`, since
  `where.cpp`'s `create_where_query` fixes `SELECT ALL *`.
- The complex events of each check of US1, US2 and US3.5–3.6, the empty α of US1.12–1.13 and US2.8–2.9 included:
  unit, `evaluation/evaluation_algorithm/next-last-eval.cpp`,
  through `QueryRunner`, one test case per check.
- The listed formula (US1.7, US2.6) and the query rewritten from it (US1.8, US2.7): unit, `next-last-eval.cpp`, through
  the backend's catalog (`get_all_query_infos`), the same text the online server's client lists.
- The syntax errors of US3.1–3.4: unit, `next-last-eval.cpp`, asserting `ParsingSyntaxException`, as `NOT`'s are.
- That no other query changes (US1.11): e2e, `make e2e`.

## How each story is tried

The script is a few lines of Python in the scratchpad, run with `.venv/bin/python` after `make pycer`: a
`PyOfflineServer` declares `CREATE STREAM Stock { EVENT SELL { name:string, price:int }, EVENT BUY { name:string,
price:int } }`, adds the query, sends the check's events and prints each complex event's start, end and events.

- US1: `BUY : NEXT(SELL)` over US1.1's events prints two complex events, 0–2 and 1–2, each with its BUY and the SELL
  at 2; `BUY : NEXT(SELL) FILTER SELL[price > 65]` over US1.10's prints none.
- US2: `LAST(SELL) : BUY` over US2.1's events prints one complex event, 1–2, with the SELL at 1 and the BUY.
- US3: `NEXT(SELL ; BUY)` prints the parser's syntax error; the rest is covered by tests.

## Extra checks

Both checks are commands with no source to read.

- e2e, US1 and US2: every query of every dataset returns its expected results unchanged (US1.11). Both stories change
  the grammar, so the suite runs in full; `stocks` `q12_*` (`SELECT LAST`) is the one most at risk. US3 changes only
  tests.
- sanitizers, US1 and US2: the new formula's ownership of α, the copied automata and P7's state, with the rule's four
  commands (`make test SANITIZER=address`, `make test SANITIZER=thread`, `make e2e-asan`, `make e2e-tsan`) on each
  story; again at `/5-converge`.

## Risks and things to confirm at checkpoints

- That the grammar change leaves `SELECT NEXT *` and `SELECT LAST *` parsing as selection strategies, with no ANTLR
  ambiguity warning from `make grammar` (US1.6, US2.5): US1's and US2's checkpoints.
- That copying α's automaton, rather than visiting α three times as the hand-written expansion does, gives the same
  complex events with a filter inside (US1.2, US3.5, US3.6): US1's and US3's checkpoints.
- α's text reads back wrong in ways that predate this work and stay CORE-233's (D4): strings lose their quotes
  (`value_visitor.hpp:100-105`, `string_literal.hpp:18`), `(H OR T) AS x` prints as `H OR T AS x`
  (`as_formula.hpp:36`), filters joined by `OR` and `AND` lose their parentheses, a `FILTER` on the right of `OR`
  reads back over both sides (`(SELL FILTER SELL[a]) OR (SELL FILTER SELL[b])`, to confirm with a parse at US1's
  checkpoint), and a stream-qualified filter prints `Stock->SELL` (`atomic_filter.hpp:53`). T007 and T017 round-trip
  only α that avoid them: an event, `AS` over an event, a numeric `FILTER` on the whole α, and `OR` and `AND` of
  events or `AS`, never with a `FILTER` on the right of `OR`.
