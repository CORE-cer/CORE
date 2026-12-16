#!/bin/bash
#
# Unattended benchmark run (guides/backlog.md items 22, 23, 24), pure C++ through
# core_bench. Resumable: re-running with the same output directory skips every run
# already recorded, so a crash or reboot only loses the run in progress.
#
#   tests/benchmark/run_overnight.sh [OUT_DIR] [--smoke] [--stages S0,S1,S2,S3,S4]
#                                    [--compare EARLIER_OUT_DIR] [--no-aslr]
#
# OUT_DIR defaults to tests/benchmark/results/overnight/<YYYYMMDD>. --smoke runs a
# tiny version of every stage (2 queries, 1 repeat, 20k events) to check the
# pipeline before a real night. --stages runs only the listed stages (default:
# all); because runs are resumable, a later full invocation on the same OUT_DIR
# skips whatever already finished.
#
# Stages, in order (each converted to CSV as soon as it finishes):
#   S0  item 23: the same 9 queries measured three ways - plain chrono,
#       copy-and-subtract (split) chrono, Tracy coarse corrected by plain chrono
#   S1  synthetic corpus (queries_optimization/), plain chrono
#   S2  synthetic corpus, Tracy coarse (phase breakdown), corrected by S1
#   S3  synthetic corpus, Tracy fine, 200k events (exact per-event op counts)
#   S4  the repo's real queries (queries/), chrono then Tracy coarse; match
#       counts verified against expected_results
#   S5  replay decomposition (backlog item 29, guides/benchmarking/
#       09-replay-decomposition.md): corpus, then the real queries, five
#       core_bench methods each, then decompose.py with its checks. Not in the
#       default stage list: run it with --stages S5. --compare points at an
#       earlier run's directory (its S1/S2/S4) for decompose.py's cross-checks.
#   S6  item 33 + every switch (replay decomposition, like S5). S6a: the opaque
#       families (double arithmetic, LIKE, string equality) with baseline,
#       minterm_tree, minterm_tree_merge and minterm_tree_interned_merge, so
#       the merge's effect is timed against the tree without it. S6b: the real
#       queries with baseline, minterm_tree and minterm_tree_interned_merge
#       (everything switched on but atom ordering, which was neutral). Not in
#       the default stage list: run it with --stages S6.
#   S7  is the arithmetic itself worth anything? (2026-11-25) Taxis, all int64
#       (modeled) unless noted, never true on this data. (a) one condition of
#       rising complexity (1 attribute / 2 / 3 / 5 reads), alone (_01) and
#       written 8 times (_rep_08): alone, no complexity should gain anything;
#       repeated, the gain should grow with the condition's cost. (b) the
#       double twin alone (arith3d_rep_01). (c) static decisions: a condition
#       Z3 decides by itself (arith3_contra_01, never true; arith3_taut_01,
#       always true, with a never-true guard). (d) related conditions that
#       never hold (arith3_ladder_rare_*), next to the existing ladder, whose
#       conditions mostly hold. Plus floor_01. baseline and minterm_tree,
#       each with no engine switch and with all of them (much of
#       an arithmetic condition's cost was probably its by-name attribute
#       reads, which item 8 removes), replay decomposition, 5 repeats. Not in the default
#       stage list: run it with --stages S7.
#   S8  the engine switches (items 18, 35, 8), both evaluators, replay
#       decomposition, 3 repeats. Every comparison is against both baselines:
#       today's (no switch) and the improved one (every switch). Three parts,
#       each selectable on its own (--stages S8a,S8b,S8c). The tree is always
#       minterm_tree_interned_merge (string equality modeled, identical opaque
#       conditions merged): every tree option but atom ordering, which was neutral.
#       Without strings or opaque conditions it should be the plain tree; on the
#       string, LIKE and double-arithmetic families it is not, so there the
#       numbers do not compare with the plain tree of earlier nights.
#       S8a ablation: a few synthetic and real queries, baseline and tree
#           (since 2026-12-04 the tree is minterm_tree_interned_merge_skip_obdd,
#           as in S13; the S8 night used minterm_tree_interned_merge),
#           each with no switch, +fold, +ref, +weak, +fold+ref
#           (what items 18 and 35 give before 8) and +fold+ref+weak.
#       S8b the real queries: baseline and tree, each with no switch and
#           with all. Leaves out the four queries whose time
#           is nearly all output enumeration (REAL_HEAVY: half of S6b's time).
#       S8c the synthetic corpus (without S7's own queries): baseline and
#           tree, each with no switch and with all.
#       Not in the default stage list.
#   S9  short-circuit options for the tree (items 36 and 38), replay
#       decomposition, 3 repeats. Queries: the 24 real taxis queries (the only
#       real ones whose predicates combine several conditions), the 8 AND
#       families (taxis/and_{rare,common}_{04,08}x{2,4}: m predicates of k
#       conjuncts; rare = the first conjunct seldom holds, common = it almost
#       always does) and 3 controls with one condition per predicate, whose
#       trees the options must leave unchanged (floor_01, str_eq_ladder_08,
#       arith3_rep_08). The tree is minterm_tree_interned_merge. Against both
#       baselines: with every switch, baseline, the tree and the tree with
#       _skip, _obdd and _skip_obdd; with no switch, baseline, the tree and the
#       tree with _skip_obdd. Not in the default stage list.
#   S10 what a tree decision costs now (backlog items 50, 46, 45): with every
#       engine switch an atom costs 2.5-5 ns, so is the walk around it now a
#       real share of a decision, and does the tree's layout matter again?
#       The tree is minterm_tree_interned_merge. Two parts (--stages S10a,S10b):
#       S10a the four tree layouts (_checked, _select, _array, _array_implicit),
#           replay decomposition plus the walk methods (walk: the walk alone,
#           atom outcomes read from a mask; walk_eval: the same loop with the
#           real atoms), 3 repeats. smart_homes (integer comparisons, incl. the
#           eq_never_* control: every branch predictable) in both regimes, a
#           same-night replication of item 26; taxis (interned strings, the AND
#           families, real q1/q5/q9) with every switch, the AND and real
#           queries also with _skip in each layout and _obdd (item 45).
#       S10b hardware counters (tracy_runs.py --perf: cycles, instructions,
#           branches, branch misses, L1 misses, counted around the timed loop
#           only), every switch, a few queries of each kind. Needs
#           kernel.perf_event_paranoid <= 2 (sudo sysctl
#           kernel.perf_event_paranoid=2); skipped with a warning otherwise.
#       Analysis: tests/benchmark/decision_cost.py <OUT_DIR>. Not in the
#       default stage list.
#   S11 the branch walk (backlog item 53): the default walk picks the child
#       with a cmov, so each atom waits for the previous one's result even
#       when its side is perfectly predictable; layout _branch
#       (PointerBranch) takes the side with a real jump instead. S10's
#       queries and methods, T_select and T_branch side by side on the same night:
#       smart_homes in both regimes (with baseline and baseline+every
#       switch), taxis with every switch (the AND and real queries also with
#       _skip_select/_skip_branch, and_rare also _obdd_select/_obdd_branch), then hardware
#       counters on S10b's queries if kernel.perf_event_paranoid <= 2
#       (skipped with a warning otherwise). Analysis:
#       tests/benchmark/decision_cost.py <OUT_DIR> (section 7). Not in the
#       default stage list.
#   S12 the branch walk against the improved engine (backlog item 62, the
#       part that fits in ~2 h): with the branch walk (item 53, the default
#       since 2026-12-04) a tree decision costs about what a baseline
#       predicate does, so does the tree now beat the improved engine? Every
#       switch on, baseline vs the tree (minterm_tree_interned_merge, branch
#       walk), on S8b's real queries and S8c's synthetic corpus; the corpus
#       also with the select walk (_select), so the walk's gain per family
#       comes from the same night. Methods plain, predicate, calib only (E and
#       P - H; the walk changes only the predicate phase), 3 repeats. Today's
#       engine (no switch), S9 and the replay split are left for the full
#       re-run. Not in the default stage list.
#   S13 S8b + S8c again (backlog item 62), with the branch walk and the
#       short-circuit tree: baseline and minterm_tree_interned_merge_skip_obdd,
#       each with no switch (today's engine) and every switch (the improved
#       engine), all five methods (compile, predicate, automaton, output), 3
#       repeats, analysed by decompose.py. The tree is _skip_obdd, not plain
#       _merge as on the S8 night: S12 showed real taxis losing only for lack
#       of short-circuit, S9 had _skip_obdd never worse than _merge, and trees
#       of one-atom predicates are identical either way. ~5 h. Not in the
#       default stage list.
#   S14 the +lit engine switch (backlog item 55): with +weak, a weakly typed
#       `attribute op literal` is still a CompareMathExprs, three virtual calls
#       per test; +lit makes it the CompareWithConstant the strongly typed path
#       uses (one call, the literal inline). Both engines, with every other
#       switch on; the tree is minterm_tree_interned_merge_skip_obdd (S13's).
#       Three parts, each meant as its own run (--stages S14a, then S14b, then
#       S14c, each into its own OUT_DIR, so each has its probes):
#       S14a the cost of one test: S10's smart_homes and taxis families, the
#           baseline and the tree each with and without +lit, methods
#           predicate and calib (plus walk_eval for the trees), then hardware
#           counters on S10b's queries if kernel.perf_event_paranoid <= 2
#           (skipped with a warning otherwise). ~45 min.
#       S14b S13's real queries and S14c S13's synthetic corpus, configs
#           baseline (today's engine, so both baselines come from the same
#           run), baseline and the tree with every switch, and both again with
#           +lit; methods plain, predicate, calib; 3 repeats. ~1 h 40 and
#           ~1 h 50. Analysis: tests/benchmark/tree_vs_baseline.py <OUT_DIR>.
#       Not in the default stage list.
#   S15 the equality switch (backlog item 37): a chain of equality tests on
#       one attribute walked as one table lookup (_nway<k>: chains of at least
#       k tests). Configs: baseline (today's engine), baseline with every
#       switch and +lit, S14's tree with the same, and that tree with _nway2
#       and _nway4 (+lit is what makes alias comparisons qualify). Three parts,
#       each meant as its own run into its own OUT_DIR:
#       S15a the families the switch targets (smart_homes eq_ladder, eq_never,
#           control, mix, worst_mix, floor; taxis str_eq_ladder, and, str_rep_eq,
#           floor), methods plain, predicate, calib; then hardware counters on
#           a few of them if kernel.perf_event_paranoid <= 2. ~1 h.
#       S15b S14b's real queries (~2 h) and S15c S14c's synthetic corpus
#           (~2 h 15), same configs and methods, 3 repeats.
#       Analysis: tests/benchmark/tree_vs_baseline.py <OUT_DIR>. Not in the
#       default stage list.
#   S16 the integer-only equality switch (backlog item 37, follow-up): S15
#       found integer chains win (dense table) and string chains lose (the
#       bisection mispredicts), so _nway<k>i switches integer chains only.
#       Same three parts and queries as S15 (S16a target families + counters,
#       S16b real queries, S16c synthetic corpus), each its own OUT_DIR.
#       Configs: baseline with every switch and +lit, S14's tree with the same,
#       and that tree with _nway2 and with _nway2i, so the two switches are
#       compared on one night (today's baseline and _nway4 are in S15). Same
#       methods and repeats as S15; roughly 45 min + 1 h 30 + 1 h 40.
#       Analysis: tests/benchmark/tree_vs_baseline.py <OUT_DIR>. Not in the
#       default stage list.
#   S17 the atom order found from event data (backlog items 20 and 57). The
#       orders come from tests/benchmark/order_search.py, run beforehand into
#       a directory given with --atom-orders DIR (one file per query and
#       search: _ordT = fewest tests on a 10% prefix, _ordC = lowest test
#       cost on the prefix, _ordO = fewest tests on the whole stream). The
#       tree is S16's best, minterm_tree_interned_merge_skip_obdd_nway2i.
#       S17a the families an order can change (taxis and_*, str_eq_ladder_*,
#           cost_vs_count_*; smart_homes worst_mix_*, mix_*, thr_ladder_*,
#           late_exit_thr_*, eq_ladder_16 as a control), configs: baseline
#           and tree with every switch and +lit, the tree with each order in
#           $S17_TAGS (default "T C O"); then hardware counters on three.
#       S17b the real queries, same configs.
#       S17c the real queries in today's engine (no switches): baseline,
#           tree, tree with _ordT (the order searched with the switches on:
#           still exact, possibly not the best for this engine).
#       Methods plain, predicate, calib, 3 repeats. Analysis:
#       tests/benchmark/tree_vs_baseline.py <OUT_DIR>. Not in the default
#       stage list.
#   S18 complex predicates (backlog item 39): the AND/OR families written by
#       tests/benchmark/gen_bool_families.py (ORs, ORs of ANDs, ANDs of ORs,
#       nesting, atoms shared across predicates, independent thresholds).
#       S18a taxis' families plus four controls (and_rare_04x4,
#           and_common_04x4, floor_01, str_eq_ladder_08);
#       S18b smart_homes' families.
#       Configs: in the improved engine (every switch and +lit) the baseline,
#       the tree without short-circuit, with _skip, with _obdd and with both
#       (all _merge and _nway2i); in today's engine (no switches) the baseline
#       and the tree with both. Methods plain, predicate, calib, 3 repeats,
#       about 1 h + 15 min. The tests per event come from a separate pass
#       without timing (tests/benchmark/bool_families.py). Analysis:
#       tests/benchmark/tree_vs_baseline.py <OUT_DIR>. Not in the default
#       stage list.
#   S19 split on whole predicates (backlog item 6): a compound predicate
#       tested whole through its own eval() (_pred), or only when it shares no
#       atom with another predicate (_hyb), against today's atom tree.
#       S19a S18's queries (item 39's families of both datasets plus the four
#           controls). Configs, all in the improved engine (every switch and
#           +lit, _merge, _nway2i): the baseline, the atom tree with
#           _skip_obdd, _pred and _hyb_skip_obdd (_pred_obdd builds the same
#           trees as _pred: a test that decides its own predicate is never a
#           don't-care). About 1 h.
#       S19b the real queries: the baseline in both engines, the atom tree with
#           _skip_obdd and the split chosen after the structural pass,
#           S19_SPLIT (default _pred; e.g. S19_SPLIT=_hyb_skip_obdd),
#           improved engine. About 2 h.
#       Methods plain, predicate, calib, 3 repeats. The tests per event come
#       from tests/benchmark/bool_families.py (no timing). Analysis:
#       tests/benchmark/tree_vs_baseline.py <OUT_DIR>. Not in the default
#       stage list.
#   S20 the leaf-cap fallback (backlog item 65): a type whose atom tree
#       exceeds the leaf cap rebuilt with whole-predicate tests (_capP), and
#       the direct path built like the baseline's per-type plan (every tree
#       config has it). Improved engine (every switch and +lit, _merge,
#       _nway2i).
#       S20a the 7 item 39 families whose atom tree hits the cap, plus S18's
#           four controls: the baseline, the atom tree with _skip_obdd (capped
#           types direct), the same with _capP, and _pred. About 25 min.
#       S20b the real queries (none hits the cap): the baseline and the atom
#           tree with _skip_obdd, to check the direct path's change on every
#           event against S19. About 1 h.
#       Methods plain, predicate, calib, 3 repeats. Analysis:
#       tests/benchmark/tree_vs_baseline.py <OUT_DIR>. Not in the default
#       stage list.
#   S21 ablation of every switch, against both baselines (backlog item 67):
#       from the full configuration, each switch turned off in turn (leave-one-
#       out), plus the endpoints (today's baseline, the improved baseline =
#       the baseline with every engine-only switch, the tree in today's
#       engine, the full tree) and each engine switch alone. The
#       configurations are NOT listed here: tests/benchmark/ablation.py's spec
#       generates them (26 today: 10 baseline, 16 tree), the stage reads them
#       from `ablation.py configs` (S21_CONFIGS=... overrides) and runs
#       `ablation.py check` before any timing. After the timed runs, a pass
#       without timing records each tree configuration's trees and fallbacks
#       (structure.csv). One night per part:
#       S21a the real queries. About 9 h.
#       S21b the smart_homes synthetic corpus. About 7 h.
#       S21c the taxis synthetic corpus (without S7's own queries). About 7.5 h.
#       Each part logs its run count and ETA in run_info.txt. Methods plain,
#       predicate, calib, 3 repeats. Analysis: tests/benchmark/ablation.py
#       analyse <OUT_DIR>. Not in the default stage list.
#   S22 the equal-subtree reduction (backlog item 68): `_full` removes every
#       test whose two subtrees are identical (OBDD rule R2 at every level,
#       exact, no solver; it runs after the build and before the don't-care
#       reduction), `_dag` also walks identical subtrees stored once (R1,
#       memory only, same tests). The census (tree_census.py, 2026-12-16)
#       found R2 changes no tree of the real queries under _skip/_skip_obdd,
#       so the question is time where it fires: the plain tree, _skip on
#       nested/DNF/CNF shapes, and whether solver-free _full_skip comes close
#       to _skip_obdd. Improved engine (every switch and +lit, _nway2i), plus
#       today's baseline (no switch) for the second baseline.
#       S22a the 43 synthetic families where the census saw R2 remove a test
#           (item 39's families, and_*, or_*, share_*, cost_vs_count_*), plus
#           both floor_01s and taxis str_eq_ladder_08 as controls. Configs: the baseline
#           (both engines); the tree _skip_obdd with and without _full, and
#           with _dag; _skip with and without _full; _full alone, with
#           interned strings (_interned_merge_full) and without
#           (minterm_tree_full: atoms independent to the solver, where R2
#           alone reaches the baseline's own short-circuit count). About 1 h 50.
#       S22b the 24 real taxis queries (the only real ones where R2 fires):
#           the baseline (both engines), _skip_obdd with and without _full,
#           and both _full-alone trees. About 55 min.
#       Methods plain, predicate, calib, 3 repeats. Analysis:
#       tests/benchmark/tree_vs_baseline.py <OUT_DIR>. Not in the default
#       stage list.
#   S23 S10/S11's cost questions again, with today's engine (backlog items 45,
#       56, 58, 59): S10 (2026-12-04) found that a shorter path is not always
#       faster (45), that a test's cost depends on its kind on top of a fixed
#       cost per event (56), ~2 ns per decision spent outside the walk (58)
#       and a ~41-65 ns fixed cost per taxis event (59). S11 re-measured them
#       once with the branch walk; since then +lit (item 55), the direct path
#       built like TypePlan (item 65) and _nway2i (item 37) changed the
#       engine. Everything here is in the improved engine with +lit.
#       S10's queries (smart_homes integer families, taxis string and
#       arithmetic families, the real taxis q1/q5/q9, both floor_01s: their
#       P - H is the fixed cost alone) and every and_rare/and_common x4 family
#       plus and_rare x2 (item 45). Configs: the baseline; the tree
#       minterm_tree_interned_merge_skip_obdd in the branch walk and, on the
#       same night, the select walk (_select), so the branch walk's share is
#       measured against this engine; on the AND families also _skip and
#       _obdd in both walks (item 45's pair); and the full tree _nway2i
#       (predicate and calib only: core_bench refuses _nway with the walk
#       methods). Methods predicate, calib, and walk, walk_eval for the
#       trees; 3 repeats; ~50 min. Then hardware counters on S10b's queries
#       if kernel.perf_event_paranoid <= 2 (skipped with a warning
#       otherwise), the baseline included, so its L1d misses per event say
#       whether it pays taxis' fixed cost too (item 59); ~15 min. Analysis:
#       tests/benchmark/decision_cost.py <OUT_DIR> [--then <S11 dir>] (section
#       9 lists each item's numbers, next to the older run's with --then).
#       Not in the default stage list.
#
# Every timing build must be Release (-O3 -DNDEBUG); the script refuses to start
# otherwise. Runs under systemd-inhibit so the machine cannot suspend mid-run.
#
# Machine state (guides/benchmarking/09-replay-decomposition.md, "Drift between
# nights"): on this laptop the clock follows the package temperature, and a run
# started hot was ~8% slower than one started cool. So the script
#   * switches the platform power profile to 'performance' (cooler, steadier
#     clock) through power-profiles-daemon, then checks the firmware value and
#     warns loudly in run_info.txt if it is not 'performance'. The daemon sets
#     the profile *and* the CPUs' energy_performance_preference (EPP), and
#     intel_pstate refuses any EPP but 'performance' (EBUSY) while the CPU
#     governor is 'performance'. So with that governor the daemon can switch
#     *to* performance but not back, and a manual write to platform_profile
#     leaves it out of step (it keeps reporting its own last profile, and its
#     'set performance' is then a no-op). Switch the governor to powersave
#     first, then use powerprofilesctl, then set the governor back:
#       echo powersave | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor
#       powerprofilesctl set performance      # or balanced, after the run
#       echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor
#   * waits before every stage until the package is below COOL_C (60 C, at most
#     COOL_MAX_S seconds) and logs the wait;
#   * logs the machine state (profile, EPP, governors, AC, temperature, load)
#     at the start and at every stage, into run_info.txt;
#   * runs a reference probe (4 fixed queries x 2 strategies, plain chrono)
#     first and last, into probe_start/ and probe_end/: every night's own speed
#     anchor, which decompose.py uses to tell machine drift from a code change.
# tracy_runs.py also records each run's clock and package temperature.
# --no-aslr runs every core_bench under 'setarch -R' (address-space layout
# randomization off for that process only), so every run gets the same memory
# layout. With ASLR on, timings were seen to jump between two levels from one
# process to the next (backlog item 34); each run's manifest row says which
# mode it used (aslr=on/off), and run_info.txt logs it too.

