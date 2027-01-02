# `AND` compares which variables bind an event, not how many times

In `docs/papers/Operators_report.pdf`, Section 2, Figure 1, a complex event gives each variable a bag of events: `AS`
adds to its variable the events of every variable before it, so `(SELL AS x) AS y` binds the event once to `x` and twice
to `y`, and `AND` keeps only the complex events equal on both sides, those counts included. CORE marks an event with the
set of variables that bind it, in its automata and in its output, so the counts don't exist to be compared. We accept
the difference (constitution IV): `AND`, inside `NOT`, `NEXT` and `LAST`, captures an event when both sides capture it
with the same set of variables. The two meanings differ only when the sides bind the same variables a different number
of times, as in `((SELL AS x) AS y) AND ((SELL AS y) AS x)`: the paper captures no event, CORE captures each SELL, `NOT`
of it doesn't, and `NEXT` and `LAST` of it find it. Keeping the counts would change the markings of every automaton and
the output of any query that nests `AS`, for formulas few would write. Given up: the paper's exact result for those
formulas, until CORE-238 follows it. The rest of decision 0001 stands: sides that bind different variables still share
nothing.
