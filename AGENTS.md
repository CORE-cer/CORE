C++20 complex event recognition engine. Built with CMake + Ninja, dependencies managed via vcpkg.

## Commands

Use `make` from the repository root; `make help` lists every target. The Makefile is a thin layer over `scripts/`
(which CI and the Dockerfile still call directly). Variables: `BUILD_TYPE` (Debug), `COMPILER` (clang-libstdcxx),
`SANITIZER` (address | thread), `FILES`, `K`.

| Target | Purpose |
|--------|---------|
| `make install` | Install vcpkg dependencies and the ANTLR generation scripts |
| `make build` | Configure and build |
| `make test` | Build + run unit tests and third-party tests |
| `make test-files FILES="src/tests/unit_tests/.../x.cpp"` | Build + run those files' unit tests (selected by file name: a test file of the same name elsewhere runs too) |
| `make valgrind` | Build + run the unit tests under valgrind |
| `make fmt` / `make fmt-check` | Reformat `src/` / fail if anything is unformatted (requires clang-format 21, CI's version) |
| `make tidy` | clang-tidy static analysis (slow; requires clang-tidy 21, CI's version) |
| `make grammar` | Regenerate ANTLR grammar files |
| `make pycer` | Rebuild and reinstall the Python bindings |
| `make e2e`, `make e2e-online` | Rebuild pycer, then run the e2e query tests |
| `make e2e-asan`, `make e2e-tsan` | e2e tests under a sanitizer |
| `make check` | The fast gate after every change: `fmt-check`, `test` |
| `make compile-commands` | Link `compile_commands.json` for clangd and editors |

## Testing

### Testing tiers

Use the appropriate tier based on where you are in the development cycle:

**During development — run these for fast feedback on every change:**

1. **Compile + unit tests**: `make test` (or `make test-files FILES=...` for the tests you touched)
   Builds the project and runs Catch2 unit tests + third-party tests. Fast once compiled.

2. **Unit tests with sanitizers**: `make test SANITIZER=address` (or `SANITIZER=thread`)
   Same as above but catches memory/threading bugs. Still fast.

**When validating broader correctness:**

3. **E2E integration query tests** (via pycer Python bindings): `make e2e`
   Runs all query datasets (stocks, unordered_stocks, smart_homes, taxis, ordered_bluesky, unordered_bluesky) via
   `PyOfflineServer` and compares output against expected results. It rebuilds pycer first: plain `uv run pytest`
   does not rebuild pycer after C++ changes, so it can test stale bindings.

4. **E2E tests with sanitizers** (run alongside tier 3): `make e2e-asan` / `make e2e-tsan` (`K="q1_ or q10_"` by
   default; sanitizer e2e tests are slow)
   Builds pycer with the sanitizer and runs e2e query tests through sanitizer-instrumented C++ code. The target
   preloads the sanitizer runtime (clang doesn't add it to pycer.so's NEEDED entries), passes the suppression files,
   and runs pytest from `.venv`, since `uv run` would rebuild pycer without sanitizer flags.

5. **Online mode E2E tests** (exercises ZMQ/serialization path): `make e2e-online`
   Runs all queries per dataset through `PyOnlineServer` (ZMQ transport, Cereal serialization). No output comparison —
   tests pass if no crash. Useful for catching data races, serialization bugs, and use-after-free issues under
   sanitizers.

**Before finishing a task:**

6. **Code quality checks**: `make check` (format check, unit tests); `make e2e` when the change can affect query
   results (see `.litespec/rules.md`, Extra checks); then `make tidy` (slow).

### Writing tests

- Tests live in `src/tests/unit_tests/`, mirroring the source tree structure
- Framework: Catch2
- Namespace convention: `CORE::Internal::<Module>::UnitTests::<TestSuite>`
- Test files are `.cpp` and correspond to the module they test
- Use `// NOLINTBEGIN(...)` / `// NOLINTEND(...)` for clang-tidy suppressions in test code where needed

## Code Quality

Formatting and static analysis rules are defined in `.clang-format` and `.clang-tidy` at the repo root. Do not duplicate those rules — check compliance with `make fmt-check` (or fix with `make fmt`) and `make tidy`.

## Git Workflow

- **Conventional commits**: Use `feat:`, `fix:`, `chore:`, `docs:`, `test:`, `refactor:` prefixes
- **Never push directly to main** — always use feature branches and pull requests
- **Before committing**: Run `make check`, and `make e2e` when the change can affect query results

## Python Bindings

Build the `pycer` Python package with `make pycer`. It compiles the C++ bindings via scikit-build-core/CMake and reinstalls the `pycer` package. Supports `SANITIZER=address`/`SANITIZER=thread`.

## Dependencies

- Managed via vcpkg (`vcpkg.json`). Install with `make install`
- ANTLR grammars: Regenerate with `make grammar` if `.g4` files change

## How work gets done

Work follows litespec (the `litespec` plugin; its flow is the plugin's `methodology/README.md`); this repository's settings for it are `.litespec/config.toml` and `.litespec/rules.md`.

## Areas

Each area of the glossary (`docs/glossary.md`) and the file that holds its engineering rules, filled as features settle them.

| Area | Rules |
|------|-------|
| Query language | `docs/engineering/query-language.md` |
| Evaluation | `docs/engineering/evaluation.md` |
| Streams and events | `docs/engineering/streams-and-events.md` |
| Time and ordering | `docs/engineering/time-and-ordering.md` |
| Server and client | `docs/engineering/server-and-client.md` |
| Python bindings | `docs/engineering/python-bindings.md` |
