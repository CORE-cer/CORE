# CORE's principles

The lasting rules of CORE: its constitution. Code and other documents cite a principle as "constitution I",
"constitution II"…, with the numbers below; they mean these. A feature's decisions live in its spec, lasting decisions
in the decision records, engineering rules and procedures in the agent instructions and the engineering files. A rule
belongs here only if it should outlive the features that first needed it.

## Core Principles

### I. Exact, reproducible output

- For the same stream declarations, option declarations, query and stream, the offline engine MUST produce the same
  output on every run, on every supported compiler and build type.
- Work in progress: this does not yet hold under a quarantine policy that reads the clock (`FIXED_TIME`,
  `BOUNDED_TIME`). Those policies decide with the wall-clock time at which each event is processed, so the output can
  differ between runs even for the same arrival spacing. The e2e tests replay the spacing, which makes a difference
  unlikely, not impossible. Until the engine handles these policies deterministically, a difference in their output
  is investigated, not assumed to be a regression.
- A change to any expected result (`src/targets/experiments/*/expected_results.tar.xz`) MUST say, in its spec or
  commit, why the new output is the correct one, not only that it is the output the code now gives.

Rationale: the e2e tests compare the engine's output byte for byte, and they are how CORE knows its semantics still
hold. Output that varies between runs can't be tested, and expected results rewritten to match the code make the tests
prove nothing.

### II. Per-event cost stays bounded

- Evaluation MUST keep its update per input event independent of the number of partial matches, as the CORE paper's
  algorithm does (constant time per event, with the query fixed).
- A change that may affect the evaluation hot path (`src/core_server/internal/evaluation/`) MUST be benchmarked
  against `main` (`tests/benchmark/`), with the results in its plan or merge request.

Rationale: stable performance regardless of query and time window size is what CORE is for, and what its papers
claim. A regression here is invisible to the tests and only shows up in the benchmarks.

### III. Memory and thread safe

- The engine MUST pass the address and thread sanitizers, in unit and e2e tests, and valgrind, in unit tests.
- A new suppression (`asan_suppressions.txt`, `lsan_suppressions.txt`, `tsan_suppressions.txt`,
  `valgrind_suppressions.txt`) MUST name the third-party cause and why the report is not CORE's.

Rationale: CORE runs concurrently over long-lived streams, from C++ and from Python. A data race or a use-after-free
shows up rarely and far from its cause; the sanitizers are the only reliable way to catch it.

### IV. Semantics follow the papers

- The semantics of CEQL and its operators MUST match the published papers in `docs/papers/`.
- A deliberate deviation MUST be recorded in a decision record that names the paper, its section, and why CORE differs.

Rationale: CORE is the implementation of a body of research. Users and later papers rely on it meaning what the
papers say; an undocumented difference is a bug for them, whatever the code intended.

## Technology and Platform Constraints

- C++20, built with CMake and Ninja; dependencies through vcpkg (`vcpkg.json`, which pins them). Clang is the main
  compiler; GCC is also built and tested in CI.
- The parsers are generated with ANTLR 4 from the `.g4` grammars, and the generated code is committed.
- The Python bindings (`pycer`) are built with nanobind and scikit-build-core (`pyproject.toml`).
- clang-format and clang-tidy run at the versions CI installs (`.github/workflows/checks.yaml`).

## Development Workflow

- Work follows litespec (the `litespec` plugin; its flow is the plugin's `methodology/README.md`), with this
  repository's settings in `.litespec/config.toml` and `.litespec/rules.md`.

## Governance

- These principles take precedence over the other project documents where they conflict. They hold lasting rules
  only: a rule that describes one feature's mechanics belongs in that feature's spec.
- Anyone who can edit this repository may change them, through a commit that changes this file and says why. The
  history is git; there are no versions.
- A feature that conflicts with a principle proposes the simplest design and the amendment it needs, rather than
  machinery built to stay within the principle's strictest reading.
