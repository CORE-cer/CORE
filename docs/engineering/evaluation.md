# Evaluation

## `NOT`

- `NOT` is compiled from the automaton of its whole formula: every condition under which the formula captures an
  event goes into one disjunction, and that disjunction is negated (`CEA::NotAtomic`). Never negate each branch on its
  own: an event that fails one branch of an `OR` can still pass another, and per-branch negation kept it.
- A condition the formula requires to be false is negated to true, so a construction under `NOT` carries the value
  each condition must have, not only which conditions it reads.
- The automaton under `NOT` must read exactly one event; `NotAtomic` throws when it doesn't, a guard behind the
  grammar.

## Operators defined by an expansion

- An operator the paper defines by an expansion (`NEXT`, `LAST`) compiles to the automaton of that expansion, from the
  constructions CORE already has, so its meaning is the paper's by construction. One of its own needs a measurement
  that asks for it.
- A formula may capture nothing (an `AND` whose sides bind different variables, decision 0001): its query is accepted
  and returns no complex event. `CEA`'s constructor accepts the automaton left with no states, for whatever
  construction emptied it, so a query is never refused for capturing nothing.

## Constructions that grow with the query

- A construction whose automaton grows with the formula (the product of `AND`, the negation of `NOT`, the copies of
  α in `NEXT(α)` and `LAST(α)`) runs once, when the query is compiled. It stays within constitution II because nothing
  it adds grows with the number of partial matches, so no size limit is put on the formula.
- A product keeps only the state pairs a run can reach, so a chain of them grows with what its operands reach
  together, not with every pair.
- A construction that would run per event, such as `AND` between formulas outside an atomic formula, is benchmarked
  against `main` before it is accepted (CORE-194).
