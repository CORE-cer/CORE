# Query language

## `NOT` and atomic formulas

- The grammar says what may go inside `NOT`, in a rule of its own (`atomic_cel_formula`), so a formula that isn't
  atomic is a syntax error, not a check run after parsing. The paper defines the not-operator only over atomic
  formulas, and a second rule kept in step with the grammar is one more place to forget. An operator allowed inside
  `NOT` goes into that rule.
- An operator written both inside and outside `NOT` binds in the same order in both (`AS`, then `OR`, then `FILTER`),
  so a formula reads the same wherever it is written. `AND` between formulas exists only inside `NOT` (decision 0001)
  and binds between `AS` and `OR`, as conjunction usually binds tighter than disjunction.
- A variable may cross `NOT`'s boundary, and the query is accepted: a filter on a variable that binds no event holds,
  as the paper's filter does. Since `NOT` binds nothing, a filter outside it on a variable bound only inside never
  applies, and selecting that variable outputs it empty. Rejecting such queries goes beyond the paper (CORE-196).

## A formula's text

- A formula's text (`to_string`) keeps its grouping, with parentheses around an operand that binds looser than its
  operator: the catalog shows a query by this text, and reading it back must give the same query.
