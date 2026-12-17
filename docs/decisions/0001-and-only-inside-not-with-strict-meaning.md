# `AND` joins formulas only inside `NOT`, with the paper's strict meaning

CEQL has `AND` between filters (`SELL FILTER SELL[price > 100] AND SELL[name = 'MSFT']`) and inside predicates, but
the not-operator of `docs/papers/Operators_report.pdf`, Section 3, is defined over atomic formulas that also join whole
formulas with `AND`, whose meaning (Section 2, Figure 1) is the intersection of complex events: both sides must capture
the same event with the same variables bound. We accept that `AND` inside `NOT` only, and keep its strict meaning, so
that `NOT` follows the paper (constitution IV). The cost is a surprise users can hit: sides that bind different
variables share nothing, so `(SELL AS s) AND SELL` captures no event and `NOT` of it captures every event, as does
`Stock>SELL AND SELL`, since a stream-qualified event binds one more variable (roadmap). A later change that adds
`AND` outside `NOT` should keep this meaning, or replace this record.
