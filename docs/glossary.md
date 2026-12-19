# Glossary

CORE's words, for specs, code and the interface. A spec, a plan or a skill uses these words without defining
them again; a word the work needs and this file doesn't have is added here as it is settled (`/1-grill`). Each term is
what it **is**, in one or two sentences; _Avoid_ lists the words not to use for it.

## Areas

What a person would name when asked what changed. Work crosses areas when a person would notice it change in more
than one; shared code changed only to serve one area doesn't count. `/7-close` adds or renames an area when a feature
changes them.

- **Query language**: CEQL, what a query can say and how it is parsed, its grammar and its errors.
- **Evaluation**: how a query is turned into automata and run over the events, and how its complex events are
  enumerated.
- **Streams and events**: stream declarations, event types and their attributes, and the streamer that sends them.
- **Time and ordering**: time windows (`WITHIN`), quarantine and its policies, and events that arrive out of order.
- **Server and client**: online mode: the server, the client, ZMQ transport and serialization.
- **Python bindings**: `pycer`, the Python package that runs CORE offline or online.

## Words

- **CEQL**: CORE's query language, in which a query selects complex events from streams (`SELECT … FROM … WHERE …`).
  _Avoid_: SQL.
- **Event**: one record of a stream, of one declared event type, with typed attributes (`int`, `double`, `string`,
  `boolean`, and `primary_time` for the attribute that holds the event's time).
  _Avoid_: tuple, row, message.
- **Stream**: a named sequence of events, declared with `CREATE STREAM` and the event types it carries.
- **Stream declaration**: the `CREATE STREAM` statement that names a stream, its event types and their attributes.
- **Option declaration**: a statement that sets how streams are handled, such as their quarantine policy.
- **Query**: one CEQL statement registered with the engine, which reports its complex events as events arrive.
- **Complex event**: one result of a query: the events that together match it. _Avoid_: match, result (alone).
- **Selection strategy**: which of the matching complex events a query reports (`ALL`, `ANY`, `NEXT`, `LAST`, `MAX`,
  `STRICT`).
- **Atomic formula**: a formula that captures a single event: an event type, optionally `Stream>Event`, combined with
  `AS`, `FILTER`, `OR`, `AND` and parentheses. The only formulas `NOT`, `NEXT` and `LAST` accept (Operators report,
  Section 3).
- **NOT**: `NOT(α)` captures each event that its atomic formula α doesn't capture, and binds it to no variable: the
  event counts toward the complex event's interval but never appears in it. _Avoid_: negation (alone), unless.
- **NEXT operator**: `NEXT(α)` captures an event its atomic formula α captures, together with any run of events
  right before it that α doesn't capture: `((NOT α):+ : α) OR α` (Operators report, Section 3). After `:` it finds
  the first such event (`BUY : NEXT(SELL)`); after `;` it captures the same events as α. On its own it gives one
  complex event per possible start of that run, all binding the same event. Not the `NEXT` selection strategy,
  which comes right after `SELECT`.
- **LAST operator**: `LAST(α)`, the mirror of the NEXT operator: an event α captures, together with any run of
  events right after it that α doesn't capture, `(α : (NOT α):+) OR α`. Before `:` it finds the last such event
  (`LAST(SELL) : BUY`); before `;` it captures the same events as α. On its own it gives one complex event per
  possible end of that run, all binding the same event. Not the `LAST` selection strategy.
- **Time window**: how far apart the events of one complex event may be (`WITHIN`): in time, in number of events
  (`WITHIN 1000 EVENTS`), or in an attribute's values.
- **Quarantine**: how a stream's events are held before evaluation so that events arriving out of order are
  evaluated in order; its policy is `FIXED_TIME`, `BOUNDED_TIME` or `DIRECT`.
- **CEA**: a complex event automaton, the automaton a query compiles to; logical, then determinized for evaluation.
- **Enumeration**: producing the complex events from the evaluator's compact representation of partial matches.
- **Offline mode**: the engine run in process over a whole stream at once (`PyOfflineServer`, the e2e tests).
- **Online mode**: the engine run as a server that clients send events to and receive complex events from, over ZMQ.
- **Expected results**: the committed output of each query over each dataset, which the e2e tests compare with
  byte for byte.
