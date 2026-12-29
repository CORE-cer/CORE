# Tasks: NEXT and LAST find the first and the last event an atomic formula captures

From [spec.md](spec.md) and [plan.md](plan.md), for the agents that build it. One line per task: where, what, and the
checks (US1.2), decisions (D3) or plan choices (P4) it carries out, which it never restates. `/4-build` builds one
story at a time and stops at each checkpoint.

## US1. A query author can ask for the first event a formula captures

- [X] T001 `src/tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/` `common.hpp`, `common.cpp`,
  `not-eval.cpp`: move `NotQueryRunner` and `SELL`, `BUY`, `POST` to `common` as `QueryRunner`, add the check of
  several complex events; `not-eval.cpp` uses it, its tests unchanged otherwise (P5)
- [X] T002 `src/core_server/internal/parsing/ceql_query/CEQLQueryParser.g4`: `next_cel_formula` alternative of
  `cel_formula`, then `make grammar` (D2, D3, D6, P3)
- [X] T003 `src/core_server/internal/ceql/cel_formula/formula/next_formula.hpp`: `NextFormula`, with `clone`,
  `equals` and `to_string`; `formula/visitors/formula_visitor.hpp` declares its `visit` (D4, P1, P4)
- [X] T004 `formula/visitors/get_all_as_variables_visitor.hpp`, `get_all_atomic_filters.hpp`: `NextFormula`, visiting
  α (US1.2, US1.5)
- [X] T005 `formula/visitors/formula_to_logical_cea.hpp`: `NextFormula` compiles to its expansion's automaton (D1, D5,
  P2)
- [X] T024 `src/core_server/internal/evaluation/cea/cea.hpp`: an automaton left with no initial state gets one
  non-final initial state with no transitions (US1.12, US1.13, D5, P7)
- [X] T006 `src/core_server/internal/parsing/ceql_query/visitors/where_visitor.hpp`: `visitNext_cel_formula` (D2)
- [X] T007 `src/tests/unit_tests/core_server/internal/parsing/where.cpp`: the parsed shape of `NEXT(α)` with α an event,
  an `AS`, an `OR`, an `AND` and a numeric `FILTER` (the test's stream gains a numeric attribute, as `filter.cpp`'s
  has), and of `NEXT(H):+`, `NEXT(H)+` and `NEXT(H) OR T`; its text is the one the test writes out, with the same
  variable names, and parses back to an equal formula, for α CORE prints correctly (plan, Risks) (US1.8, D4, D6)
- [X] T008 `src/tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/next-last-eval.cpp`: one test
  case per check (US1.1–1.6, US1.9, US1.10, US1.12, US1.13)
- [X] T009 `next-last-eval.cpp`: the catalog lists `BUY : NEXT(SELL)` with `NEXT(SELL)` in its formula, and a query
  whose `WHERE` is that formula returns US1.1's complex events (US1.7, US1.8)
- [X] T010 check: e2e, in full: every expected result unchanged, the `SELECT LAST` queries (`q12_*`) included; no e2e
  query uses `SELECT NEXT`, which T008's US1.6 case covers (US1.11)
- [X] T011 check: sanitizers, `make test SANITIZER=address`, `make test SANITIZER=thread`, `make e2e-asan`,
  `make e2e-tsan`: `NextFormula`'s ownership of α, the copied automata, P7's state (US1)
- [X] T025 check: benchmark, after `make pycer BUILD_TYPE=Release` in each checkout (T011 leaves a sanitizer
  `pycer` installed), `.venv/bin/python tests/benchmark/benchmark_queries.py --dataset stocks` on `main` and on the
  branch with US1's changes; the two commits (the branch's once US1 is committed) and times in `reviews.md` § build,
  Checks, and in the merge request (P6, constitution II)

**Checkpoint US1.**

## US2. A query author can ask for the last event a formula captures

- [X] T012 `CEQLQueryParser.g4`: `last_cel_formula` alternative, then `make grammar` (D2, D3, D6, P3)
- [X] T013 `formula/last_formula.hpp`: `LastFormula`, as `NextFormula`; `formula_visitor.hpp` declares its `visit`
  (D4, P1, P4)
- [X] T014 `formula/visitors/get_all_as_variables_visitor.hpp`, `get_all_atomic_filters.hpp`: `LastFormula`, visiting
  α (D1)
- [X] T015 `formula/visitors/formula_to_logical_cea.hpp`: `LastFormula` compiles to its expansion's automaton (D1,
  D5, P2)
- [X] T016 `visitors/where_visitor.hpp`: `visitLast_cel_formula` (D2)
- [X] T017 `parsing/where.cpp`: the parsed shape of `LAST(α)`, with T007's α and shapes; its text parses back to an
  equal formula, its text the one the test writes out (US2.7, D4, D6)
- [X] T018 `next-last-eval.cpp`: one test case per check (US2.1–2.5, US2.8, US2.9)
- [X] T019 `next-last-eval.cpp`: the listed formula of `LAST(SELL) : BUY`, and the query rewritten from it (US2.6,
  US2.7)
- [X] T020 check: e2e, in full: every expected result unchanged (US1.11)
- [X] T021 check: sanitizers, `make test SANITIZER=address`, `make test SANITIZER=thread`, `make e2e-asan`,
  `make e2e-tsan`: `LastFormula`'s ownership of α, the copied automata (US2)

**Checkpoint US2.**

## US3. A query with a formula `NEXT` or `LAST` doesn't accept is rejected

- [X] T022 `next-last-eval.cpp`: each query of US3.1–3.4 throws `ParsingSyntaxException` (US3.1–3.4, D2)
- [X] T023 `next-last-eval.cpp`: the complex events of US3.5 and US3.6 (US3.5, US3.6, D2)

**Checkpoint US3.**
