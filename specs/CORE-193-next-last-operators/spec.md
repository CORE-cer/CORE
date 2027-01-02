# NEXT and LAST find the first and the last event an atomic formula captures

**Branch**: `feature/CORE-193-next-last-operators`
**Base**: `main`
**Card**: CORE-193
**Created**: 2026-12-19
**Status**: Built 2027-01-02
**Input**: Grilled with the user on 2026-12-18 and 2026-12-19, from the card CORE-193, "The NEXT and LAST
operators".

## Problem

`docs/papers/Operators_report.pdf`, Section 3, defines two operators on an atomic formula α through the not-operator:
`NEXT(α) ≡ ((!α)⊕ : α) OR α`, the first time α holds, and `LAST(α) ≡ (α : (!α)⊕) OR α`, the last. CEQL doesn't
accept either: `SELECT * FROM Stock WHERE BUY : NEXT(SELL)` fails with "Syntax error: NEXT" (run on 2026-12-19).

An author can already write the expansion by hand, since CEQL has `NOT`, `:+`, `:` and `OR`, and CORE returns what
the paper defines for it (run on 2026-12-19): `BUY : ((NOT(SELL):+ : SELL) OR SELL)` pairs each BUY with the first
SELL after it. Written out, α appears three times and the intent is lost.

The card left one question open: `NEXT` and `LAST` are already selection strategies (`SELECT NEXT …`). The grammar
tells the two apart by position (D3). The work is the Query language: each operator compiles to constructions CORE
already has, with one gap filled where evaluation builds an automaton (D5).

## Stories

Every check reads a stream `Stock` with the event types SELL and BUY, each with a `name` and a `price`. Positions
count from 0.

### US1. A query author can ask for the first event a formula captures

Someone writing a CEQL query writes `NEXT(α)` and gets the complex events the paper defines.

1. `BUY : NEXT(SELL)` over `BUY MSFT 100`, `BUY INTL 50`, `SELL INTL 60`, `SELL MSFT 70` returns two complex
   events, from position 0 to 2 and from 1 to 2, binding the BUY at 0 and at 1, each with the SELL at 2; the SELL at
   3 is in none (D1).
2. `BUY : NEXT(SELL FILTER SELL[price > 65])` over `BUY MSFT 100`, `SELL INTL 60`, `SELL MSFT 70` returns one complex
   event, from position 0 to 2, binding the BUY at 0 and the SELL at 2 (D1).
3. `BUY ; NEXT(SELL)` over `BUY MSFT 100`, `BUY INTL 50`, `SELL INTL 60` returns the same two complex events as
   `BUY ; SELL` (D1).
4. `NEXT(SELL)` over `BUY MSFT 100`, `SELL INTL 60`, `SELL MSFT 70` returns three complex events: from position 0 to
   1 and from 1 to 1, both binding the SELL at 1, and from 2 to 2, binding the SELL at 2 (D1).
5. `SELECT s FROM Stock WHERE BUY : NEXT(SELL AS s)` over `BUY MSFT 100`, `SELL INTL 60` returns one complex event
   whose `s` is the SELL at 1 (D1, D2).
6. `SELECT NEXT * FROM Stock WHERE BUY : NEXT(SELL)` is accepted: the first `NEXT` is the selection strategy, the
   second the operator (D3).
7. Listing the queries of an online server shows the formula of `BUY : NEXT(SELL)` with `NEXT` around `SELL`, not
   its expansion (D4).
8. A query whose `WHERE` is the formula as listed returns the same complex events as `BUY : NEXT(SELL)` over US1.1's
   events (D4).
9. `SELECT x FROM Stock WHERE BUY : NEXT(SELL) AS x` over `BUY MSFT 100`, `SELL INTL 60` returns one complex event
   whose `x` is the SELL at 1 only (D6).
10. `BUY : NEXT(SELL) FILTER SELL[price > 65]` over `BUY MSFT 100`, `SELL INTL 60`, `SELL MSFT 70` returns no complex
    event: the filter applies after `NEXT` found the SELL at 1 (D1, D6).
