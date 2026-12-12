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

All scripts are in `scripts/` and accept common flags defined in `scripts/common.sh`. The optional
optimizations (`-o`, below) and the benchmarking flags are reached through the scripts directly:

| Script | Purpose |
|--------|---------|
| `scripts/build.sh` | Configure and build |
| `scripts/build_and_test.sh` | Build + run unit tests and third-party tests |
| `scripts/build_and_test_optimizations.sh` | Build (with the optional optimizations, see below) + run only the optimization unit tests (Catch2 tag `[Optimizations]`) |
| `scripts/run_optimization_tests.sh` | Run only the optimization unit tests against an already-built binary (no build step) |
| `scripts/build_and_valgrind.sh` | Build + run valgrind memory checks |
| `scripts/clang_format_all_files.sh` | Run clang-format on all source files (exits 1 if files changed) |
| `scripts/clang_tidy_check_all_files.sh` | Run clang-tidy static analysis (slow) |
| `scripts/install_dependencies.sh` | Install vcpkg dependencies |
| `scripts/build_grammar.sh` | Regenerate ANTLR grammar files |
| `scripts/build_pycer.sh` | Build Python bindings wheel (supports `-s address`/`-s thread` for sanitizers, `-b Debug`/`-b Release` for build type, `-o` for the optional optimizations) |
| `scripts/build_tracy_tools.sh` | Build `tracy-capture` / `tracy-csvexport` into `build/tracy-tools/bin/` (needed for Tracy phase timing, see below) |

Build-script flags shared by all of the above (`scripts/common.sh`): `-b <type>`, `-o`, `-s <sanitizer>`, `--profiling` / `--profiling-fine` (Tracy zones; these builds go to their own `build/<type>[-opt]-prof[-fine]` dir), `--target <cmake target>` (build only that target, e.g. `core_bench`).

### C++ phase timing (Tracy, `core_bench`)

