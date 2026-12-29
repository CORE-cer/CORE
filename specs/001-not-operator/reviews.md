# Reviews: NOT captures exactly the events its atomic formula doesn't

What the reviews found and what was done with each, and what build decided or left. `/2-spec` creates it with the spec
review; each section after is written as its review happens (`skills/3-plan/review-loop.md#record`).

## spec review

- Own pass (2026-12-06): the Problem's example now gives the output measured on `main` (four complex events where
  the paper gives two); the stream every check runs over is stated once, above the stories.
- Reviewer: claude [a9b33ea2b54cf9d42], launched 2026-12-06
- Round 1: three asks reopened the grill. RS1 asked: keep the generic syntax error, US3 reworded; a better error is
  a roadmap item. RS2 asked: accept variables crossing `NOT` (D6 widened, US2.10, US2.11); rejecting them is a
  roadmap item. RS3 asked: `NOT` reads every stream of `FROM` and only those (D10, US1.5, US1.6). RS4 fixed, with the
  user's answer of no size limit (D11). RS5 fixed (D3 reworded, US2.5, US2.6). RS6 fixed (US2.2 cites D6). RS7 fixed
  (US2.9 has a stream). RS8 fixed (US1.4). RS9 declined: the user settled the removals and renames in the grill
  (Q8.2), and a decision can say what goes without a check.
- Round 2: verdict approved; RS1 to RS8 fixed, RS9's decline accepted.
- Result: approved 2026-12-06

## plan review

- Own pass (2026-12-06): every check and decision has a task (D8 and D10 were missing, now on T001 and T004); US2.8's
  and US3's syntax-error tests moved to `not-eval.cpp`, so they parse against the spec's `Stock`; closing PR #180
  (D8) is said to be the pull request's, not build's; the sizing (one explore agent per story) found each story fits
  one executor: US1 reads about 900 lines of construction and optimization code and two test files, US2 about 150
  new lines across the grammar, the formulas and `Intersection`, with the parser visitors, US3 one test file. From
  it, T014 moves the first benchmark CSV aside before the second run, which overwrites it, and the US2.10 risk now
  cites where `SELECT` accepts a variable bound only inside `NOT`. A sizing claim that US1's `OR` of filters needs
  US2's grammar was checked and declined: `main`'s `filter` rule has `OR` (`CEQLQueryParser.g4:83`).
