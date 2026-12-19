# Tasks: NEXT and LAST find the first and the last event an atomic formula captures

From [spec.md](spec.md) and [plan.md](plan.md), for the agents that build it. One line per task: where, what, and the
checks (US1.2), decisions (D3) or plan choices (P4) it carries out, which it never restates. `/4-build` builds one
story at a time and stops at each checkpoint.

## US1. A query author can ask for the first event a formula captures

- [ ] T001 `src/tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/` `common.hpp`, `common.cpp`,
  `not-eval.cpp`: move `NotQueryRunner` and `SELL`, `BUY`, `POST` to `common` as `QueryRunner`, add the check of
  several complex events; `not-eval.cpp` uses it, its tests unchanged otherwise (P5)
- [ ] T002 `src/core_server/internal/parsing/ceql_query/CEQLQueryParser.g4`: `next_cel_formula` alternative of
  `cel_formula`, then `make grammar` (D2, D3, D6, P3)
- [ ] T003 `src/core_server/internal/ceql/cel_formula/formula/next_formula.hpp`: `NextFormula`, with `clone`,
  `equals` and `to_string`; `formula/visitors/formula_visitor.hpp` declares its `visit` (D4, P1, P4)
- [ ] T004 `formula/visitors/get_all_as_variables_visitor.hpp`, `get_all_atomic_filters.hpp`: `NextFormula`, visiting
  α (US1.2, US1.5)
- [ ] T005 `formula/visitors/formula_to_logical_cea.hpp`: `NextFormula` compiles to its expansion's automaton (D1, D5,
  P2)
- [ ] T006 `src/core_server/internal/parsing/ceql_query/visitors/where_visitor.hpp`: `visitNext_cel_formula` (D2)
- [ ] T007 `src/tests/unit_tests/core_server/internal/parsing/where.cpp`: the parsed shape of `NEXT(α)` with α an event,
  an `AS`, an `OR` and an `AND`; its text parses back to an equal formula, for α that keep their grouping
  (`H AS x OR T`, not `(H OR T) AS x`: plan, Risks) (US1.8, D4, D6)
- [ ] T008 `src/tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/next-last-eval.cpp`: one test
  case per check (US1.1–1.6, US1.9, US1.10)
- [ ] T009 `next-last-eval.cpp`: the catalog lists `BUY : NEXT(SELL)` with `NEXT(SELL)` in its formula, and a query
  whose `WHERE` is that formula returns US1.1's complex events (US1.7, US1.8)
- [ ] T010 check: e2e, in full: every expected result unchanged, the `SELECT LAST` queries (`q12_*`) included; no e2e
  query uses `SELECT NEXT`, which T008's US1.6 case covers (US1.11)
- [ ] T011 check: sanitizers, `make test SANITIZER=address`: `NextFormula`'s ownership of α, the copied automata (US1)

**Checkpoint US1.**

## US2. A query author can ask for the last event a formula captures

- [ ] T012 `CEQLQueryParser.g4`: `last_cel_formula` alternative, then `make grammar` (D2, D3, D6, P3)
- [ ] T013 `formula/last_formula.hpp`: `LastFormula`, as `NextFormula`; `formula_visitor.hpp` declares its `visit`
  (D4, P1, P4)
- [ ] T014 `formula/visitors/get_all_as_variables_visitor.hpp`, `get_all_atomic_filters.hpp`: `LastFormula`, visiting
  α (D1)
- [ ] T015 `formula/visitors/formula_to_logical_cea.hpp`: `LastFormula` compiles to its expansion's automaton (D1,
  D5, P2)
- [ ] T016 `visitors/where_visitor.hpp`: `visitLast_cel_formula` (D2)
- [ ] T017 `parsing/where.cpp`: the parsed shape of `LAST(α)`; its text parses back to an equal formula, for α that
  keep their grouping (US2.7, D4)
- [ ] T018 `next-last-eval.cpp`: one test case per check (US2.1–2.5)
- [ ] T019 `next-last-eval.cpp`: the listed formula of `LAST(SELL) : BUY`, and the query rewritten from it (US2.6,
  US2.7)
- [ ] T020 check: e2e, in full: every expected result unchanged (US1.11)
- [ ] T021 check: sanitizers, `make test SANITIZER=address`: `LastFormula`'s ownership of α, the copied automata (US2)

**Checkpoint US2.**

## US3. A query with a formula `NEXT` or `LAST` doesn't accept is rejected

- [ ] T022 `next-last-eval.cpp`: each query of US3.1–3.4 throws `ParsingSyntaxException` (US3.1–3.4, D2)
- [ ] T023 `next-last-eval.cpp`: the complex events of US3.5 and US3.6 (US3.5, US3.6, D2)

**Checkpoint US3.**
