# Product

The product and design context for CORE: who it is for, what it is, how it speaks. It states what is true now
and links to the files that own everything else instead of restating them: the rules in the principles, the words in the
glossary, lasting decisions in the decision records, why each feature is the way it is in `specs/`, and what comes next
in the roadmap, when the project keeps one. Update this file only when one of the facts below changes. Measurements,
counts and probe results are not product context: they go in the spec's plan, or in the roadmap item (or card) they
move.

## Platform

A C++ engine, run in process (offline) or as a server that clients and streamers connect to over ZMQ (online), with
Python bindings (`pycer`, on PyPI) for both.

## Users

- The CER research group behind CORE's papers: they add operators and semantics, and benchmark CORE against other
  complex event recognition systems.
- Developers who run CEQL queries over their own streams, from C++ or from Python, offline over recorded data or
  online over live streams.

## Product Purpose

CORE evaluates complex event queries over large data streams in real time. A user declares their streams, writes a
CEQL query, and receives each complex event as soon as the events that form it have arrived, with a cost per event
that doesn't grow with the query's size or its time window. It is the reference implementation of the CORE papers.

## What It Is Not

- [Not yet answered: what CORE deliberately doesn't do, one line each, e.g. storage of streams, a general stream
  processor, a SQL engine.]

## Brand Commitments

None.

## Product Principles

- [Not yet answered: what CORE favours when two good things conflict, e.g. correctness against the papers over speed.]
