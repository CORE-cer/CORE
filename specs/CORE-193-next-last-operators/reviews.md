# Reviews: NEXT and LAST find the first and the last event an atomic formula captures

What the reviews found and what was done with each, and what build decided or left. `/2-spec` creates it with the spec
review; each section after is written as its review happens (`skills/3-plan/review-loop.md#record`).

## spec review

- Own pass (2026-12-19): every US3 check names D2; US3.5's formula parenthesized so it parses as meant; each check's
  output verified against the hand-written expansion in pycer; the glossary's NEXT entry says "captures the same
  events as α" after `;`; the explanation of `:` lives in the glossary, since CORE has no CEQL reference for users.
- Reviewer: claude a7780acb98c2fa4a9, launched 2026-12-19
- Round 1: RS1 fixed (US1.7/US1.8 and US2.6/US2.7 check the listed formula, not the whole query's text); RS2 fixed
  (D2 cites decision 0001; US3.5 and US3.6 give outputs); RS3 fixed (glossary entries give both consequences); RS4
  fixed (D6, US1.9, US1.10); RS5 fixed (D3's reason); RS6 fixed; RS7 fixed (not planned)
- Round 1 verify: all seven fixed, no regressions
- Result: approved 2026-12-19

## plan review

- Own pass (2026-12-19): every check and decision has a task; a cited line number corrected
  (`annotate_predicates_with_new_physical_predicates.hpp:45`); sized per story by explore agents: US1 and US2 each
  about 1,000–1,500 lines to read (the largest, `not-eval.cpp`, only around its runner), US3 tests only, so no story is
  split into parts; no pending cleanups (the project keeps none).
- Reviewer: claude aa1ff1b0ba4059933, launched 2026-12-19
- Round 1: RP1 fixed (P6 answers the Evaluation rule on `AND` outside `NOT`; close updates it); RP2 fixed (T007, T017
  round-trip only α that keep their grouping; Risks names the `AS` over `OR` gap, a card at US1's checkpoint); RP3
  fixed (P2: a copy per use); RP4 fixed (US1.6, US2.5 in `next-last-eval.cpp`); RP5 fixed (T010); RP6 fixed
  (Principles III: valgrind); RP7 fixed (P5: up to two); RP8 fixed (T003, T013 declare the visitor's `visit`)
- Round 1 verify: all eight fixed, nothing broken
- Result: approved 2026-12-19
- Reviewer: claude dcc1b5 (CORE-193-plan-reviewer-claude-4b6232), launched 2026-12-29 | codex a2da3f
  (CORE-193-plan-reviewer-codex-4b6232), launched 2026-12-29: a fresh plan review by both, at the user's request,
  after the rebase onto litespec 4
- Round 1: claude:RP1, codex:RP1 fixed (one defect: spec D5, US1.12–1.13, US2.8–2.9; plan P7, P6 benchmark,
  Principles II; T024, T025); claude:RP2, codex:RP2, codex:RP3 asked: D4 narrowed to the operator's own text, the
  printer's gaps stay CORE-233's (spec D4, Out of scope; plan Risks); claude:RP3, codex:RP5 fixed (T007, T017 compare
  the text too, a numeric `FILTER` α); claude:RP4 fixed (plan Risks' example); claude:RP5 fixed (T007's shapes);
  codex:RP4 asked: all four sanitizer commands on US1 and US2 (plan Extra checks, T011, T021)
- Round 2: claude verdict: approved, with five regressions; codex verdict: open RP6. codex:RP6, claude regressions 3
  and 4 fixed (P6, T025: the CI job times only the branch, so T025 compares with `main` after `make pycer
  BUILD_TYPE=Release`, recorded here and in the merge request); codex:RP5 fixed (T007, T017: the text the test writes
  out); claude:RP2 fixed (the printer's other gaps commented on CORE-233); claude regressions 1, 2 and 5 fixed (spec
  Problem; plan Risks: no `FILTER` on the right of `OR`; T007: the test's stream gains a numeric attribute)
- Round 3: claude verdict: approved, a LOW note on P2; codex verdict: approved, a note on T025. P2 fixed (the checks
  with `AND` inside the operator follow from the paper and decision 0001, not the hand-written expansion); T025 fixed
  (the branch's commit recorded once US1 is committed)
- Round 4: claude verdict: approved; codex verdict: approved
- Result: approved 2026-12-29 (by claude and codex)

## build

### Technical choices

- 2026-12-29 T001 [note]: `QueryRunner` summarizes a complex event by its interval and its events' times, which the tests set to their positions, instead of comparing event types and attributes — one comparison states a check's whole output — cost if wrong: test code only.
- 2026-12-29 T009 [note]: the listed formula is cut from the catalog's query text after `Where `, and the rewritten query is built from it, instead of rewriting the whole listed text, which this spec doesn't promise reads back (D4) — cost if wrong: test code only.

### Demos

- US1 (2026-12-29): passed make check — `BUY : NEXT(SELL)` over US1.1's events in `PyOfflineServer` printed two complex
  events, each BUY with the SELL at 2 (intervals print as arrival times); with `FILTER SELL[price > 65]` after `NEXT`,
  over US1.10's events, none. The plan's risks: regenerating the parser gives the same files with no ANTLR warning; a
  `FILTER` on the right of `OR` does read back over both sides (CORE-233)
- US2 (2026-12-29): passed make check — `LAST(SELL) : BUY` over US2.1's events in `PyOfflineServer` printed one complex
  event, the SELL at 1 with the BUY at 2; regenerating the parser gives the same files with no ANTLR warning
- US3 (2026-12-29): passed make check — `NEXT(SELL ; BUY)` in `PyOfflineServer` was rejected with `Syntax error: ;`; the
  rest covered by tests

### Checks

- e2e (US1, 2026-12-29): passed — `make e2e` in full: 125 passed, 6 skipped (the online tests); `stocks` `q12_*`
  (`SELECT LAST`) included
- sanitizers (US1, 2026-12-29): passed — the unit tests under address and thread (204 and 9 test cases each),
  `make e2e-asan` and `make e2e-tsan` (20 queries each), no sanitizer report
- benchmark (US1, 2026-12-29): passed — `benchmark_queries.py --dataset stocks`, Release, 37 queries, 3 repeats, twice
  with the order swapped: `main` (3cab8dd8) 34.41 s and 34.64 s, the branch with US1 (d57ffdc0) 34.87 s and 34.63 s; best of the six
  runs per query, summed: 33.85 s and 34.01 s (+0.5%), within the noise between rounds
- e2e (US2, 2026-12-29): passed — `make e2e` in full: 125 passed, 6 skipped (the online tests); `stocks` `q12_*` included
- sanitizers (US2, 2026-12-29): passed — the unit tests under address and thread (215 and 9 test cases each; thread in a
  scratch copy of the same sources), `make e2e-asan` and `make e2e-tsan` (20 queries each), no sanitizer report
- benchmark (US2, 2026-12-29): not needed — US2 changes nothing under `evaluation/`; P6's comparison is US1's
- e2e (US3, 2026-12-29): not needed — US3 adds only unit tests
- sanitizers (US3, 2026-12-29): not needed — US3 adds only unit tests; they run in full again at converge
- e2e (converge, 2026-12-29): passed — `make e2e` in full: 125 passed, 6 skipped (the online tests)
- sanitizers (converge, 2026-12-29): passed — the unit tests under address and thread (221 and 9 test cases each), and
  the 20 `q1_`/`q10_` e2e queries under each, no sanitizer report; the make targets' commands run in scratch copies of
  the same sources, the e2e ones split by dataset
- valgrind (converge, 2026-12-29): passed — the 221 unit test cases in six shards, 0 errors
- benchmark (converge, 2026-12-29): not needed — nothing under `evaluation/` changed since US1's comparison
- sanitizers (converge, 2026-12-29): passed — after the build review's fixes, which change only unit tests: the unit
  tests under address and thread again (221 and 9 test cases each), no report; valgrind again, 0 errors. Not run again:
  the e2e queries, plain and under the sanitizers, since no engine code changed
- e2e (code-review, 2027-01-01): not needed — round 1's fixes change a unit test and documents, no engine code
- sanitizers (code-review, 2027-01-01): not needed — the same: one test case more, over `QueryRunner` as it was

### Parked

[- T0xx: why it stopped, what it needs]

### Questions

[- Q1 (T0xx): the question; meanwhile: the option taken → answered YYYY-MM-DD: the answer, and where the spec has
it]

## converge

- Own pass (2026-12-29): gate passed (every task `[X]`; nothing parked, no questions). Read the code against US1.1 to
  US3.6, D1 to D6 and P1 to P7: each has its code and a test or a check, no gap found, no fix made. Every formula visitor
  handles both operators; regenerating the parser changes no file. Beyond the plan, 600 random queries (α of events,
  `FILTER`, `AS` and `OR`, 13 surrounding formulas, with and without `WITHIN`) gave the same output written with
  `NEXT` or `LAST` and with the expansion by hand; 285 of them had output. `AND` inside isn't covered there, since the
  expansion can't be written with it. Left for `/7-close`: the Query language and Evaluation rules that say `AND` is
  only inside `NOT` (D2, P6).
- Reviewer: claude eef922 (CORE-193-build-reviewer-claude-a18e05), launched 2026-12-29 | codex 53d17e
  (CORE-193-build-reviewer-codex-a18e05), launched 2026-12-29
- Round 1: nothing at CRITICAL or HIGH. claude:RB1 fixed (`common.cpp`'s unchecked optional, which clang-tidy 21
  rejects; clang-tidy passes on the feature's changed files); codex:RB1 fixed (`QueryRunner::send` fails when the query
  doesn't answer for an event of `FROM`, instead of counting a timeout as no complex event; with an engine made to never
  answer, US1.12's test now fails); codex:RB2 fixed (US1.5's and US1.9's tests check the variable's name); codex:RB3
  fixed (the test of `AND` renamed)
- Round 2: claude verdict: approved; codex verdict: approved
- Result: approved 2026-12-29 (by claude and codex)
- Checks: passed `make check`

## code review

- Decision: run — needed: it changes an interface others depend on, CEQL (`NEXT(α)` and `LAST(α)` in `WHERE`), though small,
  139 lines of engine source
- Reviewer: claude c349a3 (CORE-193-code-reviewer-claude-f050e3), launched 2027-01-01 | codex 5f69e9
  (CORE-193-code-reviewer-codex-d69d3a), launched 2027-01-01; the first codex session, 5f880b, was closed by accident
  before it reported, and this one started over
- Merge request: https://github.com/CORE-cer/CORE/pull/237
- Round 1: claude: nothing to fix. codex:RC1 (CRITICAL) asked: reproduced for `NEXT`, `LAST` and, before this branch,
  `NOT`; CORE keeps comparing which variables bind the event, not how many times (decision 0002, spec D2 and US3.7, a
  test for both operators), and following the paper is CORE-238. codex:RC2 fixed (the glossary's expansions are valid
  CEQL)
- Checks: passed `make check`
- Round 2: claude verdict: approved, a note that US3.7's test checks the number of bound events, not their variables'
  names; codex verdict: approved
- Result: approved 2027-01-01 (by claude and codex)
- Threads: handled
