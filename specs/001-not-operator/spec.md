# NOT captures exactly the events its atomic formula doesn't

**Branch**: `feature/001-not-operator`
**Base**: `main`
**Created**: 2026-12-06
**Status**: Built 2026-12-06
**Input**: Grilled with the user on 2026-12-06, from their request to formalize `NOT` after the paper and fix it,
and from the unmerged PR #180 (`fix/not-atomic-semantics`), specified with OpenSpec before litespec.

## Problem

`docs/papers/Operators_report.pdf`, Section 3, defines the not-operator `!α` over atomic formulas: at each position
of the stream where α captures nothing, `!α` captures that one event and binds it to no variable. CEQL's `NOT` gives
wrong results when its formula has more than one way to capture an event. Over `SELL MSFT 50`, `SELL INTL 500`,
`SELL INTL 50`, `BUY MSFT 500`, `NOT(SELL FILTER SELL[name='MSFT'] OR SELL[price > 100])` returns four complex
events, one per event (run on 2026-12-06), where the paper gives two: the formula captures the first two. Each branch
of the `OR` is negated on its own, so the query keeps every event that fails one branch instead of only those that
fail both. The same construction also turns a condition the formula requires to be false into "false" again rather than
"true"; nothing produces such a condition today, so it doesn't show yet.

`NOT` also accepts only an event type with filters, so it can't express the paper's atomic formulas, which also use
`AS`, `OR` and `AND`. The paper's NEXT and LAST operators are defined through the not-operator (roadmap), so `NOT`
has to be right first.

PR #180 fixed both, and its checks pass, but it was specified with OpenSpec, which litespec replaced. This spec takes
its decisions and its code as the starting point. The work touches the Query language and Evaluation areas; it stays
one spec because the grammar of `NOT` and the automaton it compiles to only make sense together, and a user notices
only the query language.

## Stories

Every check reads a stream `Stock` with the event types SELL and BUY, each with a `name` and a `price`; a check
that also names `News` reads a second stream with the event type POST, with the same attributes. Positions count from
0.

### US1. A query author gets from `NOT` exactly the events its formula doesn't capture

Someone writing a CEQL query with `NOT` gets the complex events the paper defines, whatever the atomic formula inside
it.

1. `NOT(SELL)` over `SELL MSFT 101`, `SELL MSFT 102`, `SELL INTL 80`, `BUY INTL 80`, `SELL AMZN 100`,
   `BUY AMZN 2000` (positions 0 to 5) returns two complex events, at positions 3 and 5, each binding no event (D1,
   D2).
2. `NOT(SELL FILTER SELL[name='MSFT'] OR SELL[price > 100])` over `SELL MSFT 50`, `SELL INTL 500`, `SELL INTL 50`,
   `BUY MSFT 500` returns complex events at positions 2 and 3 only (D1).
3. `NOT(SELL) : BUY : SELL` over `BUY MSFT 101`, `SELL INTL 1000`, `BUY AMZN 200`, `SELL AMZN 1000`,
   `BUY INTL 300`, `BUY MSFT 1000`, `SELL AMZN 30` returns one complex event, from position 4 to 6, binding only the
   BUY at 5 and the SELL at 6 (D2).
4. Every e2e query returns its expected results unchanged (D1).
5. `SELECT * FROM Stock, News WHERE NOT(SELL)` over `BUY`, `POST`, `SELL`, `POST` returns complex events at
   positions 0, 1 and 3 (D10).
6. `SELECT * FROM Stock WHERE NOT(SELL)` over the same events returns one complex event, at position 0 (D10).

### US2. A query author can write any atomic formula inside `NOT`

Someone writing a query can use `AS`, `OR`, `AND` and parentheses inside `NOT`, as in the paper's atomic formulas.

1. `BUY : NOT(SELL AS s FILTER s[name='MSFT'])` over `BUY MSFT 100`, `SELL MSFT 100`, `BUY INTL 100`,
   `SELL INTL 100` returns one complex event, from position 2 to 3, binding only the BUY at 2 (D2).
2. `NOT(BUY OR SELL FILTER SELL[price > 100])` over `BUY MSFT 50`, `SELL MSFT 500`, `SELL MSFT 50` returns one
   complex event, at position 2 (D3, D6).
3. `NOT((SELL FILTER SELL[price > 100]) AND (SELL FILTER SELL[name='MSFT']))` over `SELL MSFT 500`,
   `SELL MSFT 50`, `SELL INTL 500`, `BUY MSFT 500` returns complex events at positions 1, 2 and 3 (D4).
4. `NOT((SELL AS s) AND SELL)` over `SELL MSFT 500`, `BUY MSFT 500` returns complex events at positions 0 and 1 (D4).
5. `NOT(BUY OR SELL AND SELL)` over `BUY MSFT 50`, `SELL MSFT 50` returns no complex event (D3, D4).
6. `NOT(SELL AS s AND SELL)` over `SELL MSFT 500`, `BUY MSFT 500` returns complex events at positions 0 and 1 (D3,
   D4).
7. `NOT(Stock>SELL AND SELL)` over `SELL MSFT 500`, `BUY MSFT 500` returns complex events at positions 0 and 1 (D7).
8. `SELL AND BUY`, with `AND` outside `NOT`, is rejected with a syntax error (D4).
9. `BUY ; NOT(SELL AS s) FILTER s[price > 100]` over `BUY MSFT 100`, `SELL INTL 50`, `BUY INTL 100` returns one
   complex event, from position 0 to 2, binding only the BUY at 0 (D6).
