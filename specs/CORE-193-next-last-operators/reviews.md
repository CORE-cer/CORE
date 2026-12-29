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

[- YYYY-MM-DD T0xx [ask|note]: the choice, instead of the alternative turned down — why — cost if wrong → confirmed
YYYY-MM-DD, or overruled YYYY-MM-DD: what instead (`ask` only)]

### Demos

[- US1 (YYYY-MM-DD): the command or address tried → what it showed, in one line; never the raw output]

### Checks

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
