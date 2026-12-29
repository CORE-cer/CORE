# Plan: NOT captures exactly the events its atomic formula doesn't

**Spec**: [spec.md](spec.md) | **Tasks**: [tasks.md](tasks.md) | **Written**: 2026-12-06

## Approach

The work lands in two places: the automaton `NOT(α)` compiles to, and the grammar that says what α may be. PR #180's
branch (`origin/fix/not-atomic-semantics`) already has both (D8). Its `src/` diff applies cleanly to this branch: since
it branched, `main` changed nothing under `src/` but an empty `.keep`. The rest of that branch (OpenSpec, `package.json`,
`pnpm-lock.yaml`, its `AGENTS.md` and `.gitignore` lines, `.claude/skills/openspec-*`) is left out.

The stories keep the spec's order, and each takes the part of PR #180 it needs:

- **US1** replaces the construction. Today `NegateExpected` (`src/core_server/internal/evaluation/logical_cea/
  transformations/constructions/negate_expected.hpp`) negates each transition of α on its own and sets every expected
  bit to 0. PR #180's version first normalizes α (unique initial state, no epsilon transitions, no useless or
  unreachable states), so it can collect the predicates of all single-event transitions, `P1 ∨ … ∨ Pn`. It then
  builds a two-state automaton whose transitions are the disjunctive normal form of `¬P1 ∧ … ∧ ¬Pn`, each literal
  taking the value its bit must have, and marking no variable (D1, D2). US1 needs no grammar change: its `OR` is the
  filter's `OR`, which `NOT` already parses, and its compilation through `Union` leaves the epsilon transitions the
  normalization removes.
- **US2** widens the grammar of `atomic_cel_formula` with parentheses, `AS`, `AND` and `OR`, in the order of D3. It
  adds `AndFormula` and the `CEA::Intersection` product construction for `AND` (D4), and the visitors that walk an
  `OrFormula` learn `AndFormula`. D6 needs no code: `ApplyAtomicFilter` puts a filter's predicate on the transitions
  that mark its variable, and the automaton of `NOT` marks none.
- **US3** adds no code. The grammar already rejects `;`, `:`, `+`, `:+` and `NOT` inside `NOT` on `main`, and still does
  after US2. US3's tests pin that down once US2 has widened the grammar, which is when it could break.

Closing PR #180 and deleting its branch (D8) belong to this spec's pull request, not to build. Once `/5-converge` (or
`/6-code-review`, when converge didn't push) has opened it, that step runs `gh pr close 180 --comment "Superseded by
#<this pull request>"`. Once it merges, the person who merged it runs `git push origin --delete fix/not-atomic-semantics`,
since no step runs after a merge. `/7-close` checks that #180 is closed.

The renames and the cleanup of D9 go with the story that touches each file: the construction and the old tests'
comments in US1, the formula class and the grammar label in US2, which regenerates the parser anyway.

### Technical choices

- **P1. PR #180's code is brought in by applying its `src/` diff story by story, never by merging or cherry-picking
  its commits.** Its commits carry the OpenSpec setup (D8), and its first one mixes the construction, the grammar and
  the tests of all stories. Its generated parser files are not taken: US2 runs `make grammar`, so they match the
  ANTLR version CI checks against. The cost of getting it wrong is small: the diff is read in full by each story's
  executor.
- **P2. The new names: `CEA::NotAtomic` (`constructions/not_atomic.hpp`) for `NegateExpected`; `NotFormula`
  (`formula/not_formula.hpp`, its child named `formula` as in `AsFormula`) for `NotEventTypeFormula`; the grammar
  label `not_cel_formula` for `not_event_type_atomic_cel_formula`** (D9). The constructions are named after what they
  build (`Union`, `Intersection`, `MarkVariable`). `Not` alone was weighed and dropped: it reads like the C++
  alternative token `not`, and `CEQL::Negation` already exists, for values.
- **P3. `NotAtomic` keeps PR #180's check that α captures exactly one event, as a `std::logic_error`, but the user
  sees the parser's error.** The grammar is what rejects non-atomic formulas (D5). The check only guards against a
  later grammar change that lets one through. US3's tests assert `ParsingSyntaxException`, the parser's error type
  (`src/core_server/internal/parsing/error_listener.hpp`), where PR #180's tests only asserted that something is
  thrown.