11. Every e2e query returns its expected results unchanged (D5).
12. `NEXT((SELL AS s) AND SELL)` over `SELL MSFT 50`, `BUY MSFT 60` is accepted and returns no complex event: its
    atomic formula captures no event (D1, D2, D5).
13. `NEXT((SELL AS s) AND SELL) OR BUY` over the same events returns one complex event, from position 1 to 1, binding
    the BUY at 1 (D1, D5).

### US2. A query author can ask for the last event a formula captures

Someone writing a query writes `LAST(α)` and gets the mirror of `NEXT`.

1. `LAST(SELL) : BUY` over `SELL MSFT 50`, `SELL INTL 60`, `BUY MSFT 100` returns one complex event, from position 1
   to 2, binding the SELL at 1 and the BUY at 2 (D1).
2. `LAST(SELL) : BUY` over `SELL MSFT 50`, `BUY INTL 60`, `BUY MSFT 100` returns two complex events, from position 0
   to 1 and from 0 to 2, both binding the SELL at 0, with the BUY at 1 and the BUY at 2 (D1).
3. `LAST(SELL) ; BUY` over `SELL MSFT 50`, `SELL INTL 60`, `BUY MSFT 100` returns the same two complex events as
   `SELL ; BUY` (D1).
4. `LAST(SELL)` over `SELL MSFT 50`, `SELL INTL 60`, `BUY MSFT 100` returns three complex events: from position 0 to
   0, binding the SELL at 0, and from 1 to 1 and from 1 to 2, both binding the SELL at 1 (D1).
5. `SELECT LAST * FROM Stock WHERE LAST(SELL) : BUY` is accepted (D3).
6. Listing the queries of an online server shows the formula of `LAST(SELL) : BUY` with `LAST` around `SELL`, not
   its expansion (D4).
7. A query whose `WHERE` is the formula as listed returns the same complex events as `LAST(SELL) : BUY` over US2.1's
   events (D4).
8. `LAST((SELL AS s) AND SELL)` over `SELL MSFT 50`, `BUY MSFT 60` is accepted and returns no complex event (D1, D2,
   D5).
9. `LAST((SELL AS s) AND SELL) OR BUY` over the same events returns one complex event, from position 1 to 1, binding
   the BUY at 1 (D1, D5).

### US3. A query with a formula `NEXT` or `LAST` doesn't accept is rejected

Someone who puts inside `NEXT` or `LAST` a formula that isn't atomic gets the parser's syntax error instead of a
query (D2).

1. `NEXT(SELL ; BUY)` and `LAST(SELL : BUY)` are rejected with a syntax error (D2).
2. `NEXT(SELL+)` and `LAST(SELL:+)` are rejected with a syntax error (D2).
3. `NEXT(NOT(SELL))`, `NEXT(NEXT(SELL))` and `LAST(NEXT(SELL))` are rejected with a syntax error (D2).
4. `NOT(NEXT(SELL))` and `NOT(LAST(SELL))` are rejected with a syntax error (D2).
5. `NEXT((SELL AS s FILTER s[price > 65]) OR BUY)` over `SELL INTL 60`, `BUY MSFT 70` returns two complex events,
   from position 0 to 1 and from 1 to 1, both binding the BUY at 1 (D2).
6. `LAST((SELL FILTER SELL[price > 50]) AND (SELL FILTER SELL[name = 'MSFT']))` over `SELL MSFT 60`,
   `SELL INTL 70` returns two complex events, from position 0 to 0 and from 0 to 1, both binding the SELL at 0 (D2).
7. `NEXT(((SELL AS x) AS y) AND ((SELL AS y) AS x))`, and the same with `LAST`, over `SELL MSFT 50` returns one complex
   event, from position 0 to 0, with the SELL bound to `SELL`, `x` and `y` (D2).

## Decisions