10. `SELECT s FROM Stock WHERE BUY ; NOT(SELL AS s)` over `BUY MSFT 100`, `BUY INTL 100` is accepted and returns one
    complex event, from position 0 to 1, binding no event (D2, D6).
11. `BUY AS b ; NOT(SELL FILTER b[price > 100])` over `BUY MSFT 50`, `SELL MSFT 50`, `BUY INTL 50` returns one
    complex event, from position 0 to 2, binding only the event at 0 (D6).

### US3. A query whose formula inside `NOT` isn't atomic is rejected

Someone who puts a formula that captures more than one event, or another `NOT`, inside `NOT` gets the parser's syntax
error instead of a query (D5).

1. `NOT(BUY : SELL)` is rejected with a syntax error (D5).
2. `NOT(BUY+)` is rejected with a syntax error (D5).
3. `NOT(NOT(SELL))` is rejected with a syntax error (D5).

## Decisions

- **D1. `NOT(α)` captures, at each position of the stream, that position's event exactly when α captures no complex
  event there, as the not-operator of `docs/papers/Operators_report.pdf`, Section 3.** The papers are the source of
  CEQL's semantics (constitution IV). This changes what some queries return: `NOT` over an `OR` returns fewer complex
  events, and that is the fix. No e2e query uses `NOT`, so no expected result changes.
- **D2. The event `NOT` reads is bound to no variable, not even the event types and `AS` variables written inside
  it, but it counts toward the complex event's interval.** This is the empty valuation of the paper's definition.
- **D3. Inside `NOT`, `AS` binds tightest, then `AND`, then `OR`, then `FILTER`.** `AS`, `OR` and `FILTER` keep the
  order they have in formulas outside `NOT`, so a formula reads the same inside and out; `AND`, which exists only
  inside `NOT`, sits between `AS` and `OR`, as conjunction usually binds tighter than disjunction. PR #180 chose it.
- **D4. `AND` joins formulas only inside `NOT`, and both sides must capture the same event with the same variables
  bound.** Follows decision 0001. `AND` between filters and inside predicates is unchanged.
- **D5. Sequencing (`;`, `:`), iteration (`+`, `:+`), another `NOT` and projection are rejected inside `NOT`.** The
  first two capture more than one event, which the not-operator isn't defined for; the paper's atomic grammar has no
  not-operator; CEQL has no projection syntax, and projection doesn't change which positions a formula captures. A
  nested `NOT` could be built, but following the paper was chosen.
- **D6. A filter on a variable that binds no event holds, so queries where a variable crosses `NOT`'s boundary are
  accepted.** The paper's filter holds when the variable binds nothing. So a filter outside `NOT` on a variable bound
  only inside it holds for every event, since `NOT` binds nothing (D2); a filter inside `NOT` on a variable bound
  outside it holds too, since inside `NOT` that variable binds nothing; a branch of an `OR` that doesn't bind the
  filtered variable passes its filter; and selecting a variable bound only inside `NOT` outputs it empty. Rejecting
  these would catch likely mistakes, but goes beyond the paper; it is a roadmap item.
- **D7. An event type written with its stream (`Stock>SELL`) binds one more variable than the same event type
  without it, so the two sides of an `AND` never agree.** It is decision 0001's strict `AND` applied as it stands;
  whether users expect them to agree is a roadmap item, since changing it means changing how such event types are
  bound everywhere.
- **D8. The build starts from PR #180's code and tests, without its OpenSpec setup.** Its construction already
  negates the `OR` of all ways α captures an event, using the value each condition must have, and its checks pass.
  PR #180 is closed, pointing here, when this spec's pull request opens, and its branch is deleted once that one
  merges, since the build reads it until then.
- **D9. What only the old `NOT` needed goes: the commented-out test ideas and leftover comments about `NOT`, and the
  names that say `NOT` takes an event type or negates the expected bits.** They describe the construction this spec
  replaces, and would mislead the next reader.
- **D10. `NOT` reads the events of every stream the query reads (`FROM`), and only those.** The paper has one
  stream; for a query it is the sequence of events of its streams, in the order its quarantine passes them on
  (`FIXED_TIME` and `BOUNDED_TIME` evaluate events in order of time, `DIRECT` as they arrive). It is what `NOT` does
  today.
- **D11. A formula of any size is accepted inside `NOT`, and the cost per event stays within constitution II.** The
  automaton of `NOT(α)` grows with α, about multiplying the conditions of its `OR` branches, but it is built once per
  query: the work per event still doesn't grow with the number of partial matches. A size limit would guard against
  a formula nobody writes. The build benchmarks against `main`, as constitution II asks.

## How we'll judge it

The NEXT and LAST spec builds on `NOT` as it is, without changing it. A query with `NOT` over an `OR` returns the
events a reader of the paper expects, and no one reports `NOT` capturing an event its formula captures.

## Out of scope

- The NEXT and LAST operators: the roadmap's Next.
- Whether `Stock>SELL AND SELL` should capture the SELL events of `Stock`: the roadmap's Later.
- Rejecting queries where a variable crosses `NOT`'s boundary (D6): the roadmap's Later.
- An error that says why the formula inside `NOT` isn't atomic, instead of the generic syntax error: the roadmap's
  Later.
- `AND` between formulas outside `NOT`, and projection inside `NOT`: never in this spec (D4, D5).
- Deleting the 2024 NOT branches on GitHub (`feat/NOT-(new_grammar)`, `feat/NOT-(new)`, `NOT-(T-filter(P)-AS-X)`,
  `feat/unless-operator`): by hand, once the user confirms nothing in them is wanted.