set -euo pipefail
cd "$(dirname "$0")/../.."

SMOKE=0
NO_ASLR=0
OUT=""
COMPARE=""
ATOM_ORDERS=""
STAGES="S0,S1,S2,S3,S4"
ARGS=("$@")
while [ $# -gt 0 ]; do
  case "$1" in
    --smoke) SMOKE=1 ;;
    --stages) shift; STAGES="$1" ;;
    --compare) shift; COMPARE="$1" ;;
    --no-aslr) NO_ASLR=1 ;;
    --atom-orders) shift; ATOM_ORDERS="$1" ;;
    *) OUT="$1" ;;
  esac
  shift
done
set -- "${ARGS[@]}"
want() { [[ ",$STAGES," == *",$1,"* ]]; }
OUT="${OUT:-tests/benchmark/results/overnight/$(date +%Y%m%d)}"

# Re-exec under a sleep/idle/lid inhibitor (only once).
if [ -z "${CORE_OVERNIGHT_INHIBITED:-}" ]; then
  export CORE_OVERNIGHT_INHIBITED=1
  exec systemd-inhibit --what=sleep:idle:handle-lid-switch --who=core_bench \
    --why="CORE overnight benchmark" --mode=block "$0" "$@"
fi

PY=.venv/bin/python
RUNS=tests/benchmark/tracy_runs.py
# Every tracy_runs.py call is written `$PY $RUNS ...` (unquoted), so the flag
# reaches all of them, the probe included.
if [ "$NO_ASLR" = 1 ]; then RUNS="$RUNS --no-aslr"; fi
CONV=tests/benchmark/tracy_to_csv.py
PLAIN=build/Release-opt
PROF=build/Release-opt-prof
FINE=build/Release-opt-prof-fine