`core_bench` (`src/tests/benchmarking/`) runs one query with one strategy through the real evaluation path, one run per process. With a `--profiling` build, `tests/benchmark/tracy_runs.py` captures each run as a `.tracy` file and `tests/benchmark/tracy_to_csv.py` turns them into per-zone and per-phase CSVs (compile, predicate evaluation, transitions, tECS, window, output). **Benchmark Release builds only** — Debug here is `-O0`. A profiling binary waits at exit for a profiler (`TRACY_NO_EXIT`), so always run it through `tracy_runs.py`. `core_bench --dump-tree` only builds the query and prints its minterm trees; `tests/benchmark/path_length_model.py` calls it once per query. `core_bench --method predicate|replay|replay_no_out|calib` (with `plain`) are the replay decomposition: predicate bitsets are recorded once and replayed into the automaton through `Evaluator::next_with_bitset`, so plain chrono yields compile / predicate / automaton / output per query. Run with `tracy_runs.py --methods plain predicate replay replay_no_out calib`, analyse with `tests/benchmark/decompose.py`, which also runs the correctness checks. Reference: `guides/benchmarking/09-replay-decomposition.md`; replay faithfulness is unit-tested by `[Replay]`. **Machine state matters on this laptop** (the clock follows the package temperature; a hot night was ~8% slower): `run_overnight.sh` sets the `performance` platform profile and checks it, cools down to <60 °C before each stage, logs the machine state, and runs a fixed reference probe first and last (`probe_start/`, `probe_end/`); `tracy_runs.py` records `cpu_mhz`/`pkg_temp_c_*` per run; compare absolute numbers across nights only through the probe ratio, which `decompose.py` applies to `vs_chrono`. `tracy_runs.py --no-aslr` / `run_overnight.sh --no-aslr` launch each run under `setarch -R` (ASLR off): repeats of one command become ~4× tighter, but `calib` (H) can still sit at ~49 or ~60-74 ns per process/command line, so compare via the minimum over repeats (backlog item 34; guide 09, "ASLR and per-process layout"). Full reference: `guides/benchmarking/08-tracy-profiling.md`. **Hardware counters:** `tracy_runs.py --perf` (chrono mode) runs each `core_bench` under `perf stat` and counts cycles, instructions, branches, branch misses and L1d misses around the timed loop only (`core_bench --perf-ctl-fifo/--perf-ack-fifo`, perf's control-FIFO protocol), into `perf_*` manifest columns; needs `kernel.perf_event_paranoid <= 2`. Overnight stage `S10` (`--stages S10a,S10b`) uses it with the four tree layouts and the walk methods to split a decision's cost; analyse with `tests/benchmark/decision_cost.py <out dir>`. Overnight stage `S11` (item 53) reruns S10's queries with `_select` and `_branch` side by side; the same script analyses it (section 7).

### Optional optimizations (minterm tree)

Experimental optimizations live in `src/core_server/internal/optimizations/` and are OFF by default, so the normal build, CI and wheels are unaffected.

- **Build flag**: `-o` / `--optimizations` (any build script) sets the CMake option `CORE_ENABLE_MINTERM_OPTIMIZATION`, which pulls in Z3 as a vcpkg feature (the first build compiles Z3 from source and is slow). Builds with `-o` use their own directory, `build/<type>-opt`.
- **Runtime switch**: a server chooses how predicates are evaluated with `EngineOptions.predicate_evaluation` (C++) or `pycer.PyOfflineServer(predicate_evaluation=pycer.PyPredicateEvaluation.MINTERM_TREE)` / `PyOnlineServer(..., predicate_evaluation=...)` (Python). The default is the original evaluation; requesting `MINTERM_TREE` on a build without `-o` raises an error at server construction.
- **Optional atom ordering**: when `MINTERM_TREE` is active, `EngineOptions.atom_ordering` (C++) or the `atom_ordering=` kwarg (`pycer.PyAtomOrdering.MOST_SHARED_ATTRIBUTES_FIRST`, Python) can reorder atoms before a tree is built, which can shrink the tree once combined with the leaf-merging pass below. Defaults to `AS_DISCOVERED` (today's order, no behaviour change).
- **Optional string-literal equality**: when `MINTERM_TREE` is active, `EngineOptions.string_equality` (C++) or the `string_equality=` kwarg (`pycer.PyStringEquality.INTERNED_EQUALITY`, Python) models `attr = "literal"`/`attr != "literal"` by interning each distinct literal to an integer, instead of leaving it opaque. Exact, not approximate; `LIKE`/regex and string ordering comparisons stay opaque either way. Defaults to `OPAQUE` (today's behaviour, no change).
- **Optional opaque-atom merging (backlog item 33)**: when `MINTERM_TREE` is active, `EngineOptions.opaque_atom_merging` (C++ only, no pycer kwarg) set to `StructurallyIdentical` gives atoms the translator cannot model (double arithmetic, LIKE/regex, opaque string equality) ONE shared Z3 boolean per event type when they are structurally identical, so a condition written n times splits the tree once (2 leaves, not 2^n; e.g. `rep_arith_single_16/24`, `arith3d_rep_16`, `rep_like_single_16`, `str_rep_eq_16` no longer hit the leaf cap). Identity is `PhysicalPredicate::structural_key()` / `MathExpr::structural_key()` (`evaluation/physical_predicate/structural_key.hpp`): exact (class with template args via `typeid`, doubles by bit pattern, length-prefixed strings) — never `to_string()`, which prints doubles with 6 decimals; a class without an override returns `nullopt` and is never merged. Defaults to `Off` (today's behaviour). In `core_bench`, `_merge` goes before any layout suffix (`minterm_tree_merge`, `minterm_tree_interned_merge_array`). Tests: `tree_core/structural_key.cpp` (no Z3, tag `[StructuralKey]`) and the `[Merge]` cases in `structure` and `fuzz`.
- **Optional short-circuit (backlog items 36 and 38)**: when `MINTERM_TREE` is active, `EngineOptions.short_circuit` (C++ only, no pycer kwarg) removes tree tests that cannot change the answer, the way the baseline's AND stops at its first false atom (taxis `pickup = A AND dropoff = B`: a typical trip tests 3 atoms instead of 5). `SkipDecidedAtoms` (item 36): while refining, a region is not split on an atom once every predicate containing it is decided there; with atoms in discovery order and each predicate owning its atoms, the tree never tests an atom the short-circuiting baseline would skip, **as long as each predicate is a flat AND (or a flat OR) of atoms**: it decides per whole predicate, so in a nested `(a AND b) OR c` with `a` false the baseline skips `b` but the skip tree may still test it (item 39: on `dnf_*`, `cnf_*`, `nest_*` and `indep_dnf_*` the skip tree tests more atoms than the baseline on up to 85% of events; `DontCareReduction` removes most of that but not all: `_skip_obdd` still tests more on 70-78% of `dnf_rare_*x2x4`'s events (+2 to +4) and 14% of `indep_dnf_*`'s; `tests/benchmark/bool_families.py` measures it). `DontCareReduction` (item 38, OBDD-style "R2 with don't-cares"): after `reduce()`, `MintermTreeNode::reduce_dont_cares` removes a test when one child is right for every event reaching it (one solver check per reachable leaf, at most `kMaxDontCareChecks` per tree; nodes keep `split_formula` for this, and `recompute_regions` restores exact leaf regions). `Both` does both. Neither changes a bitset, and neither promises a shorter path for every event: an event that used to stop at a removed test now walks the kept side (e.g. a trip whose dropoff matches goes 2 -> 3 tests, still the baseline's count). Undecidable checks (`BooleanAlgebra::trySat` = nullopt) keep the tree as it is. Only predicates combining several atoms can change; trees of one-atom predicates stay identical. Defaults to `Off`. In `core_bench`, `_skip`, `_obdd` or `_skip_obdd` go after `_merge` and before a layout suffix (`minterm_tree_interned_merge_skip_obdd+fold+ref+weak`); unit suite: `CORE_TEST_SHORT_CIRCUIT=skip|obdd|both`. `core_bench --path-diff <strategy>` (no timing) walks every event through the `--strategy` tree and the given one and reports how many events test fewer / as many / more atoms, and the largest change either way; the given one may be a baseline (e.g. `--path-diff baseline+fold+ref+weak+lit`, item 39), whose count is the atoms it evaluates after And/Or stop early. Synthetic AND families for it: `taxis/queries_optimization/and_{rare,common}_{04,08}x{2,4}.txt` (m predicates of k conjuncts; `rare`: the first conjunct seldom holds, `common`: the first ones almost always do), run in the `S9` overnight stage. Tests: `tree_core/short_circuit.cpp` (toy algebra, brute force), `minterm_tree/minterm_tree_short_circuit.cpp`, and the `[Fuzz][ShortCircuit]` cases (tag `[ShortCircuit]`).
- **Complex predicates (backlog item 39)**: AND/OR shapes beyond flat ANDs, measured against the baseline's own count of tests. `PredicateEvaluator::debug_tests(event, counter)` (tests and bench only) re-evaluates what the baseline evaluates for an event, through `CEA::TestCounter` (`evaluation/physical_predicate/test_counter.hpp`, Z3-free; mirrors And/Or/Not short-circuit and the Or's gated children), and returns the atoms evaluated and the repeats (an atom equal by `structural_key()` to one already evaluated on that event, e.g. shared across predicates); it throws if its answers differ from the baseline's bitset. `core_bench --path-diff baseline...` uses it (JSON `against_baseline`, `other_repeats`). Engine change: a compound predicate (And/Or/Not) that admits every event type now goes into the trees like a top-level Or did (weakly typed `alias[(a OR b) AND (c OR d)]` used to be evaluated directly, because the weak visitor's Or never applies its children's event types); event types whose formula would need an atom outside its types still fall back (`tree_can_reproduce`). Families: `tests/benchmark/gen_bool_families.py` writes `taxis/queries_optimization/{or,dnf,cnf}_{rare,common}_*`, `nest_*_d{3,5}`, `share_08x3_p{24,12,06}`, `indep_dnf_*` and `smart_homes/queries_optimization/{dnf,cnf}_rare_*`, `share_08x3_p*` (constants picked by measured P(true), report `results/bool_families/FAMILIES.md`); `tests/benchmark/bool_families.py --out-dir DIR` is the structural pass (tests per event of each short-circuit option against the baseline, leaves, fallbacks; `TESTS.md`). Overnight stage `S18` (`--stages S18a,S18b`); analysis `tests/benchmark/tree_vs_baseline.py <out dir>`. Tests: `tree_core/baseline_tests.cpp` (tag `[BaselineTests]`, also in the default build) and the `[Item39]` cases in `minterm_tree/minterm_tree_short_circuit.cpp`.
- **Optional equality switch (backlog item 37)**: when `MINTERM_TREE` is active, `EngineOptions.equality_switch_min_chain` (C++ only, no pycer kwarg; 0, the default, is off) walks every chain of at least that many equality tests on one attribute (`x == c1 ? T1 : (x == c2 ? T2 : ... : Rest)`, integers or strings, all constants different) as one table lookup: read the attribute once, jump to `T_i` or `Rest` (`optimizations/minterm_tree/equality_switch.hpp`, Z3-free; dense table for integers spanning < 256 values, otherwise a sorted array). Exact because `==` on integers and strings is an equivalence; doubles, booleans, `!=` and orderings never join a chain. The switch sits on the chain's first node (`MintermTreeNode::eq_switch`), attached after every other build pass; the tree, its leaves and bitsets are unchanged, and only the branch walk (the default layout) takes it (other layouts ignore it, `describe()` says so). Atoms qualify through `PhysicalPredicate::equality_test()` (overridden by `CompareWithConstant<EQUALS, int64_t | string_view, L>`), so alias queries need `+weak+lit` (item 55); strongly typed ones always qualify. `debug_path_length` counts a switch as one step, so `--path-diff` shows the shorter paths. In `core_bench`, `_nway<k>` (k >= 2) goes after the short-circuit suffix, e.g. `minterm_tree_interned_merge_skip_obdd_nway2+fold+ref+weak+lit`; refused with a layout suffix and by `--method walk|walk_eval`. `_nway<k>i` (e.g. `_nway2i`; `EngineOptions.equality_switch_keys = IntegersOnly`) switches integer chains only: S15 found string chains' bisection mispredicts and loses to the plain chain (real taxis 1.15x -> 0.92x), while integer chains (dense table) win. Unit suite: `CORE_TEST_EQUALITY_SWITCH=<k>` (or `<k>i`) (with `CORE_TEST_ENGINE_SWITCHES=weak,lit` for alias queries). Tests: `tree_core/equality_switch.cpp`, `minterm_tree/minterm_tree_switch.cpp` and a `[Fuzz][Switch]` case (tag `[Switch]`). Overnight stage `S15` (`--stages S15a`, `S15b`, `S15c`) measures it; analysis `tests/benchmark/tree_vs_baseline.py <out dir>`.
- **Optional atom order from event data (backlog items 20 and 57)**: when `MINTERM_TREE` is active, `EngineOptions.atom_order` (C++ only, no pycer kwarg; `std::shared_ptr<const AtomOrder>`, nullptr by default) gives, per event type id, the order in which the tree refines its atoms, as a permutation of that type's atoms in discovery order (`optimizations/atom_order.hpp`, Z3-free; a wrong length or a non-permutation throws `std::invalid_argument` at build time). It replaces `atom_ordering` for the types it lists. Each tree is still built by the solver, so every bitset is unchanged; only which test an event meets first changes, i.e. the tests per event (L̄). With `SkipDecidedAtoms`, "never tests an atom the baseline would skip" holds for discovery order only. The engine reads no data, so the order is found offline: `core_bench --order-search tests|cost` (`src/tests/benchmarking/order_search.hpp`) rebuilds the query once per candidate order (starts: discovery, P(true) descending/ascending, for `cost` also cost / P(false); then sifting, Rudell 1993) and scores it on the first `--train-fraction` (default 0.1) of the events: `tests` = mean `debug_path_length`, `cost` = mean summed atom cost per event (each atom timed with `debug_time_atoms`, item 57). It stops at `--search-seconds` per type and writes `--order-out FILE` (`<type id>\t<permutation>\t# atoms`) plus a JSON report scoring the orders on the held-out rest too. `tests/benchmark/order_search.py --queries ... --out-dir DIR` runs it per query and variant (`T:tests:0.1`, `O:tests:1.0` = the whole stream, `C:cost:0.1`) into `DIR/<dataset>__<query stem>__<TAG>.order` and writes `ORDER_SEARCH.md`. Timing an order: strategy suffix `_ord<TAG>` (capital letters, after `_nway<k>`, e.g. `minterm_tree_interned_merge_skip_obdd_nway2i_ordT+fold+ref+weak+lit`) with `core_bench --atom-order-file FILE`, or `tracy_runs.py --atom-order-dir DIR`. Unit suite under random orders: `CORE_TEST_ATOM_ORDER=random:<seed>` (`AtomOrder::shuffle_seed`, test only). Tests: `tree_core/atom_order.cpp`, `minterm_tree/minterm_tree_atom_order.cpp` and the `[Fuzz][AtomOrder]` cases (tag `[AtomOrder]`). Synthetic family for item 57: `taxis/queries_optimization/cost_vs_count_{02,04,06}.txt` (a rarely true `LIKE` written before an often true comparison). Overnight stage `S17` (`--stages S17a`, `S17b`, `S17c`, with `--atom-orders DIR`); analysis `tests/benchmark/tree_vs_baseline.py <out dir>`.
- **Optional tree layout (backlog item 26, proof of concept)**: when `MINTERM_TREE` is active, `EngineOptions.tree_layout` (C++ only, no pycer kwarg) picks how a built tree is stored and walked: `PointerBranch` (**default since 2026-12-04**, backlog item 53, the "branch walk": `unique_ptr` nodes, atoms called through `eval()`, the child taken by a real conditional jump, so the CPU predicts the side and starts the next atom early; S11: 7.92 -> 2.51 ns per decision on smart_homes with every switch, vs 2.71 per baseline predicate), `PointerDirectEval` (the "select walk", default 2026-11-25 to 2026-12-04: the same, but `outcome ? left : right` compiles to a `cmov`, so each atom waits for the previous one's result), `Pointer` (the original walk through `operator()`, whose admitted-type `std::set` lookup always passes; default before 2026-11-25), `ArrayCompact` (flat array of child indices) or `ArrayImplicit` (children at `2i+1`/`2i+2`; trees deeper than `kMaxImplicitTreeDepth` use the compact array; both arrays index by the outcome, so they wait like the select walk). Same results in every layout. In `core_bench`, append `_select` (PointerDirectEval; the old `_direct` too), `_checked` (Pointer), `_array` or `_array_implicit` to any `minterm_tree*` strategy name; no suffix (or `_branch`) is the default. **A name without a suffix meant a different walk before 2026-12-04** (`decision_cost.py` and `decompose.py`'s probe ratio map old runs by their directory date; the overnight probe is pinned to `minterm_tree_select`). `core_bench --method walk` times only the tree walk (each atom's outcome read from a mask recorded beforehand) and `--method walk_eval` the same loop with the real atoms; both check their decision count against the real walk (`walk_decisions` = `walk_expected_decisions` in the manifest). Unit suite through a layout: add `CORE_TEST_TREE_LAYOUT=select|pointer|array|array_implicit` (`branch`, or unset, is the default; `direct` = `select`). Tests: `minterm_tree/minterm_tree_layout.cpp` and the `[Fuzz][Layout]` case (tag `[Layout]`). Plan: `guides/minterm_tree/plan-item-26-array-layout.md`.
- **Engine switches (backlog items 18, 35, 8), both strategies**: `EngineOptions.switches` (`evaluation/evaluation_context.hpp`, C++ only) fixes per-event costs of predicate evaluation, each off by default and applied to the baseline **and** the minterm tree, so the tree can be compared with today's baseline (all off) and with a baseline that has the same fixes (all on). Bitsets are identical either way. `fold_type_checks` (item 18): `CheckStreamTypePredicate`/`CheckEventNamePredicate` depend only on the event's type (`PhysicalPredicate::value_for_event_type`), so their value is computed once per event type: folded into every leaf of that type's tree, and into the baseline's per-type plans (`PredicateEvaluator::TypePlan`, which also skip predicates that can't hold for the type). The evaluators get the query's event types through `EvaluationContext` (`QueryCatalog::relevant_event_types()`). In `core_bench`, append `+fold` to any strategy name, baseline included (e.g. `baseline+fold`, `minterm_tree_interned_merge+fold`); unit suite: `CORE_TEST_ENGINE_SWITCHES=fold`. Tests: `tree_core/type_only_predicates.cpp` and `minterm_tree/minterm_tree_fold.cpp` (tag `[Fold]`). `bitset_by_reference` (item 35): the engine takes the predicate bitset through `PredicateEvaluator::evaluate()` as a `const Bitset&` instead of a new `Bitset` per event; with `fold_type_checks` too and nothing else evaluated per event, the minterm tree hands over the reached leaf's precomputed bitset itself (`OptimizedPredicateEvaluator::evaluate(event, scratch)`), otherwise both strategies fill one buffer per `PredicateEvaluator` copy, reused from event to event (the shared tree evaluator stays stateless). Off, `evaluate()` reproduces the old per-event allocation. `core_bench`: `+ref`; unit suite: `CORE_TEST_ENGINE_SWITCHES=ref` (combine: `fold,ref`). Tests: `tree_core/bitset_by_reference.cpp`, `minterm_tree/minterm_tree_ref.cpp` (tag `[Ref]`), and `ParityChecker` checks `evaluate()` whenever the switch is on. `specialize_weak_attributes` (item 8): a weakly typed attribute (`NonStronglyTypedAttribute`) looks itself up by name in the catalog on every read; with the switch, each predicate gets a copy per event type whose attributes are read by position (`PhysicalPredicate::specialize_for`, `MathExpr::specialize_for`: exact, same classes, same admitted types; `nullptr` = keep the original, e.g. strongly typed predicates). The minterm tree is still built from the original atoms and only then has each atom replaced by its type's copy (printing maps them back); predicates evaluated outside the trees use copies too, as do the baseline's plans. Without `fold_type_checks` the baseline's plans keep every predicate and go through `operator()`, so `+weak` alone measures only the attribute reads. A new `MathExpr` that holds other expressions should override `specialize_for` (the default, a plain copy, is correct but leaves its children weak). `core_bench`: `+weak`; unit suite: `CORE_TEST_ENGINE_SWITCHES=weak` (all: `fold,ref,weak`). Tests: `tree_core/specialize.cpp`, `minterm_tree/minterm_tree_weak.cpp` and a `[Fuzz]` case (tag `[Specialize]`). `inline_literal_comparisons` (item 55, refines `specialize_weak_attributes` and alone changes nothing): in the per-type copies, a comparison between an attribute read by position and a literal (`X[value = 5]`, `X[5 < value]`) becomes the strongly typed path's `CompareWithConstant` (now templated on the stored type too, converting like `Attribute<G, L>`), one virtual call per test instead of `CompareMathExprs`' three (comparison, attribute, literal); a literal on the left mirrors the operator. Built in `CompareMathExprs::specialize_for` through `CEA::SpecializeOptions`; arithmetic sides, attribute vs attribute and string expressions over numbers stay `CompareMathExprs`. `core_bench`: `+lit` (refused without `+weak`); unit suite: `CORE_TEST_ENGINE_SWITCHES=weak,lit` (all: `fold,ref,weak,lit`). Tests: the `[Lit]` cases in `tree_core/specialize.cpp`, `minterm_tree/minterm_tree_weak.cpp` and the `[Fuzz][Weak]` cases. Overnight stage `S14` (`--stages S14a`, `S14b`, `S14c`, one run each) measures it; analysis `tests/benchmark/tree_vs_baseline.py <out dir>`.
- **Re-run the tests through the optimization**: C++ unit suite with `CORE_TEST_PREDICATE_EVALUATION=minterm_tree ./build/Debug-opt/tests`; e2e with `.venv/bin/pytest tests/e2e/ -v --server-mode offline --predicate-evaluation minterm_tree` (pycer built with `scripts/build_pycer.sh -o`) — **use `.venv/bin/pytest`, not `uv run pytest`: the latter silently rebuilds pycer without `-o`** (see tier 4 below for why). Results must be identical to the default.
- `scripts/clang_tidy_check_all_files.sh` skips the Z3-dependent files unless `-o` is passed.
- **What the `[Optimizations]` tests cover** (`src/tests/unit_tests/core_server/internal/optimizations/`). The baseline `PredicateEvaluator` is the ground truth everywhere: the tests compare the optimized output with it, or check an internal property of the module.
  - `tree_core/` (no Z3, so it also runs in the default build): the generic tree, algebra defaults, atom extractor and the speculation-safety analysis, checked against a toy algebra whose answers are brute-forced.
  - `minterm_tree/` (needs `-o`): `translator` (each atom's Z3 formula against native evaluation), `hazards` (evaluation-order problems such as a guarded division), `structure` (leaf counts, edge cases, leaf cap fallback, and that sibling leaves with the same bitset are merged), `semantics` and the original evaluator tests, `fallback` (the Z3 algebra), and `fuzz` (seeded random predicates and events).
  - `tree_core/reduce.cpp` (no Z3, so it also runs in the default build) tests `MintermTreeNode::reduce()`: the pass that collapses a node into a leaf once both of its children agree on every bit, run once after a tree's leaves get their bitsets.
  - `tree_core/atom_ordering.cpp` (no Z3) tests `order_by_shared_keys`, the generic ordering logic; `minterm_tree/minterm_tree_atom_ordering.cpp` (needs `-o`) tests `PhysicalPredicateZ3Translator::attribute_keys_of` and the whole atom-ordering feature end to end, including a worked example that measurably shrinks the post-`reduce()` tree.
  - String-literal equality (`StringEqualityStrategy::InternedEquality`): `formula_translation.cpp`/`weak_formula_translation.cpp` (no Z3) test `RecordingBuilder`'s `model_string_equality` flag; `minterm_tree_structure.cpp` and `minterm_tree_translator.cpp` (needs `-o`) test the worked example and native-evaluation fidelity (match, mismatch, and an unlisted literal) for both strongly and weakly typed string equality.
  - `optimized_engine_parity.cpp` and `optimized_predicate_evaluator_factory.cpp`: the option reaching real queries and servers. They are skipped or adapted when the optimization is not built.
  - `tree_core/formula_translation.cpp` (no Z3) tests the `translate` methods that physical predicates use to describe themselves through the Z3-free `FormulaBuilder` (`evaluation/physical_predicate/formula_builder.hpp`); the Z3 side is `PhysicalPredicateZ3Translator`.
  - Weakly typed predicates (aliases such as `X[...]`, whose attributes `NonStronglyTypedAttribute` resolves by name per event) are translated per event type, exactly like strongly typed ones. `tree_core/weak_formula_translation.cpp` (no Z3, tag `[Weak]`) tests their formulas on real CEQL, through `CompiledFilter` in the Z3-free `ceql_fixture.hpp`; the `[Weak]` cases in `translator`, `structure` and `fuzz` check them against native evaluation, leaf counts and the baseline.
  - To see the trees the optimization builds, run any test with `CORE_PRINT_MINTERM_TREES=1` (or call `MintermTreeEvaluator::trees_to_string()`); `tree_print.cpp` and `minterm_tree_print.cpp` test the printer.
  - The fuzz test runs 100 seeds by default; set `CORE_MINTERM_FUZZ_SEEDS=1000` (or more) to hunt for bugs. A failure prints its seed and predicates.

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
   - **Memory:** the test holds a query's whole expected and actual output in Python, at roughly 4-5x the size of its expected-output file. `smart_homes/q3_none`/`q4_none` (7.9 / 6.7 GB) are already excluded in `tests/e2e/conftest.py`. On a machine with less than ~32 GB, also deselect the queries above 1 GB, and cap pytest's memory so an overrun kills only pytest. Their match counts are still checked in pure C++ by `core_bench` (`tracy_runs.py --query-dir queries`). The queries to deselect:
     ```
     systemd-run --user --scope -p MemoryMax=8G .venv/bin/pytest tests/e2e/ -q \
       --deselect 'tests/e2e/test_queries.py::test_query[stocks/q3_none.txt]' \
       --deselect 'tests/e2e/test_queries.py::test_query[stocks/other-q4_none.txt]' \
       --deselect 'tests/e2e/test_queries.py::test_query[unordered_stocks/q3_none.txt]' \
       --deselect 'tests/e2e/test_queries.py::test_query[unordered_stocks/other-q4_none.txt]' \
       --deselect 'tests/e2e/test_queries.py::test_query[smart_homes/q2_none.txt]' \
       --deselect 'tests/e2e/test_queries.py::test_query[smart_homes/q5_none.txt]'
     ```

4. **E2E tests with sanitizers** (run alongside tier 3): `make e2e-asan` / `make e2e-tsan` (`K="q1_ or q10_"` by
   default; sanitizer e2e tests are slow)
   Builds pycer with the sanitizer and runs e2e query tests through sanitizer-instrumented C++ code. The target
   preloads the sanitizer runtime (clang doesn't add it to pycer.so's NEEDED entries), passes the suppression files,
   and runs pytest from `.venv`, since `uv run` would rebuild pycer without sanitizer flags.
   - With the optional optimizations (`-o`, `--predicate-evaluation minterm_tree`), use neither `make e2e` nor `uv run`:
     both rebuild pycer without `-o` (`uv run` re-runs `uv sync` with no config settings at all; a direct test gave 98/98
     e2e failures reading "the minterm-tree optimization was requested but this build does not include it", not a real
     regression). Build with `scripts/build_pycer.sh -o` and run `.venv/bin/pytest` directly.

5. **Online mode E2E tests** (exercises ZMQ/serialization path): `make e2e-online`
   Runs all queries per dataset through `PyOnlineServer` (ZMQ transport, Cereal serialization). No output comparison —
   tests pass if no crash. Useful for catching data races, serialization bugs, and use-after-free issues under
   sanitizers.

**Before finishing a task:**

6. **Code quality checks**: `make check` (format check, unit tests); `make e2e` when the change can affect query
   results (see `.claude/litespec.md`, Extra checks); then `make tidy` (slow).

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

Work follows litespec (the `litespec` plugin; its flow is the plugin's `docs/flow.md`); this repository's settings for it are `.claude/litespec.toml` and `.claude/litespec.md`.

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
