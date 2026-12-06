# Tasks: NOT captures exactly the events its atomic formula doesn't

From [spec.md](spec.md) and [plan.md](plan.md), for the agents that build it. One line per task: where, what, and the
checks (US1.2), decisions (D3) or plan choices (P4) it carries out, which it never restates. `/4-build` builds one
story at a time and stops at each checkpoint.

PR #180's code is `git diff 3899498a origin/fix/not-atomic-semantics -- src`, its generated parser files excepted
(P1).

## US1. A query author gets from `NOT` exactly the events its formula doesn't capture

- [ ] T001 `src/core_server/internal/evaluation/logical_cea/transformations/constructions/not_atomic.hpp`: PR #180's
  `negate_expected.hpp` as `CEA::NotAtomic`, replacing `negate_expected.hpp`; `formula_to_logical_cea.hpp` uses it
  (D1, D2, D8, D9, P2, P3)
- [ ] T002 `src/tests/unit_tests/core_server/internal/ceql_transformations/formula_to_ndcea.cpp`: PR #180's tests
  "Not negates the whole OR of filters", "Not normalizes epsilon transitions…", "Not rejects automata that capture
  more than one event", with its `build_logical_cea` and `not_cea_reads`; the old NOT tests still pass, or are changed
  only where they encoded the old construction, and the "Basic Not Event Type …" ones renamed "Basic Not …"; drop
  the commented-out test ideas and the leftover comments; PR #180's tests take P2's names (D1, D9, P2)
- [ ] T003 `src/tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/not-eval.cpp`: PR #180's
  `NotQueryRunner`, extended with the `SELECT` list, the `FROM` streams and a `News` stream with `POST` (P4)
- [ ] T004 same file: one test case per check, the complex events and their intervals and bound events (US1.1, US1.2,
  US1.3, US1.5, US1.6, D10)
- [ ] T005 `src/tests/unit_tests/core_server/internal/parsing/filter.cpp`: drop the leftover comments about `NOT`
  ("Agregue esto…", "Test de FILTER NOT") (D9)
- [ ] T006 check: e2e, every query's expected results unchanged (US1.4)

**Checkpoint US1.**

## US2. A query author can write any atomic formula inside `NOT`

- [ ] T007 `src/core_server/internal/parsing/ceql_query/CEQLQueryParser.g4`: PR #180's `atomic_cel_formula`
  (parentheses, `AS`, `AND`, `OR`, `FILTER`, in D3's order); rename the label `not_event_type_atomic_cel_formula` to
  `not_cel_formula`; `make grammar` (D3, D4, D5, D9, P1, P2)
- [ ] T008 `src/core_server/internal/ceql/cel_formula/formula/not_formula.hpp`: `NotEventTypeFormula` renamed
  `NotFormula`, its child `formula`; every use updated, the three visitors and the tests included (D9, P2)
- [ ] T009 `src/core_server/internal/ceql/cel_formula/formula/and_formula.hpp` and
  `src/core_server/internal/evaluation/logical_cea/transformations/constructions/intersection.hpp`: PR #180's
  `AndFormula` and `CEA::Intersection`; `formula_visitor.hpp`, `formula_to_logical_cea.hpp`,
  `get_all_as_variables_visitor.hpp` and `get_all_atomic_filters.hpp` visit `AndFormula` (D4, D7)
- [ ] T010 `src/core_server/internal/parsing/ceql_query/visitors/where_visitor.hpp`: PR #180's visits of the new
  `atomic_cel_formula` alternatives, and `visitNot_cel_formula` (D3, D4, D6)
- [ ] T011 `src/tests/unit_tests/core_server/internal/parsing/where.cpp`: PR #180's four parsing tests of `NOT` with
  `OR`, `AND`, `AS` and the precedence, with P2's names; and `NOT ( H OR T FILTER H[…] )` parses as
  `FilterFormula(OrFormula(H, T), …)`, so `FILTER` binds loosest, over a catalog where `H` has an attribute, as
  `parsing/filter.cpp`'s has (D3)
- [ ] T012 `src/tests/unit_tests/core_server/internal/ceql_transformations/formula_to_ndcea.cpp`: PR #180's "Not
  negates an OR of event types" and "Not of an empty atomic formula reads every event" (US2.2, US2.4)
- [ ] T013 `src/tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/not-eval.cpp`: one test case per
  check, the complex events and their intervals and bound events (US2.1–2.7, US2.9–2.11); `SELL AND BUY` throws
  `ParsingSyntaxException` (US2.8, P3)
- [ ] T014 benchmark, as P5 says: Release `pycer` from `main` and from the branch; `tests/benchmark/benchmark_queries.py --dataset
  stocks` (it writes `benchmark_Release.csv` in the dataset's folder: move the first run's aside before the second)
  and the scratch timing of `NOT(SELL FILTER SELL[price > 1] OR … OR SELL[price > k])` for k = 1, 2, 4; numbers in `reviews.md` § build (D11,
  P5)
- [ ] T015 check: e2e, every query's expected results unchanged (US1.4)
- [ ] T016 check: sanitizers, `make test SANITIZER=address` over `AndFormula` and `Intersection`

**Checkpoint US2.**

## US3. A query whose formula inside `NOT` isn't atomic is rejected

- [ ] T017 `src/tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/not-eval.cpp`: `NOT(BUY : SELL)`, `NOT(BUY+)` and
  `NOT(NOT(SELL))` throw `ParsingSyntaxException` (`shared/exceptions/parsing/parsing_syntax_exception.hpp`), in place of PR #180's "NOT rejects formulas that are not atomic"
  (US3.1–3.3, D5, P3)

**Checkpoint US3.**