- **P4. The evaluation tests use PR #180's `NotQueryRunner`, in `not-eval.cpp`, extended to take its `SELECT` list
  (US2.10) and its `FROM` streams, and to declare a second stream `News` with the event type `POST`** (`name`, `price`, `time`, as `Stock`'s). Only
  `NOT`'s tests need `News` (US1.5, US1.6), so the helper stays in that file and not in `common.cpp`.
- **P5. The benchmark that D11 and constitution II ask for compares a Release `pycer` built from `main` with one built
  from this branch, at US2's checkpoint.** `main`'s is built in a checkout of `main` that already has its
  dependencies installed (the main checkout, when it is on an up-to-date, clean `main`): `make pycer` there, then the
  scripts run with that checkout's `.venv/bin/python`; this branch's is `make pycer` in the worktree. Each build runs
  `tests/benchmark/benchmark_queries.py --dataset stocks` (no query of it uses `NOT`, so it shows the rest is
  unchanged), and a script in the scratchpad that times `NOT(SELL FILTER SELL[price > 1] OR … OR SELL[price > k])`
  over the stocks CSV for k = 1, 2 and 4: the filter's `OR` over one event type, which both grammars parse. US2 is when
  both constructions are in. The numbers go in `reviews.md` § build and in the pull request.

## Principles

- **I. Exact, reproducible output.** No e2e query uses `NOT` (checked: no query under `src/targets/experiments/*/
  queries/` has one), so no expected result changes (D1, US1.4).
- **II. Per-event cost stays bounded.** The automaton of `NOT(α)` is built once per query and can grow with α (D11);
  per event, the evaluator still reads one transition of a cached deterministic state, whatever the number of partial
  matches. The change touches `src/core_server/internal/evaluation/`, so it is benchmarked against `main` (P5).
- **III. Memory and thread safe.** `AndFormula` owns its two sides, as `OrFormula` does; `Intersection` indexes its
  product states by `left * |right| + right`. The sanitizers check both (Extra checks). Nothing touches threads.
- **IV. Semantics follow the papers.** `NOT` follows `docs/papers/Operators_report.pdf`, Section 3; `AND` follows its
  Figure 1, through decision 0001. Nothing deviates.

## What changes

**Interfaces others depend on**: CEQL, for query authors: `NOT` accepts the atomic formulas of the paper (US2), and
returns fewer complex events over an `OR` (D1). No C++ or Python interface changes.

**Files**:

- Query language: `src/core_server/internal/parsing/ceql_query/CEQLQueryParser.g4` and its regenerated
  `autogenerated/` files; `visitors/where_visitor.hpp`.
- Formulas: `src/core_server/internal/ceql/cel_formula/formula/` gains `and_formula.hpp`;
  `not_event_type_formula.hpp` becomes `not_formula.hpp`; `visitors/formula_visitor.hpp`,
  `formula_to_logical_cea.hpp`, `get_all_as_variables_visitor.hpp` and `get_all_atomic_filters.hpp` learn `AND` and
  the new name.
- Evaluation: `src/core_server/internal/evaluation/logical_cea/transformations/constructions/` gains
  `intersection.hpp`; `negate_expected.hpp` becomes `not_atomic.hpp`.
- Tests: `src/tests/unit_tests/core_server/internal/` `parsing/where.cpp`, `parsing/filter.cpp`,
  `ceql_transformations/formula_to_ndcea.cpp`, `evaluation/evaluation_algorithm/not-eval.cpp`.

## What is tested where

- The automaton of `NOT` reads an event exactly when α's predicates all fail, for every evaluation of their bits; it
  normalizes α's epsilon transitions; it throws on an α that captures more than one event: unit,
  `ceql_transformations/formula_to_ndcea.cpp` (from PR #180).
- The complex events of each check of US1 and US2: unit, `evaluation/evaluation_algorithm/not-eval.cpp`, through the
  backend, one test case per check.
- The precedence of D3, `FILTER` included, and the shape of the parsed formula: unit, `parsing/where.cpp` (from PR
  #180, and one test for `FILTER` after `OR`, which no check's output tells apart).
- The syntax errors of US2.8 and US3: unit, `evaluation/evaluation_algorithm/not-eval.cpp`, through
  `NotQueryRunner`, so they parse against the spec's `Stock`, asserting `ParsingSyntaxException` (P3).
- That no other query changes (US1.4): e2e, `make e2e`.

## How each story is tried

- US1: `make test-files FILES="src/tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/not-eval.cpp"`
  passes, and a few lines of Python through `pycer` with the Problem's query,
  `NOT(SELL FILTER SELL[name='MSFT'] OR SELL[price > 100])`, over its four events print two complex events, at
  positions 2 and 3 (four on `main`).
- US2: the same lines of Python with `BUY : NOT(SELL AS s FILTER s[name='MSFT'])` over US2.1's events print one
  complex event, from 2 to 3, holding only the BUY; and `SELL AND BUY` prints the syntax error.
- US3: `make test-files FILES="src/tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/not-eval.cpp"`
  passes, its three US3 cases asserting `ParsingSyntaxException`.

## Extra checks

The checks have no source to read; each covers a command.

- e2e, US1 and US2: every query of every dataset returns its expected results unchanged (US1.4; the rules' "Takes as
  given"). Both stories change `src/core_server/`; US2 also changes a grammar. US3 changes only tests.
- sanitizers, US2: `AndFormula`'s ownership of its sides and `Intersection`'s product-state indexing, under
  `make test SANITIZER=address`. Nothing here touches threads or the online path, so the thread sanitizer and the
  sanitizer e2e runs wait for `/5-converge`, which runs the check in full.

## Risks and things to confirm at checkpoints

- The tests on `main` that pin the old automaton's exact shape (`formula_to_ndcea.cpp`, "Basic Not Event Type
  Formula", "… Filtered", "… Sequencing Formula", "Not event with sequence" 1 to 3) may fail with the new construction. PR #180 kept them
  passing; if one fails, it is read against D1 and changed only where it encoded the old construction. Checked at
  US1's checkpoint.
- US1.5: that an event of another stream of `FROM` reads its "is a SELL" bit as false, so `NOT(SELL)` captures it.
  The quarantine routes a query only the events of its `FROM` streams (`quarantiner.hpp`), which settles US1.6; US1.5
  is checked at US1's checkpoint.
- US2.10: `SELECT s` with `s` bound only inside `NOT` should pass: the `SELECT` check accepts any `AS` variable of
  the `WHERE` clause (`select_visitor.hpp:43-54`), which `NOT(SELL AS s)` reaches through T010's
  `visitAtomic_cel_formula_as`, as `AS` outside `NOT` does at `where_visitor.hpp:83`; and `query_catalog.cpp:481-486`
  gives `s` a marking, since `GetAllASVariablesVisitor` visits inside `NOT`. That `s` is then output empty is
  checked at US2's checkpoint.
- The size of `NOT(α)`'s automaton for a large `OR` (D11): the benchmark at US2's checkpoint (P5).
