# Query language

## `NOT`, `NEXT`, `LAST` and atomic formulas

- The grammar says what may go inside `NOT`, `NEXT` and `LAST`, in one rule of its own (`atomic_cel_formula`), so a
  formula that isn't atomic is a syntax error, not a check run after parsing. The paper defines these operators only
  over atomic formulas, and a second rule kept in step with the grammar is one more place to forget. An operator
  allowed inside them goes into that rule; `NEXT` and `LAST` don't, since they can capture more than one event.
- An operator written both inside and outside an atomic formula binds in the same order in both (`AS`, then `OR`, then
  `FILTER`), so a formula reads the same wherever it is written. `AND` between formulas exists only inside an atomic
  formula (decisions 0001 and 0002) and binds between `AS` and `OR`, as conjunction usually binds tighter than
  disjunction.
- `NEXT` and `LAST` keep the paper's names though selection strategies use the same words: a strategy comes only right
  after `SELECT`, and no event or stream can be named by a keyword, so the position tells them apart. Neither needs a
  keyword of its own.
- A variable may cross `NOT`'s boundary, and the query is accepted: a filter on a variable that binds no event holds,
  as the paper's filter does. Since `NOT` binds nothing, a filter outside it on a variable bound only inside never
  applies, and selecting that variable outputs it empty. Rejecting such queries goes beyond the paper (CORE-196).

## A formula's text

- A formula's text (`to_string`) keeps its grouping, with parentheses around an operand that binds looser than its
  operator: the catalog shows a query by this text, and reading it back must give the same query.
- An operator the paper defines by an expansion (`NEXT`, `LAST`) is kept in the formula and in its text as the author
  wrote it, and expanded only when the formula becomes an automaton: an expanded text would show a query nobody wrote.
