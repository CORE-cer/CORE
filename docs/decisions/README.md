# Decisions

The decisions a future reader would otherwise undo: each is hard to reverse, surprising without its context, and the
result of a real trade-off. Anything that fails one of the three doesn't get a record. `/1-grill` offers one when a
decision passes the bar, and it is written only once the user approves; a spec then names it ("follows decision
0007") instead of repeating it.

**Format**: `NNNN-slug.md`, numbered one more than the highest here, from `0001`. A title that states the decision,
then one paragraph: the context, what was decided, and why, with what was given up.

**A record's text never changes.** To change a decision, write a new record whose first line is `Replaces 0007.`, and
add one line on top of the old one: `Replaced by 0012.` Nothing else in the old record is touched.

<!-- Format adapted from Matt Pocock's domain-modeling ADR format (MIT; see NOTICE.md). -->