- Reviewer: claude [aadd031cd3d1539d6], launched 2026-12-06
- Round 1: RP1 fixed (the plan names the step and commands that close PR #180 and delete its branch); RP2 fixed (P5:
  the filter's `OR` over one event type, which both grammars parse; how `main`'s build is made); RP3 fixed (T011
  tests where `FILTER` binds); RP4 fixed (P4, T003: the runner takes its `SELECT` list); RP5 fixed; RP6 fixed (the
  missing test listed; T002 renames the "Basic Not Event Type …" tests); RP7 fixed (T002, T011 take P2's names);
  RP8 fixed (US3's demo).
- Round 2: verdict approved; RP1 to RP8 fixed. Its note that `where.cpp`'s catalog gives `H` no attribute is in T011.
- Result: approved 2026-12-06

## build

### Technical choices

- 2026-12-06 T003 [note]: `NotQueryRunner` always declares the stream `News` (`POST`), instead of only for the tests that read it — one helper, and a stream a query doesn't read changes nothing (US1.6 checks it) — cost if wrong: none
- 2026-12-06 T011 [ask]: the `FILTER` precedence test (`NOT ( H OR T FILTER T[temp>2] )`) is in `parsing/filter.cpp`, filtering `T`, instead of `parsing/where.cpp` filtering `H` — `where.cpp`'s catalog has no attribute on `H` or `T`, `filter.cpp`'s gives `T` the attribute `temp` and has the `NOT` query helper — cost if wrong: none → confirmed 2026-12-06
- 2026-12-06 T013 [note]: US2.11's test expects the event at 0 twice in the complex event (as `BUY` and as `b`), instead of once — the converted enumerator that `DirectOutputTestResultHandler` and the client receive (`QueryCatalog::convert_enumerator`) holds one entry per variable an event is marked with, so `BUY AS b ; SELL` without `NOT` holds the BUY twice as well; `PyOfflineServer`'s printed output lists each event once, which is why it shows one; the engine's marking is the same, and it is still only that event — cost if wrong: none

[- YYYY-MM-DD T0xx [ask|note]: the choice, instead of the alternative turned down — why — cost if wrong → confirmed
YYYY-MM-DD, or overruled YYYY-MM-DD: what instead (`ask` only)]

### Demos

- US1 (2026-12-06): `make test-files FILES=".../not-eval.cpp"`, and the Problem's query through `pycer` over its four events → tests pass; the query prints two complex events, each binding no event, for the third and fourth events (the spec measured four on `main`)
- US2 (2026-12-06): `BUY : NOT(SELL AS s FILTER s[name='MSFT'])` through `pycer` over US2.1's events → one complex event holding only the BUY at 2; `SELL AND BUY` → rejected with `PyParsingSyntaxException` (syntax error at `AND`)
- US2 benchmark (2026-12-06, T014): Release `pycer` of `main` (49e99d27) against this branch, `benchmark_queries.py --dataset stocks`, 3 runs per query: the sum of the 37 queries' averages is 36.29s on `main` and 34.55s on the branch (0.95); the largest ratio is q12_any, 0.263s against 0.298s (noise: its three runs on the branch range from 0.27s to 0.35s). Scratch timing of `NOT(SELL FILTER SELL[price > 1] OR … OR SELL[price > k])` over the stocks CSV, window 1000 events, 3 runs: k=1, 2, 4 take 0.307s, 0.288s, 0.297s on the branch and 0.288s, 0.330s, 0.300s on `main`; no growth with k, no regression
- US3 (2026-12-06): `make test-files FILES=".../not-eval.cpp"` → passes, its three US3 cases asserting `ParsingSyntaxException` for `NOT(BUY : SELL)`, `NOT(BUY+)` and `NOT(NOT(SELL))`

[- US1 (YYYY-MM-DD): the command or address tried → what it showed, in one line; never the raw output]

### Checks

- e2e (US1, 2026-12-06): passed, `make e2e` (125 passed; the 6 online cases are skipped by default). No e2e query uses `NOT`, so it shows that the shared compile step changed no other query's results (US1.4)
- sanitizers (US1, 2026-12-06): not needed: `CEA::NotAtomic` builds an automaton by value at query compile time, with no threads, locks, atomics or owned pointers, and nothing on the online path or the streamer changed
- e2e (US2, 2026-12-06): passed, `make e2e` (125 passed; the 6 online cases are skipped by default), after the grammar's change and `AndFormula`; no e2e query uses `NOT`, so this shows no other query's results changed (US1.4)
- sanitizers (US2, 2026-12-06): passed, `make test SANITIZER=address` (184 + 9 test cases), over `AndFormula`'s ownership of its sides and `Intersection`'s product states; the thread sanitizer and the sanitizer e2e runs left for converge, as the plan says (nothing here touches threads or the online path)
- e2e (US3, 2026-12-06): not needed: US3 adds three test cases to `not-eval.cpp` and changes nothing under `src/core_server/`, `src/shared/`, `src/pybind/`, a grammar or a dataset
- sanitizers (US3, 2026-12-06): not needed: only unit tests changed; no thread, lock, ownership or online code
- e2e (converge, 2026-12-06): passed, `make e2e` (125 passed, 6 online cases skipped by default), on the whole feature
- sanitizers (converge, 2026-12-06): passed, `make test SANITIZER=address` and `make test SANITIZER=thread` (187 + 9 test cases each), `make e2e-asan` and `make e2e-tsan` (default `K`, 20 passed each, no sanitizer report)
- e2e (converge RB1, 2026-12-06): not needed: RB1's fix adds one unit test to `formula_to_ndcea.cpp`, nothing under `src/core_server/`, `src/shared/`, `src/pybind/` or a grammar
- sanitizers (converge RB1, 2026-12-06): not needed: only a unit test changed; no thread, lock, ownership or online code

- e2e (code review, 2026-12-06): passed, `make e2e` (125 passed, 6 online cases skipped by default), after the
  fixes of CodeRabbit's threads
- sanitizers (code review, 2026-12-06): not needed: the fixes of CodeRabbit's threads change `AndFormula`'s text and
  trim `Intersection`'s product with the existing `RemoveUnreachableStates`, at query compile time; no thread, lock,
  owned pointer or online code
[- <extra check> (US1, or the step, YYYY-MM-DD): the result, and what was read or why (litespec's
`docs/extra-checks.md#record`), "not needed" included. Delete the heading when the rules have no extra checks.]

### Parked

[- T0xx: why it stopped, what it needs]

### Questions

[- Q1 (T0xx): the question; meanwhile: the option taken → answered YYYY-MM-DD: the answer, and where the spec has
it]

## converge

- Own pass (2026-12-06): gate passed (every task `[X]`; nothing parked, no questions). Read the code against US1.1 to
  US3.3, D1 to D11 and P1 to P5: each has its code and a test, and no gap was found. Every formula visitor
  (`FormulaToLogicalCEA`, `GetAllASVariablesVisitor`, `GetAllAtomicFilters`) handles `AndFormula` and `NotFormula`;
  no old name (`NegateExpected`, `NotEventTypeFormula`, `not_event_type_atomic_cel_formula`) is left; formulas are
  never serialized, so the online path is untouched. The glossary and decision 0001 already say what `NOT` and `AND`
  mean now; the area files hold no rule this changes. `make check` passed. The extra checks ran in full on the whole
  feature and passed (§ build › Checks); none was skipped by the user and no difference was accepted. Still the
  handoff's, per the plan: closing PR #180 once this one opens (D8).
- Reviewer: claude [aec1dfec1226dbe33], launched 2026-12-06
- Round 1: no CRITICAL, HIGH or MEDIUM finding. RB1 fixed (test "Not rejects automata that accept without reading
  an event", which fails with `NotAtomic`'s guard removed); RB2 declined: P5 set the benchmark as a comparison with
  `main`, whose grammar parses only the one-event-type `OR`, and D11 accepts the automaton's growth since it is built
  once per query, not per event.
- Round 2: verdict approved; RB1 fixed, RB2's decline accepted.
- Result: approved 2026-12-06

## code review

- Triage (2026-12-06): needed: it changes CEQL's grammar, an interface query authors depend on, and about 510 lines
  of source besides tests and the generated parser.
- The user's answer (2026-12-06): run it; push, open the pull request as a draft (the close gate holds the merge;
  `/6-code-review` takes it out of draft at its result), and close PR #180 pointing to it (D8).
- Merge request: https://github.com/CORE-cer/CORE/pull/185
- This run's answer (2026-12-06): push, post the findings and replies on the pull request, and take it out of draft
  at the review's result.
- Reviewer: claude [ab697c1e641184d49], launched 2026-12-06
- Round 1: no finding (no CRITICAL, HIGH, MEDIUM or LOW); `make test` passed in its run. No people's threads on the
  pull request (CodeRabbit skips drafts).
- Result: approved 2026-12-06
- People's threads (2026-12-06), CodeRabbit's four, from its review when the pull request left draft, before
  `.coderabbit.yaml` turned automatic reviews off:
  - `spec.md` D10, "in the order they arrive": fixed; D10 says the order its quarantine passes events on, which for
    `FIXED_TIME` and `BOUNDED_TIME` is the order of time.
  - `and_formula.hpp`, the catalog's query text loses an `AND`'s grouping: fixed; `AND` puts itself, and an `OR` or
    `FILTER` operand, in parentheses (test "not of and keeps its grouping in the query text").
  - `intersection.hpp`, a chain of `AND`s builds every pair of states before `NOT` trims them: fixed; `Intersection`
    keeps only the pairs a run can reach (test "Intersection keeps only the state pairs a run can reach").
  - `CEQLQueryParser.cpp` (`WhereVisitor`), an `AS` variable also holds the events read before its operand: declined
    on the user's word: the `AS` outside `NOT` has done the same on `main`, so it is a roadmap item for both.
- CI's clang-tidy (2026-12-08), after the close: failed on `intersection.hpp`, where the code review's fix uses
  `std::move` without `<utility>` (`misc-include-cleaner`); it stops at the first failure. Fixed. clang-tidy had never
  run locally: `make tidy` ran the system's clang-tidy 23, which fails on code CI accepts, so it now takes clang-tidy
  21, as `make fmt` takes clang-format 21; with it, the branch's changed sources pass. Moving to LLVM 23 is a
  roadmap item.