for dir in "$PLAIN" "$PROF" "$FINE"; do
  [ -x "$dir/core_bench" ] || { echo "missing $dir/core_bench" >&2; exit 1; }
  grep -q '^CMAKE_BUILD_TYPE:STRING=Release$' "$dir/CMakeCache.txt" \
    || { echo "$dir is not a Release build" >&2; exit 1; }
  grep -q '^CMAKE_CXX_FLAGS_RELEASE:STRING=-O3 -DNDEBUG$' "$dir/CMakeCache.txt" \
    || { echo "$dir does not use -O3 -DNDEBUG" >&2; exit 1; }
done
[ -x build/tracy-tools/bin/tracy-capture ] || { echo "run scripts/build_tracy_tools.sh" >&2; exit 1; }

# The CPUs tracy_runs.py pins core_bench to (its --taskset default).
PINNED="2 4"
COOL_C=60
COOL_MAX_S=600

# The stages run with globbing off (set -f), so the helpers that glob sysfs
# turn it back on for themselves only (local -).
pkg_temp() {
  local - zone
  set +f
  for zone in /sys/class/thermal/thermal_zone*; do
    if [ "$(cat "$zone/type" 2>/dev/null)" = x86_pkg_temp ]; then
      echo $(( $(cat "$zone/temp") / 1000 ))
      return
    fi
  done
  echo "?"
}

