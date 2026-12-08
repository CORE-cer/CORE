# Roadmap

What comes next for CORE, and nothing else: what is built is in the code and the engineering files, the rules
in the principles, each feature's decisions in its spec. An item here is an intention, not a decision; it becomes one
when it gets a spec. Remove an item when its spec is built.

## In progress

Nothing.

## Next

1. **Make litespec public, and stop copying its scripts**: litespec (github.com/nicobuzeta/litespec) is private, so
   teammates can't install the plugin and this repository's pipeline can't clone it; its pipeline scripts are copied
   in `.github/litespec/` meanwhile. Once public, delete that folder and have `.github/workflows/litespec.yaml` clone
   litespec at the settings' version (`.github/litespec/README.md`).
2. **Run the e2e tests in parallel**: the 125 offline e2e tests run one at a time (about 10 minutes). Running them
   with pytest-xdist needs pycer's servers to stop sharing ports across processes (`PyOfflineServer`'s `next_port`
   starts at 6000 in every process, in `src/pybind/python_binding.cpp`; the online runner's at 10000), the archive
   fixture in `tests/e2e/conftest.py` to unpack and clean up once rather than per worker, then a jobs variable on
   `make e2e`.
3. **litespec's settings for the monorepo**: when #182 (`chore/monorepo`) merges, add the frontend's and backend's
   sides to `.claude/litespec.toml` (their commands and folders) and decide whether the frontend gets screen checks.
4. **pycer wheels for every supported Python**: `pyproject.toml` says Python 3.10 or newer, but
   `.github/workflows/pypi-publish.yaml` builds only a CPython 3.13 wheel and uploads no source package, so
   `pip install pycer` fails on 3.10 to 3.12. Build wheels for each version it supports, or raise `requires-python`.
   Upgrade cibuildwheel (pinned at v3.3.1; v4 adds a wheel audit step) in the same change, with a test release first:
   the workflow only runs on a release, so a pull request can't try it.
5. **Require the benchmarks in CI**: `run-benchmarks-release` runs on every pull request but isn't required to merge,
   and reports numbers without comparing them with `main`. Decide what regression fails it (constitution II).
6. **Online e2e tests in CI without a sanitizer**: CI runs online mode only under the sanitizers, and only for the
   bluesky datasets; add a full online run to the `build-pycer` job.
7. **The NEXT and LAST operators**: `docs/papers/Operators_report.pdf`, Section 3, defines `NEXT(α)` and `LAST(α)`
   on atomic formulas through `NOT`, so they build on `NOT`. Open question: both names are already selection
   strategies (`SELECT NEXT …`, `SELECT LAST …`); the operators need other names, or the grammar must tell them apart.

## Later (not ordered)

- **`AND` between formulas outside `NOT`**: `AND` is accepted only inside `NOT` (decision 0001), though its
  construction (`CEA::Intersection`) works on any two formulas; outside, it is a grammar alternative in `cel_formula`
  and its visit. What it needs first: a benchmark, since outside `NOT` the product automaton is what runs per event
  and its states multiply (constitution II); checks with `;`, `+`, `:+`, time windows and the selection strategies;
  and whether the strict meaning (both sides bind the same variables) still fits, since `(BUY ; SELL AS s) AND
  (BUY ; SELL)` would capture nothing.
- **`AND` of a stream-qualified event and an unqualified one**: inside `NOT`, `Stock>SELL AND SELL` captures nothing,
  because `Stock>SELL` binds one more variable than `SELL`, so `NOT(Stock>SELL AND SELL)` captures every event. It
  follows the paper's strict `AND`; check whether users expect the two sides to agree, which would mean changing how
  stream-qualified events are bound.
- **Reject queries where a variable crosses `NOT`'s boundary**: `NOT` binds nothing, and the paper reads a filter on
  a variable that binds nothing as true. So in `BUY ; NOT(SELL AS s) FILTER s[price > 100]` the filter never applies;
  in `BUY AS b ; NOT(SELL FILTER b[price > 100])` the inner filter doesn't compare against the outer `b`; and
  `SELECT s … WHERE BUY ; NOT(SELL AS s)` always outputs `s` empty. An error would catch these likely mistakes, at the
  cost of going beyond the paper.
- **An `AS` variable holds only its own operand's events**: when the parser checks a filter's attributes, the
  variable of `AS` is given every event read since the last `AS`, not only those of its operand, so in `BUY ; SELL AS
  s` (and `NOT(BUY OR SELL AS s …)`) `s` holds `BUY` as well, and a filter on `s` naming an attribute only `BUY` has
  passes the check (`WhereVisitor`'s `visitAs_cel_formula` and `visitAtomic_cel_formula_as`). An enclosing `AS`, as
  in `(BUY ; SELL AS s) AS t`, gets nothing from inside. Fixing it rejects such queries, which parse today.
- **Say why the formula inside `NOT` isn't atomic**: `NOT(BUY : SELL)`, `NOT(BUY+)` and `NOT(NOT(SELL))` give the
  parser's generic syntax error at the offending token; an error saying that `NOT` accepts only atomic formulas would
  tell the author the rule.
- **LLVM 23 for formatting and static analysis**: CI, `make fmt` and `make tidy` pin clang-format and clang-tidy 21
  (`LLVM_VERSION` in the Makefile, the workflows' LLVM apt source). clang-tidy 23 adds checks that `.clang-tidy`'s
  `bugprone-*` turns on and that fail on code as it is (`bugprone-signed-bitwise`,
  `bugprone-unsafe-to-allow-exceptions`), and clang-format 23 may format some code differently. Moving means fixing or
  turning off those checks, reformatting `src/` in one commit, and LLVM's apt repository for 23 in every workflow;
  it goes well with CI on Ubuntu 26.04. Pinning them through `uv` instead would make the move a version bump: PyPI
  publishes both tools as wheels (`clang-format`, `clang-tidy`), so a dependency group in `pyproject.toml` locks the
  version in `uv.lock` for every developer and CI, and the Makefile and workflows call `uv run clang-format` and `uv
  run clang-tidy` (the `CLANG_FORMAT` and `CLANG_TIDY` lookups and the workflows' LLVM step for them go). Check first
  that the clang-tidy wheel finds the compiler's builtin headers on this code. The compiler and clangd stay outside
  it: CI builds with clang 21 and gcc 14, and clangd is each person's editor.
- **CI on Ubuntu 26.04**: the workflows are pinned to `ubuntu-24.04`, since they install clang 21 from LLVM's 24.04
  (noble) repository; on `ubuntu-latest` (26.04) the thread sanitizer e2e job failed before running any test, with
  pytest given its own script as a test path. Moving means LLVM's repository for 26.04, then the sanitizer jobs again.
- **Rewrite the installation guide**: `docs/users/INSTALLATION.md` still describes Conan and
  `scripts/compile_and_test.sh`, both gone since the move to vcpkg; it should describe `make install` and vcpkg.
- **Test the crypto_market dataset**: `src/targets/experiments/crypto_market/` has queries but no expected results,
  and the e2e tests don't run it.
- **Build pycer incrementally**: every `make pycer` rebuilds the bindings from scratch (about 50 s); a fixed
  scikit-build `build-dir` in `pyproject.toml` would reuse the build.
- **An extra check against the papers**: an agent that compares changes to operators' semantics with the papers in
  `docs/papers/` (constitution IV), as litespec's `docs/extra-checks.md` describes for code that follows proofs.
