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

[- YYYY-MM-DD T0xx [ask|note]: the choice, instead of the alternative turned down — why — cost if wrong → confirmed
YYYY-MM-DD, or overruled YYYY-MM-DD: what instead (`ask` only)]

### Demos

- US1 (2026-12-06): `make test-files FILES=".../not-eval.cpp"`, and the Problem's query through `pycer` over its four events → tests pass; the query prints two complex events, each binding no event, for the third and fourth events (the spec measured four on `main`)

[- US1 (YYYY-MM-DD): the command or address tried → what it showed, in one line; never the raw output]

### Checks

- e2e (US1, 2026-12-06): passed, `make e2e` (125 passed; the 6 online cases are skipped by default). No e2e query uses `NOT`, so it shows that the shared compile step changed no other query's results (US1.4)
- sanitizers (US1, 2026-12-06): not needed: `CEA::NotAtomic` builds an automaton by value at query compile time, with no threads, locks, atomics or owned pointers, and nothing on the online path or the streamer changed

[- <extra check> (US1, or the step, YYYY-MM-DD): the result, and what was read or why (litespec's
`docs/extra-checks.md#record`), "not needed" included. Delete the heading when the rules have no extra checks.]

### Parked

[- T0xx: why it stopped, what it needs]

### Questions

[- Q1 (T0xx): the question; meanwhile: the option taken → answered YYYY-MM-DD: the answer, and where the spec has
it]

## converge

## code review

[How much it is needed (needed, worth it, not needed) and why, the user's answer, then the loop's lines.]