env_info() {
  local - cpu epp="" ac=""
  set +f
  for cpu in $PINNED; do
    epp+="cpu$cpu=$(cat /sys/devices/system/cpu/cpu$cpu/cpufreq/energy_performance_preference 2>/dev/null) "
  done
  for supply in /sys/class/power_supply/*; do
    [ "$(cat "$supply/type" 2>/dev/null)" = Mains ] && ac+="$(basename "$supply")=$(cat "$supply/online") "
  done
  echo "  platform_profile=$(cat /sys/firmware/acpi/platform_profile 2>/dev/null)" \
    "ppd=$(powerprofilesctl get 2>/dev/null) epp: $epp" \
    "no_turbo=$(cat /sys/devices/system/cpu/intel_pstate/no_turbo 2>/dev/null)" \
    "ac: $ac pkg_temp=$(pkg_temp)C load=$(cut -d' ' -f1-3 /proc/loadavg)" \
    "uptime_s=$(cut -d' ' -f1 /proc/uptime)" \
    "randomize_va_space=$(cat /proc/sys/kernel/randomize_va_space 2>/dev/null)" \
    "core_bench_aslr=$([ "$NO_ASLR" = 1 ] && echo off || echo on)"
}

# Wait until the package is below COOL_C, at most COOL_MAX_S seconds.
cool_down() {
  local waited=0 temp
  temp=$(pkg_temp)
  while [ "$temp" != "?" ] && [ "$temp" -ge "$COOL_C" ] && [ "$waited" -lt "$COOL_MAX_S" ]; do
    sleep 10
    waited=$((waited + 10))
    temp=$(pkg_temp)
  done
  echo "  cool-down: waited ${waited}s, pkg_temp=${temp}C (target <${COOL_C}C)"
}

mkdir -p "$OUT"
{
  echo "started: $(date -Is)"
  echo "commit: $(git rev-parse HEAD)"
  git status --short
  echo "governors: $(cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor | sort | uniq -c | tr '\n' ' ')"
  # power-profiles-daemon can be out of step with the firmware (after a manual
  # write to platform_profile it still reports its own last profile, and its
  # 'set' is then a no-op), so the firmware value is what gets checked.
  powerprofilesctl set performance 2>&1
  if [ "$(cat /sys/firmware/acpi/platform_profile 2>/dev/null)" = performance ]; then
    echo "platform profile: performance"
  else
    echo "WARNING: platform profile is '$(cat /sys/firmware/acpi/platform_profile 2>/dev/null)'," \
      "not performance; timings will be slower and noisier. Fix (see this script's" \
      "header): governor to powersave, 'powerprofilesctl set performance'," \
      "governor back to performance"
  fi
  env_info
} >> "$OUT/run_info.txt" 2>&1

if [ "$SMOKE" = 1 ]; then
  ITEM23="smart_homes/rep_eq_24.txt smart_homes/thr_ladder_08.txt"
  SYN="smart_homes/rep_eq_0[34].txt"
  SYN_TAXIS="taxis/str_rep_eq_04.txt"
  ITEM33="taxis/arith3d_rep_04.txt smart_homes/rep_arith_single_03.txt"
  ARITHX="taxis/arith3_rep_01.txt taxis/arith3_contra_01.txt"
  R_ARITH=1
  ABL="smart_homes/rep_eq_04.txt taxis/rep_like_single_03.txt"
  ABL_REAL="taxis/q1_any.txt"
  REAL="stocks/q1_*.txt taxis/q1_*.txt"
  S9_SYN="taxis/and_rare_04x2.txt taxis/and_common_04x4.txt"
  S9_REAL="taxis/q1_any.txt"
  S10_SH="smart_homes/eq_never_04.txt smart_homes/eq_ladder_04.txt"
  S10_TX_OTHER="taxis/str_rep_eq_08.txt"
  S10_TX_AND="taxis/and_rare_04x4.txt"
  S10_TX_REAL="taxis/q1_any.txt"
  S10P_SH="smart_homes/eq_never_04.txt"
  S10P_TX="taxis/and_rare_04x4.txt"
  S10P_TX_REAL="taxis/q1_any.txt"
  S15A_SH="smart_homes/eq_ladder_04.txt smart_homes/eq_never_04.txt"
  S15A_TX="taxis/str_eq_ladder_04.txt"
  S15P="smart_homes/eq_never_04.txt"
  EV=20000; FINE_EV=20000; R_CHRONO=1; R_TRACY=1; R_REAL=1; R_DEC=1; R_PROBE=1
  COOL_MAX_S=60
else
  ITEM23="smart_homes/floor_01.txt smart_homes/rep_eq_24.txt smart_homes/eq_ladder_16.txt
          smart_homes/thr_ladder_08.txt smart_homes/worst_mix_16.txt
          smart_homes/late_exit_thr_08.txt smart_homes/late_exit_thr_16.txt
          smart_homes/rep_arith_int_single_24.txt taxis/str_eq_ladder_08.txt"
  SYN="smart_homes/*"
  SYN_TAXIS="taxis/*"
  ITEM33="taxis/arith3d_rep_* taxis/arith3d_ladder_* taxis/rep_like_single_*
          taxis/str_rep_eq_* taxis/floor_01.txt smart_homes/rep_arith_single_*
          smart_homes/rep_arith_int_single_* smart_homes/floor_01.txt"
  ARITHX="taxis/arith1_rep_0[18].txt taxis/arith2_rep_0[18].txt taxis/arith3_rep_0[18].txt
          taxis/arith5_rep_0[18].txt taxis/arith3d_rep_01.txt taxis/arith3d_rep_08.txt
          taxis/arith3_contra_01.txt taxis/arith3_taut_01.txt taxis/arith3_ladder_rare_*
          taxis/arith3_ladder_0[48].txt taxis/arith3_ladder_16.txt taxis/floor_01.txt"
  R_ARITH=5
  ABL="smart_homes/floor_01.txt smart_homes/control_eq_01.txt smart_homes/rep_eq_04.txt
       smart_homes/rep_eq_24.txt smart_homes/rep_eq_200.txt smart_homes/eq_ladder_16.txt
       smart_homes/thr_ladder_24.txt smart_homes/late_exit_thr_08.txt
       taxis/arith3_rep_24.txt taxis/arith3d_rep_08.txt taxis/str_rep_eq_16.txt
       taxis/rep_like_single_08.txt"
  ABL_REAL="taxis/q1_any.txt taxis/q7_any.txt stocks/q1_any.txt stocks/q5_any.txt
            stocks/q10_any.txt smart_homes/q1_any.txt smart_homes/q10_any.txt"
  REAL="stocks/* smart_homes/* taxis/*"
  S9_SYN="taxis/and_* taxis/floor_01.txt taxis/str_eq_ladder_08.txt
          taxis/arith3_rep_08.txt"
  S9_REAL="taxis/*"
  S10_SH="smart_homes/floor_01.txt smart_homes/rep_eq_04.txt smart_homes/rep_eq_16.txt
          smart_homes/rep_eq_50.txt smart_homes/rep_eq_100.txt smart_homes/rep_eq_200.txt
          smart_homes/thr_ladder_08.txt smart_homes/thr_ladder_24.txt
          smart_homes/eq_ladder_04.txt smart_homes/eq_ladder_08.txt smart_homes/eq_ladder_16.txt
          smart_homes/eq_ladder_04_guard.txt smart_homes/eq_ladder_08_guard.txt
          smart_homes/eq_ladder_16_guard.txt smart_homes/eq_never_04.txt
          smart_homes/eq_never_08.txt smart_homes/eq_never_16.txt
          smart_homes/worst_mix_08.txt smart_homes/worst_mix_16.txt"
  S10_TX_OTHER="taxis/floor_01.txt taxis/str_rep_eq_08.txt taxis/str_rep_eq_24.txt
                taxis/arith3_rep_04.txt taxis/arith3_rep_24.txt taxis/arith3d_ladder_04.txt
                taxis/arith3d_ladder_08.txt"
  S10_TX_AND="taxis/and_rare_04x4.txt taxis/and_rare_08x4.txt taxis/and_common_08x4.txt"
  S10_TX_REAL="taxis/q1_any.txt taxis/q5_any.txt taxis/q9_any.txt"
  S10P_SH="smart_homes/floor_01.txt smart_homes/rep_eq_16.txt smart_homes/eq_ladder_16.txt
           smart_homes/eq_never_16.txt smart_homes/thr_ladder_24.txt
           smart_homes/worst_mix_16.txt"
  S10P_TX="taxis/str_rep_eq_24.txt taxis/and_rare_08x4.txt taxis/and_common_08x4.txt"
  S10P_TX_REAL="taxis/q1_any.txt"
  S15A_SH="smart_homes/eq_ladder_* smart_homes/eq_never_* smart_homes/control_*
           smart_homes/mix_* smart_homes/worst_mix_* smart_homes/floor_01.txt"
  S15A_TX="taxis/str_eq_ladder_* taxis/and_* taxis/str_rep_eq_* taxis/floor_01.txt"
  S15P="smart_homes/eq_never_16.txt smart_homes/eq_ladder_04.txt
        smart_homes/eq_ladder_16.txt taxis/str_eq_ladder_16.txt"
  EV=0; FINE_EV=200000; R_CHRONO=5; R_TRACY=3; R_REAL=3; R_DEC=3; R_PROBE=3
fi
# smart_homes q3_none/q4_none: 7.85/6.67 GB of expected output, excluded like tests/e2e.
REAL_EXCLUDE="smart_homes/q3_none.txt smart_homes/q4_none.txt"

# Real queries whose time is nearly all output enumeration (S8b leaves them out).
REAL_HEAVY="smart_homes/q2_none.txt smart_homes/q5_none.txt stocks/q3_none.txt
            stocks/other-q4_none.txt"
# S7's own queries, which S8c leaves out.
S7_ONLY="taxis/arith1_rep_01.txt taxis/arith1_rep_08.txt taxis/arith2_rep_01.txt
         taxis/arith2_rep_08.txt taxis/arith3_rep_01.txt taxis/arith5_rep_01.txt
         taxis/arith5_rep_08.txt taxis/arith3d_rep_01.txt taxis/arith3_contra_01.txt
         taxis/arith3_taut_01.txt taxis/arith3_ladder_rare_04.txt
         taxis/arith3_ladder_rare_08.txt taxis/arith3_ladder_rare_16.txt"
ALL="+fold+ref+weak"  # every engine switch

# Fixed reference set for the probe (do not change it: its whole point is to be
# the same every night). Four shapes: the floor, one equality, a threshold
# ladder, repeated equalities.
PROBE="smart_homes/floor_01.txt smart_homes/control_eq_01.txt
       smart_homes/thr_ladder_08.txt smart_homes/rep_eq_04.txt"
# The probe's strategies are pinned too: minterm_tree_select is the walk the
# probe ran as plain `minterm_tree` until 2026-12-04, when the default became
# the branch walk (decompose.py's probe_speed treats the two names as one).
PROBE_STRATEGIES="baseline minterm_tree_select"

stage() {
  { cool_down; echo "=== $1 $(date -Is)"; env_info; } 2>&1 | tee -a "$OUT/run_info.txt"
}

probe() {
  stage "probe ($1)"
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $PROBE --repeats $R_PROBE \
    --strategies $PROBE_STRATEGIES --max-events $EV --out-dir "$OUT/probe_$1" \
    >> "$OUT/probe.log" 2>&1
}

# From here on: a failed stage is logged but must not stop the rest of the night,
# and dataset/* patterns are globbed by tracy_runs.py, not by the shell.
set +e
set -f

probe start

if want S0; then
  stage "S0 item 23"
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $ITEM23 --repeats $R_CHRONO \
    --max-events $EV --out-dir "$OUT/s0_item23_chrono" >> "$OUT/s0_chrono.log" 2>&1
  $PY $RUNS --mode chrono --method split --build-dir $PLAIN --queries $ITEM23 \
    --repeats $R_CHRONO --max-events $EV --out-dir "$OUT/s0_item23_split" \
    >> "$OUT/s0_split.log" 2>&1
  $PY $RUNS --mode tracy --build-dir $PROF --queries $ITEM23 --repeats $R_CHRONO \
    --max-events $EV --export-and-delete --out-dir "$OUT/s0_item23_tracy" \
    >> "$OUT/s0_tracy.log" 2>&1
  $PY $CONV "$OUT/s0_item23_tracy" --chrono-dir "$OUT/s0_item23_chrono" \
    > "$OUT/s0_convert.log" 2>&1
fi

if want S1; then
  stage "S1 synthetic corpus, chrono"
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $SYN --repeats $R_CHRONO \
    --max-events $EV --out-dir "$OUT/s1_corpus_chrono" >> "$OUT/s1.log" 2>&1
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $SYN_TAXIS \
    --strategies baseline minterm_tree minterm_tree_interned --repeats $R_CHRONO \
    --max-events $EV --out-dir "$OUT/s1_corpus_chrono" >> "$OUT/s1.log" 2>&1
fi

if want S2; then
  stage "S2 synthetic corpus, Tracy coarse"
  $PY $RUNS --mode tracy --build-dir $PROF --queries $SYN --repeats $R_TRACY \
    --max-events $EV --export-and-delete --out-dir "$OUT/s2_corpus_tracy" >> "$OUT/s2.log" 2>&1
  $PY $RUNS --mode tracy --build-dir $PROF --queries $SYN_TAXIS \
    --strategies baseline minterm_tree minterm_tree_interned --repeats $R_TRACY \
    --max-events $EV --export-and-delete --out-dir "$OUT/s2_corpus_tracy" >> "$OUT/s2.log" 2>&1
  $PY $CONV "$OUT/s2_corpus_tracy" --chrono-dir "$OUT/s1_corpus_chrono" \
    > "$OUT/s2_convert.log" 2>&1
fi

if want S3; then
  stage "S3 synthetic corpus, Tracy fine (op counts)"
  $PY $RUNS --mode tracy --build-dir $FINE --queries $SYN $SYN_TAXIS --repeats 1 \
    --max-events $FINE_EV --export-and-delete --out-dir "$OUT/s3_corpus_fine" >> "$OUT/s3.log" 2>&1
  $PY $CONV "$OUT/s3_corpus_fine" > "$OUT/s3_convert.log" 2>&1
fi

if want S4; then
  stage "S4 real queries, chrono"
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE --strategies baseline minterm_tree minterm_tree_interned \
    --repeats $R_REAL --max-events $EV --out-dir "$OUT/s4_real_chrono" \
    >> "$OUT/s4_chrono.log" 2>&1
  stage "S4 real queries, Tracy coarse"
  $PY $RUNS --mode tracy --build-dir $PROF --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE --strategies baseline minterm_tree minterm_tree_interned \
    --repeats 1 --max-events $EV --export-and-delete --out-dir "$OUT/s4_real_tracy" \
    >> "$OUT/s4_tracy.log" 2>&1
  $PY $CONV "$OUT/s4_real_tracy" --chrono-dir "$OUT/s4_real_chrono" \
    > "$OUT/s4_convert.log" 2>&1
fi

if want S5; then
  DEC="plain predicate replay replay_no_out calib"
  DECOMPOSE=tests/benchmark/decompose.py
  # Cross-checks only when an earlier run's directories exist.
  cmp_args() {
    local args=()
    [ -n "$COMPARE" ] && [ -f "$COMPARE/$1/manifest.csv" ] && args+=(--compare-chrono "$COMPARE/$1")
    [ -n "$COMPARE" ] && [ -f "$COMPARE/$2/tracy_phases.csv" ] && args+=(--compare-tracy "$COMPARE/$2")
    echo "${args[@]}"
  }
  stage "S5 replay decomposition, synthetic corpus"
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $SYN --methods $DEC \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s5_corpus_decomp" >> "$OUT/s5.log" 2>&1
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $SYN_TAXIS --methods $DEC \
    --strategies baseline minterm_tree minterm_tree_interned --repeats $R_DEC \
    --max-events $EV --out-dir "$OUT/s5_corpus_decomp" >> "$OUT/s5.log" 2>&1
  $PY $DECOMPOSE "$OUT/s5_corpus_decomp" $(cmp_args s1_corpus_chrono s2_corpus_tracy) \
    > "$OUT/s5_corpus_decompose.log" 2>&1
  stage "S5 replay decomposition, real queries"
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE --strategies baseline minterm_tree --methods $DEC \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s5_real_decomp" >> "$OUT/s5.log" 2>&1
  $PY $DECOMPOSE "$OUT/s5_real_decomp" $(cmp_args s4_real_chrono s4_real_tracy) \
    > "$OUT/s5_real_decompose.log" 2>&1
fi

if want S6; then
  DEC="plain predicate replay replay_no_out calib"
  DECOMPOSE=tests/benchmark/decompose.py
  stage "S6a item 33, opaque families"
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $ITEM33 --methods $DEC \
    --strategies baseline minterm_tree minterm_tree_merge minterm_tree_interned_merge \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s6_item33_decomp" >> "$OUT/s6.log" 2>&1
  $PY $DECOMPOSE "$OUT/s6_item33_decomp" > "$OUT/s6_item33_decompose.log" 2>&1
  stage "S6b real queries, every switch"
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE --strategies baseline minterm_tree minterm_tree_interned_merge \
    --methods $DEC --repeats $R_DEC --max-events $EV --out-dir "$OUT/s6_real_decomp" \
    >> "$OUT/s6.log" 2>&1
  $PY $DECOMPOSE "$OUT/s6_real_decomp" > "$OUT/s6_real_decompose.log" 2>&1
fi

if want S7; then
  DEC="plain predicate replay replay_no_out calib"
  DECOMPOSE=tests/benchmark/decompose.py
  stage "S7 arithmetic complexity isolation"
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $ARITHX --methods $DEC \
    --strategies baseline baseline$ALL minterm_tree minterm_tree$ALL \
    --repeats $R_ARITH --max-events $EV \
    --out-dir "$OUT/s7_arith_decomp" >> "$OUT/s7.log" 2>&1
  $PY $DECOMPOSE "$OUT/s7_arith_decomp" > "$OUT/s7_arith_decompose.log" 2>&1
fi

if want S8a; then
  DEC="plain predicate replay replay_no_out calib"
  DECOMPOSE=tests/benchmark/decompose.py
  CONFIGS=""
  for sw in "" +fold +ref +weak +fold+ref $ALL; do
    # The tree S13 reports (branch walk + short-circuit), so the switch shares
    # match the headline tables; the S8 night (2026-12-01) used plain _merge.
    CONFIGS="$CONFIGS baseline$sw minterm_tree_interned_merge_skip_obdd$sw"
  done
  stage "S8a engine switches, ablation"
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $ABL --methods $DEC \
    --strategies $CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s8a_ablation_decomp" >> "$OUT/s8a.log" 2>&1
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $ABL_REAL \
    --methods $DEC --strategies $CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s8a_ablation_real_decomp" >> "$OUT/s8a.log" 2>&1
  $PY $DECOMPOSE "$OUT/s8a_ablation_decomp" > "$OUT/s8a_decompose.log" 2>&1
  $PY $DECOMPOSE "$OUT/s8a_ablation_real_decomp" > "$OUT/s8a_real_decompose.log" 2>&1
fi

if want S8b; then
  DEC="plain predicate replay replay_no_out calib"
  DECOMPOSE=tests/benchmark/decompose.py
  stage "S8b engine switches, real queries"
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE $REAL_HEAVY --methods $DEC --strategies baseline baseline$ALL \
    minterm_tree_interned_merge minterm_tree_interned_merge$ALL --repeats $R_DEC \
    --max-events $EV --out-dir "$OUT/s8b_real_decomp" >> "$OUT/s8b.log" 2>&1
  $PY $DECOMPOSE "$OUT/s8b_real_decomp" > "$OUT/s8b_decompose.log" 2>&1
fi

if want S8c; then
  DEC="plain predicate replay replay_no_out calib"
  DECOMPOSE=tests/benchmark/decompose.py
  stage "S8c engine switches, synthetic corpus"
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $SYN $SYN_TAXIS --exclude $S7_ONLY \
    --methods $DEC --strategies baseline baseline$ALL minterm_tree_interned_merge \
    minterm_tree_interned_merge$ALL --repeats $R_DEC --max-events $EV --out-dir "$OUT/s8c_corpus_decomp" \
    >> "$OUT/s8c.log" 2>&1
  $PY $DECOMPOSE "$OUT/s8c_corpus_decomp" > "$OUT/s8c_decompose.log" 2>&1
fi

if want S9; then
  DEC="plain predicate replay replay_no_out calib"
  DECOMPOSE=tests/benchmark/decompose.py
  T=minterm_tree_interned_merge
  CONFIGS="baseline$ALL $T$ALL ${T}_skip$ALL ${T}_obdd$ALL ${T}_skip_obdd$ALL
           baseline $T ${T}_skip_obdd"
  stage "S9 short-circuit, AND families and controls"
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $S9_SYN --methods $DEC \
    --strategies $CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s9_and_decomp" >> "$OUT/s9.log" 2>&1
  stage "S9 short-circuit, real taxis queries"
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $S9_REAL \
    --methods $DEC --strategies $CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s9_real_decomp" >> "$OUT/s9.log" 2>&1
  $PY $DECOMPOSE "$OUT/s9_and_decomp" > "$OUT/s9_and_decompose.log" 2>&1
  $PY $DECOMPOSE "$OUT/s9_real_decomp" > "$OUT/s9_real_decompose.log" 2>&1
fi

if want S10a || want S10b || want S11; then
  DEC="plain predicate replay replay_no_out calib"
  DECOMPOSE=tests/benchmark/decompose.py
  T=minterm_tree_interned_merge
  # The four layouts of item 26. Named explicitly: until 2026-12-04 the select
  # walk (_select, PointerDirectEval) was the default and S10 ran it with no
  # suffix; since then no suffix means the branch walk (_branch, item 53).
  layouts() { for l in _checked _select _array _array_implicit; do echo "$1$l${2:-}"; done; }
  # run_s10 <out subdir> <query-dir> <methods> <queries...> -- <strategies...>
  run_s10() {
    local sub="$1" qdir="$2" methods="$3"; shift 3
    local queries=() strategies=()
    while [ "$1" != "--" ]; do queries+=("$1"); shift; done; shift
    strategies=("$@")
    $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir "$qdir" --queries "${queries[@]}" \
      --methods $methods --strategies "${strategies[@]}" --repeats $R_DEC \
      --max-events $EV $S10_EXTRA --out-dir "$OUT/$sub" >> "$OUT/${S10_LOG:-s10.log}" 2>&1
  }
fi

if want S10a; then
  S10_EXTRA=""
  SH_TREES="$(layouts $T) $(layouts $T $ALL)"
  TX_TREES="$(layouts $T $ALL)"
  AND_TREES="$TX_TREES $(layouts ${T}_skip $ALL) ${T}_obdd_select$ALL"
  stage "S10a layouts, smart_homes, both regimes"
  run_s10 s10a_sh_decomp queries_optimization "$DEC" $S10_SH -- \
    baseline baseline$ALL $SH_TREES
  run_s10 s10a_sh_walk queries_optimization "walk walk_eval" $S10_SH -- $SH_TREES
  stage "S10a layouts, taxis, every switch"
  run_s10 s10a_tx_decomp queries_optimization "$DEC" $S10_TX_OTHER -- \
    baseline$ALL $TX_TREES
  run_s10 s10a_tx_decomp queries_optimization "$DEC" $S10_TX_AND -- \
    baseline$ALL $AND_TREES
  run_s10 s10a_tx_walk queries_optimization "walk walk_eval" $S10_TX_OTHER -- $TX_TREES
  run_s10 s10a_tx_walk queries_optimization "walk walk_eval" $S10_TX_AND -- $AND_TREES
  run_s10 s10a_txreal_decomp queries "$DEC" $S10_TX_REAL -- baseline$ALL $AND_TREES
  run_s10 s10a_txreal_walk queries "walk walk_eval" $S10_TX_REAL -- $AND_TREES
  for d in s10a_sh_decomp s10a_tx_decomp s10a_txreal_decomp; do
    $PY $DECOMPOSE "$OUT/$d" > "$OUT/${d}ose.log" 2>&1 || true
  done
fi

if want S10b; then
  PARANOID=$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo 99)
  if [ "$PARANOID" -gt 2 ] || ! command -v perf > /dev/null; then
    echo "WARNING: S10b skipped: kernel.perf_event_paranoid is $PARANOID (needs <= 2:" \
      "sudo sysctl kernel.perf_event_paranoid=2) or perf is missing" \
      | tee -a "$OUT/run_info.txt"
  else
    S10_EXTRA="--perf"
    P_TREES="${T}_select$ALL ${T}_array_implicit$ALL"
    P_AND_TREES="$P_TREES ${T}_skip_select$ALL ${T}_obdd_select$ALL"
    stage "S10b hardware counters"
    run_s10 s10b_perf queries_optimization "predicate calib" $S10P_SH -- baseline$ALL $P_TREES
    run_s10 s10b_perf queries_optimization "walk walk_eval" $S10P_SH -- $P_TREES
    run_s10 s10b_perf queries_optimization "predicate calib" $S10P_TX -- baseline$ALL $P_AND_TREES
    run_s10 s10b_perf queries_optimization "walk walk_eval" $S10P_TX -- $P_AND_TREES
    run_s10 s10b_perf_real queries "predicate calib" $S10P_TX_REAL -- baseline$ALL $P_AND_TREES
    run_s10 s10b_perf_real queries "walk walk_eval" $S10P_TX_REAL -- $P_AND_TREES
  fi
fi

if want S11; then
  S10_EXTRA=""
  S10_LOG=s11.log
  # The select walk named explicitly (_select): no suffix is the branch walk
  # since 2026-12-04, so it would compare the branch walk with itself.
  B=_branch
  S=_select
  SH_TREES="$T$S $T$B $T$S$ALL $T$B$ALL"
  TX_TREES="$T$S$ALL $T$B$ALL"
  AND_TREES="$TX_TREES ${T}_skip$S$ALL ${T}_skip$B$ALL"
  RARE_TREES="${T}_obdd$S$ALL ${T}_obdd$B$ALL"
  S11_RARE=$(echo $S10_TX_AND | tr ' ' '\n' | grep and_rare | tr '\n' ' ')
  stage "S11 branch walk, smart_homes, both regimes"
  run_s10 s11_sh_decomp queries_optimization "$DEC" $S10_SH -- \
    baseline baseline$ALL $SH_TREES
  run_s10 s11_sh_walk queries_optimization "walk walk_eval" $S10_SH -- $SH_TREES
  stage "S11 branch walk, taxis, every switch"
  run_s10 s11_tx_decomp queries_optimization "$DEC" $S10_TX_OTHER -- baseline$ALL $TX_TREES
  run_s10 s11_tx_decomp queries_optimization "$DEC" $S10_TX_AND -- baseline$ALL $AND_TREES
  run_s10 s11_tx_decomp queries_optimization "$DEC" $S11_RARE -- $RARE_TREES
  run_s10 s11_tx_walk queries_optimization "walk walk_eval" $S10_TX_OTHER -- $TX_TREES
  run_s10 s11_tx_walk queries_optimization "walk walk_eval" $S10_TX_AND -- $AND_TREES
  run_s10 s11_tx_walk queries_optimization "walk walk_eval" $S11_RARE -- $RARE_TREES
  run_s10 s11_txreal_decomp queries "$DEC" $S10_TX_REAL -- baseline$ALL $AND_TREES
  run_s10 s11_txreal_walk queries "walk walk_eval" $S10_TX_REAL -- $AND_TREES
  for d in s11_sh_decomp s11_tx_decomp s11_txreal_decomp; do
    $PY $DECOMPOSE "$OUT/$d" > "$OUT/${d}ose.log" 2>&1 || true
  done
  PARANOID=$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo 99)
  if [ "$PARANOID" -gt 2 ] || ! command -v perf > /dev/null; then
    echo "WARNING: S11's counters skipped: kernel.perf_event_paranoid is $PARANOID" \
      "(needs <= 2: sudo sysctl kernel.perf_event_paranoid=2) or perf is missing" \
      | tee -a "$OUT/run_info.txt"
  else
    S10_EXTRA="--perf"
    P_TREES="$T$S$ALL $T$B$ALL"
    P_AND_TREES="$P_TREES ${T}_skip$S$ALL ${T}_skip$B$ALL ${T}_obdd$S$ALL ${T}_obdd$B$ALL"
    stage "S11 hardware counters"
    run_s10 s11_perf queries_optimization "predicate calib walk walk_eval" $S10P_SH -- $P_TREES
    run_s10 s11_perf queries_optimization "predicate calib walk walk_eval" $S10P_TX -- \
      $P_AND_TREES
    run_s10 s11_perf_real queries "predicate calib walk walk_eval" $S10P_TX_REAL -- \
      $P_AND_TREES
  fi
  $PY tests/benchmark/decision_cost.py "$OUT" > "$OUT/s11_decision_cost.log" 2>&1 || true
fi

if want S12; then
  S12_METHODS="plain predicate calib"
  T12="minterm_tree_interned_merge"
  stage "S12 branch walk vs the improved engine, real queries"
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE $REAL_HEAVY --methods $S12_METHODS \
    --strategies baseline$ALL $T12$ALL --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s12_real" >> "$OUT/s12.log" 2>&1
  stage "S12 branch walk vs the improved engine, synthetic corpus"
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $SYN $SYN_TAXIS --exclude $S7_ONLY \
    --methods $S12_METHODS --strategies baseline$ALL $T12$ALL ${T12}_select$ALL \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s12_syn" >> "$OUT/s12.log" 2>&1
fi

if want S13; then
  DEC="plain predicate replay replay_no_out calib"
  DECOMPOSE=tests/benchmark/decompose.py
  # The best tree today: branch walk (the default layout) plus short-circuit.
  T13="minterm_tree_interned_merge_skip_obdd"
  S13_CONFIGS="baseline baseline$ALL $T13 $T13$ALL"
  stage "S13 both baselines, real queries (S8b again)"
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE $REAL_HEAVY --methods $DEC --strategies $S13_CONFIGS \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s13_real_decomp" >> "$OUT/s13.log" 2>&1
  $PY $DECOMPOSE "$OUT/s13_real_decomp" > "$OUT/s13_real_decompose.log" 2>&1
  stage "S13 both baselines, synthetic corpus (S8c again)"
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $SYN $SYN_TAXIS --exclude $S7_ONLY \
    --methods $DEC --strategies $S13_CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s13_corpus_decomp" >> "$OUT/s13.log" 2>&1
  $PY $DECOMPOSE "$OUT/s13_corpus_decomp" > "$OUT/s13_corpus_decompose.log" 2>&1
fi

if want S14a || want S14b || want S14c; then
  T14="minterm_tree_interned_merge_skip_obdd"
  LIT="$ALL+lit"  # +lit refines +weak, so it always comes with every switch
  # run_s14 <out subdir> <query-dir> <methods> <extra args> <queries...> -- <strategies...>
  run_s14() {
    local sub="$1" qdir="$2" methods="$3" extra="$4"; shift 4
    local queries=() strategies=()
    while [ "$1" != "--" ]; do queries+=("$1"); shift; done; shift
    strategies=("$@")
    # shellcheck disable=SC2086  # $extra is a list of flags (or empty)
    $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir "$qdir" --queries "${queries[@]}" \
      --methods $methods --strategies "${strategies[@]}" --repeats $R_DEC \
      --max-events $EV $extra --out-dir "$OUT/$sub" >> "$OUT/s14.log" 2>&1
  }
fi

if want S14a; then
  S14A_ALL="baseline$ALL baseline$LIT $T14$ALL $T14$LIT"
  S14A_TREES="$T14$ALL $T14$LIT"
  stage "S14a +lit, the cost of one test"
  run_s14 s14a_sh queries_optimization "predicate calib" "" $S10_SH -- $S14A_ALL
  run_s14 s14a_sh queries_optimization "walk_eval" "" $S10_SH -- $S14A_TREES
  run_s14 s14a_tx queries_optimization "predicate calib" "" $S10_TX_OTHER $S10_TX_AND -- \
    $S14A_ALL
  run_s14 s14a_tx queries_optimization "walk_eval" "" $S10_TX_OTHER $S10_TX_AND -- \
    $S14A_TREES
  PARANOID=$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo 99)
  if [ "$PARANOID" -gt 2 ] || ! command -v perf > /dev/null; then
    echo "WARNING: S14a's counters skipped: kernel.perf_event_paranoid is $PARANOID" \
      "(needs <= 2: sudo sysctl kernel.perf_event_paranoid=2) or perf is missing" \
      | tee -a "$OUT/run_info.txt"
  else
    stage "S14a +lit, hardware counters"
    run_s14 s14a_perf queries_optimization "predicate calib" "--perf" $S10P_SH $S10P_TX -- \
      $S14A_ALL
    run_s14 s14a_perf queries_optimization "walk_eval" "--perf" $S10P_SH $S10P_TX -- \
      $S14A_TREES
    run_s14 s14a_perf_real queries "predicate calib" "--perf" $S10P_TX_REAL -- $S14A_ALL
    run_s14 s14a_perf_real queries "walk_eval" "--perf" $S10P_TX_REAL -- $S14A_TREES
  fi
fi

if want S14b || want S14c; then
  S14_CONFIGS="baseline baseline$ALL baseline$LIT $T14$ALL $T14$LIT"
  S14_METHODS="plain predicate calib"
fi

if want S14b; then
  stage "S14b +lit, real queries"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE $REAL_HEAVY --methods $S14_METHODS --strategies $S14_CONFIGS \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s14_real" >> "$OUT/s14.log" 2>&1
fi

if want S14c; then
  stage "S14c +lit, synthetic corpus"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $SYN $SYN_TAXIS --exclude $S7_ONLY \
    --methods $S14_METHODS --strategies $S14_CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s14_syn" >> "$OUT/s14.log" 2>&1
fi

if want S15a || want S15b || want S15c || want S16a || want S16b || want S16c; then
  T15="minterm_tree_interned_merge_skip_obdd"
  LIT15="$ALL+lit"  # the switch needs CompareWithConstant atoms, i.e. +weak+lit
  S15_CONFIGS="baseline baseline$LIT15 $T15$LIT15 ${T15}_nway2$LIT15 ${T15}_nway4$LIT15"
  # S16 (item 37's follow-up): _nway2 against the integer-only _nway2i.
  S16_CONFIGS="baseline$LIT15 $T15$LIT15 ${T15}_nway2$LIT15 ${T15}_nway2i$LIT15"
  S15_METHODS="plain predicate calib"
  # run_s15 <out subdir> <query-dir> <methods> <extra args> <queries...>, with
  # the configs in $SW_CONFIGS and the log in $SW_LOG (S15's unless S16 sets
  # them).
  SW_CONFIGS="$S15_CONFIGS"
  SW_LOG="$OUT/s15.log"
  run_s15() {
    local sub="$1" qdir="$2" methods="$3" extra="$4"; shift 4
    # shellcheck disable=SC2086  # $methods, $extra and $SW_CONFIGS are lists
    $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir "$qdir" --queries "$@" \
      --methods $methods --strategies $SW_CONFIGS --repeats $R_DEC \
      --max-events $EV $extra --out-dir "$OUT/$sub" >> "$SW_LOG" 2>&1
  }
fi

if want S15a; then
  stage "S15a equality switch, target families"
  # shellcheck disable=SC2086
  run_s15 s15a_syn queries_optimization "$S15_METHODS" "" $S15A_SH $S15A_TX
  PARANOID=$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo 99)
  if [ "$PARANOID" -gt 2 ] || ! command -v perf > /dev/null; then
    echo "WARNING: S15a's counters skipped: kernel.perf_event_paranoid is $PARANOID" \
      "(needs <= 2: sudo sysctl kernel.perf_event_paranoid=2) or perf is missing" \
      | tee -a "$OUT/run_info.txt"
  else
    stage "S15a equality switch, hardware counters"
    # shellcheck disable=SC2086
    run_s15 s15a_perf queries_optimization "predicate calib" "--perf" $S15P
  fi
fi

if want S15b; then
  stage "S15b equality switch, real queries"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE $REAL_HEAVY --methods $S15_METHODS --strategies $S15_CONFIGS \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s15_real" >> "$OUT/s15.log" 2>&1
fi

if want S15c; then
  stage "S15c equality switch, synthetic corpus"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $SYN $SYN_TAXIS --exclude $S7_ONLY \
    --methods $S15_METHODS --strategies $S15_CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s15_syn" >> "$OUT/s15.log" 2>&1
fi

if want S16a || want S16b || want S16c; then
  SW_CONFIGS="$S16_CONFIGS"
  SW_LOG="$OUT/s16.log"
fi

if want S16a; then
  stage "S16a integer-only equality switch, target families"
  # shellcheck disable=SC2086
  run_s15 s16a_syn queries_optimization "$S15_METHODS" "" $S15A_SH $S15A_TX
  PARANOID=$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo 99)
  if [ "$PARANOID" -gt 2 ] || ! command -v perf > /dev/null; then
    echo "WARNING: S16a's counters skipped: kernel.perf_event_paranoid is $PARANOID" \
      "(needs <= 2: sudo sysctl kernel.perf_event_paranoid=2) or perf is missing" \
      | tee -a "$OUT/run_info.txt"
  else
    stage "S16a integer-only equality switch, hardware counters"
    # shellcheck disable=SC2086
    run_s15 s16a_perf queries_optimization "predicate calib" "--perf" $S15P
  fi
fi

if want S16b; then
  stage "S16b integer-only equality switch, real queries"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE $REAL_HEAVY --methods $S15_METHODS --strategies $S16_CONFIGS \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s16_real" >> "$OUT/s16.log" 2>&1
fi

if want S16c; then
  stage "S16c integer-only equality switch, synthetic corpus"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $SYN $SYN_TAXIS --exclude $S7_ONLY \
    --methods $S15_METHODS --strategies $S16_CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s16_syn" >> "$OUT/s16.log" 2>&1
fi

if want S17a || want S17b || want S17c; then
  if [ -z "$ATOM_ORDERS" ] || [ ! -d "$ATOM_ORDERS" ]; then
    echo "S17 needs --atom-orders DIR (written by tests/benchmark/order_search.py)" >&2
    exit 1
  fi
  T17="minterm_tree_interned_merge_skip_obdd_nway2i"
  LIT17="$ALL+lit"
  S17_TAGS="${S17_TAGS:-T C O}"
  S17_CONFIGS="baseline$LIT17 $T17$LIT17"
  for tag in $S17_TAGS; do S17_CONFIGS="$S17_CONFIGS ${T17}_ord$tag$LIT17"; done
  S17_METHODS="plain predicate calib"
  S17_ORD="--atom-order-dir $ATOM_ORDERS"
  if [ "$SMOKE" = 1 ]; then
    S17A="taxis/cost_vs_count_02.txt smart_homes/worst_mix_03.txt"
    S17P="taxis/cost_vs_count_02.txt"
  else
    S17A="taxis/and_* taxis/str_eq_ladder_* taxis/cost_vs_count_* smart_homes/worst_mix_*
          smart_homes/mix_* smart_homes/thr_ladder_* smart_homes/late_exit_thr_*
          smart_homes/eq_ladder_16.txt"
    S17P="taxis/cost_vs_count_06.txt taxis/and_common_08x4.txt smart_homes/worst_mix_16.txt"
  fi
fi

if want S17a; then
  stage "S17a atom order, target families"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $S17A $S17_ORD \
    --methods $S17_METHODS --strategies $S17_CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s17a_syn" >> "$OUT/s17.log" 2>&1
  PARANOID=$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo 99)
  if [ "$PARANOID" -gt 2 ] || ! command -v perf > /dev/null; then
    echo "WARNING: S17a's counters skipped: kernel.perf_event_paranoid is $PARANOID" \
      | tee -a "$OUT/run_info.txt"
  else
    stage "S17a atom order, hardware counters"
    # shellcheck disable=SC2086
    $PY $RUNS --mode chrono --build-dir $PLAIN --queries $S17P $S17_ORD --perf \
      --methods predicate calib --strategies $S17_CONFIGS --repeats $R_DEC --max-events $EV \
      --out-dir "$OUT/s17a_perf" >> "$OUT/s17.log" 2>&1
  fi
fi

if want S17b; then
  stage "S17b atom order, real queries"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL $S17_ORD \
    --exclude $REAL_EXCLUDE $REAL_HEAVY --methods $S17_METHODS --strategies $S17_CONFIGS \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s17_real" >> "$OUT/s17.log" 2>&1
fi

if want S17c; then
  stage "S17c atom order, real queries, today's engine"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL $S17_ORD \
    --exclude $REAL_EXCLUDE $REAL_HEAVY --methods $S17_METHODS \
    --strategies baseline $T17 ${T17}_ordT --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s17_today" >> "$OUT/s17.log" 2>&1
fi

if want S18a || want S18b; then
  M18="minterm_tree_interned_merge"
  LIT18="$ALL+lit"
  S18_CONFIGS="baseline$LIT18 ${M18}_nway2i$LIT18 ${M18}_skip_nway2i$LIT18
               ${M18}_obdd_nway2i$LIT18 ${M18}_skip_obdd_nway2i$LIT18
               baseline ${M18}_skip_obdd_nway2i"
  S18_METHODS="plain predicate calib"
  if [ "$SMOKE" = 1 ]; then
    S18A="taxis/nest_04_d3.txt taxis/cnf_rare_04x2x2.txt"
    S18B="smart_homes/dnf_rare_04x2x2.txt"
  else
    S18A="taxis/or_* taxis/dnf_* taxis/cnf_* taxis/nest_* taxis/share_* taxis/indep_*
          taxis/and_rare_04x4.txt taxis/and_common_04x4.txt taxis/floor_01.txt
          taxis/str_eq_ladder_08.txt"
    S18B="smart_homes/dnf_* smart_homes/cnf_* smart_homes/share_*"
  fi
fi

if want S18a; then
  stage "S18a complex predicates, taxis"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $S18A \
    --methods $S18_METHODS --strategies $S18_CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s18a_taxis" >> "$OUT/s18.log" 2>&1
fi

if want S18b; then
  stage "S18b complex predicates, smart_homes"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $S18B \
    --methods $S18_METHODS --strategies $S18_CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s18b_homes" >> "$OUT/s18.log" 2>&1
fi

if want S19a || want S19b; then
  M19="minterm_tree_interned_merge"
  LIT19="$ALL+lit"
  S19_SPLIT="${S19_SPLIT:-_pred}"
  S19A_CONFIGS="baseline$LIT19 ${M19}_skip_obdd_nway2i$LIT19 ${M19}_pred_nway2i$LIT19
                ${M19}_hyb_skip_obdd_nway2i$LIT19"
  S19B_CONFIGS="baseline$LIT19 ${M19}_skip_obdd_nway2i$LIT19 ${M19}${S19_SPLIT}_nway2i$LIT19
                baseline"
  S19_METHODS="plain predicate calib"
  if [ "$SMOKE" = 1 ]; then
    S19A="taxis/nest_04_d3.txt taxis/share_08x3_p06.txt smart_homes/dnf_rare_04x2x2.txt"
  else
    S19A="taxis/or_* taxis/dnf_* taxis/cnf_* taxis/nest_* taxis/share_* taxis/indep_*
          taxis/and_rare_04x4.txt taxis/and_common_04x4.txt taxis/floor_01.txt
          taxis/str_eq_ladder_08.txt
          smart_homes/dnf_* smart_homes/cnf_* smart_homes/share_*"
  fi
  echo "S19_SPLIT=$S19_SPLIT" >> "$OUT/run_info.txt"
fi

if want S19a; then
  stage "S19a split on whole predicates, item 39's families"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $S19A \
    --methods $S19_METHODS --strategies $S19A_CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s19a_families" >> "$OUT/s19.log" 2>&1
fi

if want S19b; then
  stage "S19b split on whole predicates, real queries"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE $REAL_HEAVY --methods $S19_METHODS --strategies $S19B_CONFIGS \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s19b_real" >> "$OUT/s19.log" 2>&1
fi

if want S20a || want S20b; then
  M20="minterm_tree_interned_merge"
  LIT20="$ALL+lit"
  S20A_CONFIGS="baseline$LIT20 ${M20}_skip_obdd_nway2i$LIT20 ${M20}_skip_obdd_capP_nway2i$LIT20
                ${M20}_pred_nway2i$LIT20"
  S20B_CONFIGS="baseline$LIT20 ${M20}_skip_obdd_nway2i$LIT20"
  S20_METHODS="plain predicate calib"
  if [ "$SMOKE" = 1 ]; then
    S20A="taxis/nest_04_d5.txt taxis/floor_01.txt"
  else
    # The 7 families whose atom tree exceeds 4,096 leaves (S18/S19) and the
    # four controls.
    S20A="taxis/cnf_common_04x2x4.txt taxis/cnf_common_08x2x4.txt
          taxis/dnf_common_08x2x4.txt taxis/nest_04_d5.txt taxis/nest_08_d3.txt
          taxis/nest_08_d5.txt taxis/or_common_08x4.txt
          taxis/and_rare_04x4.txt taxis/and_common_04x4.txt taxis/floor_01.txt
          taxis/str_eq_ladder_08.txt"
  fi
fi

if want S20a; then
  stage "S20a leaf-cap fallback, capped families"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $S20A \
    --methods $S20_METHODS --strategies $S20A_CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s20a_capped" >> "$OUT/s20.log" 2>&1
fi

if want S20b; then
  stage "S20b leaf-cap fallback, real queries"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $REAL \
    --exclude $REAL_EXCLUDE $REAL_HEAVY --methods $S20_METHODS --strategies $S20B_CONFIGS \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s20b_real" >> "$OUT/s20.log" 2>&1
fi

if want S21a || want S21b || want S21c; then
  ABLATION=tests/benchmark/ablation.py
  # The study is defined in ablation.py's spec, not here, so it can change in
  # one place; S21_CONFIGS (space-separated strategy names) overrides it.
  S21_CONFIGS="${S21_CONFIGS:-$($PY $ABLATION configs | tr '\n' ' ')}"
  S21_METHODS="plain predicate calib"
  echo "S21_CONFIGS=$S21_CONFIGS" >> "$OUT/run_info.txt"
  # Every configuration must parse and build before a night is spent on it.
  if ! $PY $ABLATION check --build-dir $PLAIN >> "$OUT/s21.log" 2>&1; then
    echo "S21: a configuration does not build, see s21.log" | tee -a "$OUT/run_info.txt" >&2
    exit 1
  fi
  if [ "$SMOKE" = 1 ]; then
    S21A="taxis/q1_any.txt smart_homes/q1_any.txt"
    S21B="smart_homes/eq_ladder_04.txt smart_homes/floor_01.txt"
    S21C="taxis/and_rare_04x2.txt taxis/str_rep_eq_04.txt"
  else
    S21A="$REAL"
    S21B="smart_homes/*"
    S21C="taxis/*"
  fi
  # run_s21 <out subdir> <query dir> "<excluded queries>" <queries...>
  run_s21() {
    local sub="$1" qdir="$2" excl="$3"; shift 3
    local n_configs
    n_configs=$(echo "$S21_CONFIGS" | wc -w)
    # shellcheck disable=SC2086  # $excl, $S21_METHODS and $S21_CONFIGS are lists
    echo "  $sub: $($PY $ABLATION eta --query-dir "$qdir" --queries "$@" --exclude $excl \
      --configs "$n_configs" --repeats "$R_DEC")" >> "$OUT/run_info.txt"
    # shellcheck disable=SC2086
    $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir "$qdir" --queries "$@" \
      --exclude $excl --methods $S21_METHODS --strategies $S21_CONFIGS --repeats $R_DEC \
      --max-events $EV --out-dir "$OUT/$sub" >> "$OUT/s21.log" 2>&1
    # No timing: trees, leaves and event types without a tree, per tree
    # configuration (ablation.py analyse, table 4).
    # shellcheck disable=SC2086
    $PY $ABLATION structure --build-dir $PLAIN --query-dir "$qdir" --queries "$@" \
      --exclude $excl --out "$OUT/$sub/structure.csv" >> "$OUT/s21.log" 2>&1
  }
fi

if want S21a; then
  stage "S21a ablation, real queries"
  # shellcheck disable=SC2086
  run_s21 s21a_real queries "$REAL_EXCLUDE $REAL_HEAVY" $S21A
fi

if want S21b; then
  stage "S21b ablation, synthetic smart_homes"
  # shellcheck disable=SC2086
  run_s21 s21b_syn_smart_homes queries_optimization "" $S21B
fi

if want S21c; then
  stage "S21c ablation, synthetic taxis"
  # shellcheck disable=SC2086
  run_s21 s21c_syn_taxis queries_optimization "$S7_ONLY" $S21C
fi

if want S22a || want S22b; then
  LIT22="$ALL+lit"
  M22="minterm_tree_interned_merge"
  S22_METHODS="plain predicate calib"
  # Today's full tree, and the same with item 68's passes.
  S22_TREES="${M22}_skip_obdd_nway2i$LIT22 ${M22}_full_skip_obdd_nway2i$LIT22"
  # _full alone: with interned strings, and with every atom independent to
  # the solver (no _interned, no _merge).
  S22_FULL_ALONE="${M22}_full_nway2i$LIT22 minterm_tree_full_nway2i$LIT22"
  S22A_CONFIGS="baseline baseline$LIT22 $S22_TREES ${M22}_dag_skip_obdd_nway2i$LIT22
                ${M22}_skip_nway2i$LIT22 ${M22}_full_skip_nway2i$LIT22 $S22_FULL_ALONE"
  S22B_CONFIGS="baseline baseline$LIT22 $S22_TREES $S22_FULL_ALONE"
  if [ "$SMOKE" = 1 ]; then
    S22A="taxis/and_rare_04x4.txt smart_homes/dnf_rare_04x2x2.txt"
    S22B="taxis/q2_any.txt"
  else
    # Every synthetic query where the 2026-12-16 census saw R2 remove a test
    # (plain, _interned_merge, _skip or _skip_obdd trees), and three controls.
    S22A="smart_homes/cnf_rare_04x2x2.txt smart_homes/cnf_rare_08x2x2.txt
          smart_homes/dnf_rare_04x2x2.txt smart_homes/dnf_rare_08x2x2.txt
          smart_homes/share_08x3_p06.txt smart_homes/share_08x3_p12.txt
          smart_homes/share_08x3_p24.txt taxis/and_common_04x2.txt
          taxis/and_common_04x4.txt taxis/and_common_08x2.txt taxis/and_common_08x4.txt
          taxis/and_rare_04x2.txt taxis/and_rare_04x4.txt taxis/and_rare_08x2.txt
          taxis/and_rare_08x4.txt taxis/cnf_common_04x2x2.txt taxis/cnf_common_08x2x2.txt
          taxis/cnf_rare_04x2x2.txt taxis/cnf_rare_04x2x4.txt taxis/cnf_rare_08x2x2.txt
          taxis/cnf_rare_08x2x4.txt taxis/cost_vs_count_02.txt taxis/cost_vs_count_04.txt
          taxis/cost_vs_count_06.txt taxis/dnf_common_04x2x2.txt
          taxis/dnf_common_04x2x4.txt taxis/dnf_common_08x2x2.txt
          taxis/dnf_rare_04x2x2.txt taxis/dnf_rare_04x2x4.txt taxis/dnf_rare_08x2x2.txt
          taxis/dnf_rare_08x2x4.txt taxis/indep_dnf_04x2x2.txt taxis/indep_dnf_08x2x2.txt
          taxis/nest_04_d3.txt taxis/or_common_04x2.txt taxis/or_common_04x4.txt
          taxis/or_rare_04x2.txt taxis/or_rare_04x4.txt taxis/or_rare_08x2.txt
          taxis/or_rare_08x4.txt taxis/share_08x3_p06.txt taxis/share_08x3_p12.txt
          taxis/share_08x3_p24.txt
          taxis/floor_01.txt smart_homes/floor_01.txt taxis/str_eq_ladder_08.txt"
    S22B="taxis/*"
  fi
fi

if want S22a; then
  stage "S22a equal-subtree reduction, synthetic families"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --queries $S22A \
    --methods $S22_METHODS --strategies $S22A_CONFIGS --repeats $R_DEC --max-events $EV \
    --out-dir "$OUT/s22a_families" >> "$OUT/s22.log" 2>&1
fi

if want S22b; then
  stage "S22b equal-subtree reduction, real taxis queries"
  # shellcheck disable=SC2086
  $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir queries --queries $S22B \
    --exclude $REAL_EXCLUDE $REAL_HEAVY --methods $S22_METHODS --strategies $S22B_CONFIGS \
    --repeats $R_DEC --max-events $EV --out-dir "$OUT/s22b_real" >> "$OUT/s22.log" 2>&1
fi

if want S23; then
  LIT23="$ALL+lit"  # the improved engine, every switch
  T23="minterm_tree_interned_merge"
  B23="${T23}_skip_obdd"  # the full tree without _nway2i (refused by the walk methods)
  if [ "$SMOKE" = 1 ]; then
    S23_AND="taxis/and_rare_04x4.txt"
  else
    # Item 45's families: x4 (S9/S10/S11's), the x2 controls, and_common_08x4.
    S23_AND="taxis/and_rare_04x2.txt taxis/and_rare_04x4.txt taxis/and_rare_08x2.txt
             taxis/and_rare_08x4.txt taxis/and_common_08x4.txt"
  fi
  # The trees with walk methods: the branch walk (default) and the select walk.
  TREES23="$B23$LIT23 ${B23}_select$LIT23"
  AND_TREES23="$TREES23 ${T23}_skip$LIT23 ${T23}_skip_select$LIT23 ${T23}_obdd$LIT23
               ${T23}_obdd_select$LIT23"
  FULL23="${B23}_nway2i$LIT23"
  # run_s23 <out subdir> <query-dir> <methods> <extra args> <queries...> -- <strategies...>
  run_s23() {
    local sub="$1" qdir="$2" methods="$3" extra="$4"; shift 4
    local queries=() strategies=()
    while [ "$1" != "--" ]; do queries+=("$1"); shift; done; shift
    strategies=("$@")
    # shellcheck disable=SC2086  # $methods and $extra are lists (or empty)
    $PY $RUNS --mode chrono --build-dir $PLAIN --query-dir "$qdir" --queries "${queries[@]}" \
      --methods $methods --strategies "${strategies[@]}" --repeats $R_DEC \
      --max-events $EV $extra --out-dir "$OUT/$sub" >> "$OUT/s23.log" 2>&1
  }
  stage "S23 decision cost again, smart_homes"
  # shellcheck disable=SC2086
  run_s23 s23_sh queries_optimization "predicate calib" "" $S10_SH -- \
    baseline$LIT23 $TREES23 $FULL23
  # shellcheck disable=SC2086
  run_s23 s23_sh_walk queries_optimization "walk walk_eval" "" $S10_SH -- $TREES23
  stage "S23 decision cost again, taxis"
  # shellcheck disable=SC2086
  run_s23 s23_tx queries_optimization "predicate calib" "" $S10_TX_OTHER -- \
    baseline$LIT23 $TREES23 $FULL23
  # shellcheck disable=SC2086
  run_s23 s23_tx queries_optimization "predicate calib" "" $S23_AND -- \
    baseline$LIT23 $AND_TREES23 $FULL23
  # shellcheck disable=SC2086
  run_s23 s23_tx_walk queries_optimization "walk walk_eval" "" $S10_TX_OTHER -- $TREES23
  # shellcheck disable=SC2086
  run_s23 s23_tx_walk queries_optimization "walk walk_eval" "" $S23_AND -- $AND_TREES23
  # shellcheck disable=SC2086
  run_s23 s23_txreal queries "predicate calib" "" $S10_TX_REAL -- \
    baseline$LIT23 $AND_TREES23 $FULL23
  # shellcheck disable=SC2086
  run_s23 s23_txreal_walk queries "walk walk_eval" "" $S10_TX_REAL -- $AND_TREES23
  PARANOID=$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo 99)
  if [ "$PARANOID" -gt 2 ] || ! command -v perf > /dev/null; then
    echo "WARNING: S23's counters skipped: kernel.perf_event_paranoid is $PARANOID" \
      "(needs <= 2: sudo sysctl kernel.perf_event_paranoid=2) or perf is missing" \
      | tee -a "$OUT/run_info.txt"
  else
    stage "S23 hardware counters"
    # S10b's queries plus both floor_01s (the fixed cost alone, item 59).
    S23P_SH="$S10P_SH smart_homes/floor_01.txt"
    S23P_TX="$S10P_TX taxis/floor_01.txt"
    # shellcheck disable=SC2086
    run_s23 s23_perf queries_optimization "predicate calib" "--perf" $S23P_SH -- \
      baseline$LIT23 $TREES23
    # shellcheck disable=SC2086
    run_s23 s23_perf queries_optimization "walk_eval" "--perf" $S23P_SH -- $TREES23
    # shellcheck disable=SC2086
    run_s23 s23_perf queries_optimization "predicate calib" "--perf" $S23P_TX -- \
      baseline$LIT23 $AND_TREES23
    # shellcheck disable=SC2086
    run_s23 s23_perf queries_optimization "walk_eval" "--perf" $S23P_TX -- $AND_TREES23
    # shellcheck disable=SC2086
    run_s23 s23_perf_real queries "predicate calib" "--perf" $S10P_TX_REAL -- \
      baseline$LIT23 $AND_TREES23
    # shellcheck disable=SC2086
    run_s23 s23_perf_real queries "walk_eval" "--perf" $S10P_TX_REAL -- $AND_TREES23
  fi
  $PY tests/benchmark/decision_cost.py "$OUT" > "$OUT/s23_decision_cost.log" 2>&1 || true
fi

probe end

stage "done ($STAGES)"