- **D1. `NEXT(α)` and `LAST(α)` mean exactly the paper's expansions.** Constitution IV. Two consequences follow, and
  are kept: after `;`, `NEXT(α)` captures the same events as α, so "the first one after" needs `:`
  (`BUY : NEXT(SELL)`), and `LAST(α)` before `;` likewise; on its own, `NEXT(α)` reports one complex event per
  possible start of its run of events α doesn't capture, all binding the same event. The glossary says both. Given
  up: rejecting or warning about `NEXT` after `;`, which goes beyond the paper and would need a decision record.
- **D2. Only atomic formulas go inside `NEXT` and `LAST`, through the same grammar rule as `NOT`.** The paper defines
  them only over atomic formulas, and the Query language rules say what goes inside `NOT` is said by the grammar, so a
  formula that isn't atomic is a syntax error, not a check after parsing. `NEXT` and `LAST` capture more than one
  event, so they aren't atomic: they go neither inside `NOT` nor inside each other. `AND` inside them is the `AND` of
  decision 0001, with its strict meaning, as that record asks of a change that adds `AND` outside `NOT`; the Query
  language rule that says "only inside `NOT`" is updated at close. `AND` compares which variables bind the event, not
  how many times each does, which differs from the paper (decision 0002; CORE-238).
- **D3. The operators keep the paper's names, though the selection strategies use the same words.** A selection
  strategy only comes right after `SELECT`, and an event or stream name can't be a keyword, so a `NEXT` or `LAST`
  inside `WHERE` can only be the operator. The grammar tells them apart with no new keyword and no lookahead. Given up: one meaning per
  word; the glossary marks each operator as not its strategy. No decision record: nothing technical is given up.
- **D4. A query's text shows `NEXT(α)` and `LAST(α)` as written: the operator around α's own text.** The catalog
  shows a query by its text, and reading it back must give the same query (Query language rules, A formula's text);
  the expansion would show a formula the author didn't write. This spec promises only the operator's part: α's text
  is what CORE already prints for it, and that printing loses quotes around strings, parentheses around an `OR`
  under `AS` or around filters joined by `OR` and `AND`, and writes `Stock->SELL` for `Stock>SELL`, for every query
  today. Those gaps stay CORE-233's, so the read-back checks use an α CORE prints correctly. Given up: listings of
  `NEXT` and `LAST` around such an α read back wrong until CORE-233 is fixed.
- **D5. Each operator compiles to the automaton of its expansion, built from constructions CORE already has.**
  `NOT`, contiguous iteration, contiguous sequencing and `OR` already give the paper's results for the expansion.
  One gap is filled: an α that captures no event (a strict `AND` whose sides bind different variables, decision
  0001) leaves an automaton with no states, which only `NOT` guards against; under `NEXT` or `LAST` it would stop
  the query from being built, so turning a query into its automaton accepts one that captures nothing. That happens once,
  when the query is compiled, so the per-event cost is unchanged (constitution II), and it is benchmarked against
  `main` as constitution II asks of any change to evaluation. Given up: a construction of its own, which nothing
  measured asks for.

- **D6. `NEXT(α)` and `LAST(α)` are formulas, and go wherever a formula goes, except inside an atomic formula.**
  They are operands of `:`, `;`, `+`, `:+`, `OR`, `AS` and `FILTER` like any formula, with no binding order of
  their own, since their parentheses delimit them. A filter written after `NEXT(α)` applies to the event `NEXT`
  found, not to which event it finds: to choose among the events, the filter goes inside (`NEXT(SELL FILTER …)`).

## How we'll judge it

A query that writes the expansion by hand returns the same complex events once rewritten with `NEXT` or `LAST`, and
the e2e expected results stay unchanged.

## Out of scope

- The `NEXT` and `LAST` selection strategies (`SELECT NEXT …`), parsed and ignored today: CORE-205.
- Rejecting or warning about `NEXT` after `;`: never, unless a decision record replaces D1.
- A CEQL reference for users: not planned; CORE has none today (`docs/users/` covers installation and examples), and
  the glossary holds the operators' meaning.
- `AND` between formulas outside `NOT`, `NEXT` and `LAST`: CORE-194.
- Printing a formula so that it always reads back the same (string quotes, parentheses under `AS` and between
  filters, `Stock>SELL`): CORE-233 (D4).
