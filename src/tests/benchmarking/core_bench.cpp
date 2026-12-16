// core_bench: runs ONE query with ONE predicate-evaluation strategy ONE time over
// a dataset, through the engine's real evaluation path (BenchEvaluator in
// bench_common.hpp), and prints a one-line JSON summary.
//
// One run per process is deliberate: in a --profiling build every run becomes
// its own Tracy trace (tests/benchmark/tracy_runs.py starts tracy-capture, then
// this program), so traces never mix queries, strategies or repeats, and each
// repeat starts from a fresh process. In a normal build it is a plain chrono
// benchmark.
//
// --method plain  times the event loop as a whole (and Tracy zones inside it).
// --method split  the old copy-and-subtract method (predicate time from timing a
//                 second copy of the predicate evaluator), kept to validate the
//                 methods against each other (guides/backlog.md item 23).
// Replay decomposition (guides/backlog.md item 29,
// guides/benchmarking/09-replay-decomposition.md), one method per process:
// --method predicate      P: predicate evaluation only (wrap + evaluate + sink)
// --method replay         A_out: the automaton fed recorded bitsets, with output
// --method replay_no_out  A_no_out: the same, output dropped unconverted
// --method calib          H: wrap + read recorded bitset + sink
//                 The replay and calib methods record every event's bitset
//                 first, untimed. Each prints a bitset checksum.
//
// --dump-tree     builds the query only (no events, no timing) with the minterm
//                 trees printed through the engine's own log line
//                 (optimized_predicate_evaluator_factory.cpp, CORE_PRINT_MINTERM_TREES),
//                 for tests/benchmark/path_length_model.py.
// --path-diff S   no timing: builds the query a second time with strategy S and
//                 walks every event through both trees (debug_path_tests),
//                 reporting how many events test fewer / as many / more atoms
//                 under --strategy than under S, and the largest change either
//                 way (backlog items 36/38: the reductions shorten the typical
//                 path but may lengthen rarer ones). --strategy must be a tree;
//                 S may be a baseline (e.g. baseline+fold+ref+weak+lit,
//                 backlog item 39): then its count is the atoms the baseline
//                 evaluates after And/Or stop early, and `other_repeats` the
//                 evaluations of an atom already evaluated on that event. A
//                 tree's count (`tests`, backlog item 6) is every atom it
//                 evaluates: a test of a whole predicate (`_pred`) costs the
//                 atoms its And/Or reach, and predicates evaluated outside the
//                 tree count too; `decisions` are the nodes walked, and
//                 `my_repeats` its own repeats.
// --order-search tests|cost
//                 no timing of the engine: searches, per event type, the order
//                 in which the tree should refine its atoms (backlog items
//                 20/57; order_search.hpp), on the first --train-fraction of
//                 the events, within --search-seconds per type; writes the
//                 order to --order-out and a JSON report. Run it with the plain
//                 strategy name (no `_ord`); time the order with `_ord<TAG>` and
//                 --atom-order-file.
//
// Usage:
//   core_bench --dataset smart_homes --query rep_eq_24.txt --strategy minterm_tree
//              [--query-dir queries_optimization|queries] [--method plain|split|predicate|
//               replay|replay_no_out|calib]
//              [--max-events 200000] [--repeat 1] [--out-json run.json] [--dump-tree]
// Exit codes: 0 ok, 1 error, 3 query not supported yet (e.g. PARTITION BY).
// See guides/benchmarking/08-tracy-profiling.md.

// clang-format off
#include "quill/Backend.h"  // must precede the ANTLR headers, see bench_common.hpp
// clang-format on

#include <algorithm>
#include <argparse/argparse.hpp>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <tracy/Tracy.hpp>
#include <type_traits>
#include <utility>
#include <vector>

#include "bench_common.hpp"
#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/leaf_cap_fallback_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/optimized_predicate_evaluator.hpp"
#include "core_server/internal/optimizations/optimized_predicate_evaluator_factory.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/split_granularity_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "core_server/internal/optimizations/tree_reduction_strategy.hpp"
#include "order_search.hpp"
#include "shared/datatypes/bitset.hpp"
#include "shared/datatypes/catalog/stream_info.hpp"
#include "shared/datatypes/event.hpp"
#include "shared/logging/setup.hpp"

namespace {

using CORE::Internal::Evaluation::EngineSwitches;
using CORE::Internal::Optimizations::AtomOrderingStrategy;
using CORE::Internal::Optimizations::EqualitySwitchKeys;
using CORE::Internal::Optimizations::LeafCapFallback;
using CORE::Internal::Optimizations::OpaqueAtomMergingStrategy;
using CORE::Internal::Optimizations::PredicateEvaluationStrategy;
using CORE::Internal::Optimizations::ShortCircuitStrategy;
using CORE::Internal::Optimizations::SplitGranularity;
using CORE::Internal::Optimizations::StringEqualityStrategy;
using CORE::Internal::Optimizations::TreeLayoutStrategy;
using CORE::Internal::Optimizations::TreeReduction;
namespace Bench = CORE::Internal::Benchmarking;

// Data file per dataset (same files as tests/e2e/conftest.py). unordered_stocks
// is left out on purpose: its FIXED_TIME quarantine reordering is not emulated.
const std::map<std::string, std::string> kDatasetCsv = {
  {"smart_homes", "smart_homes_data.csv"},
  {"taxis", "taxi_data.csv"},
  {"stocks", "stock_data.csv"},
};

struct StrategyConfig {
  PredicateEvaluationStrategy strategy;
  AtomOrderingStrategy atom_ordering;
  StringEqualityStrategy string_equality;
  TreeLayoutStrategy tree_layout = TreeLayoutStrategy::PointerBranch;
  OpaqueAtomMergingStrategy opaque_atom_merging = OpaqueAtomMergingStrategy::Off;
  EngineSwitches switches;
  ShortCircuitStrategy short_circuit = ShortCircuitStrategy::Off;
  // Backlog item 37: `_nway<k>`, chains of at least k equality tests walked
  // as one lookup (0 = off); `_nway<k>i` switches integer chains only.
  size_t equality_switch_min_chain = 0;
  EqualitySwitchKeys equality_switch_keys = EqualitySwitchKeys::All;
  // Backlog items 20/57: `_ord<TAG>` (e.g. `_ordT`) builds the trees in the
  // atom order read from --atom-order-file; the tag only names which search
  // found the order (tests/benchmark/order_search.py: T = tests per event on
  // a prefix, C = cost on a prefix, O = tests per event on the whole stream).
  std::string order_tag;
  // Backlog item 6: `_pred` (Predicates) or `_hyb` (Hybrid), a compound
  // predicate tested whole instead of atom by atom.
  SplitGranularity split_granularity = SplitGranularity::Atoms;
  // Backlog item 65: `_capP` retries a type whose tree exceeds the leaf cap
  // with whole-predicate tests before evaluating it directly.
  LeafCapFallback leaf_cap_fallback = LeafCapFallback::Direct;
  // Backlog item 68: `_full` (EqualSubtrees) or `_dag` (Shared).
  TreeReduction tree_reduction = TreeReduction::Leaves;
};

// Strategy names, as used by tests/benchmark/tracy_runs.py --strategies.
//
// Any minterm_tree* name can end in a tree-layout suffix (backlog item 26):
// `_checked` (Pointer: the original walk, atoms through operator()), `_select`
// (PointerDirectEval: the child picked by a cmov), `_array` (ArrayCompact) or
// `_array_implicit` (ArrayImplicit), e.g. minterm_tree_array or
// minterm_tree_interned_select. Without a suffix the layout is the default,
// PointerBranch (the child taken by a real jump, item 53; `_branch` names it
// too). The default changed twice, so a name without a suffix means a
// different walk depending on the run's date:
//   until 2026-11-25   Pointer
//   until 2026-12-04   PointerDirectEval (also `_direct`, still accepted)
//   since 2026-12-04   PointerBranch
//
// Before the layout suffix, a minterm_tree* name can also end in `_merge`
// (backlog item 33): structurally identical opaque atoms share one boolean,
// e.g. minterm_tree_merge or minterm_tree_interned_merge_array.
//
// Between `_merge` and the layout suffix (or at the end without them), a
// short-circuit suffix (backlog items 36, 38): `_skip` (SkipDecidedAtoms),
// `_obdd` (DontCareReduction) or `_skip_obdd` (Both), e.g.
// minterm_tree_interned_merge_skip_obdd or minterm_tree_obdd_array.
//
// Right after `_merge` (before `_pred`/`_hyb`), `_full` or `_dag` (backlog
// item 68, TreeReduction): `_full` also removes every test whose two children
// are equal subtrees (OBDD rule R2 at every level, exact, no solver); `_dag`
// does that and walks a shared diagram that stores equal subtrees once (R1),
// e.g. minterm_tree_interned_merge_full_skip_obdd_nway2i. `_dag` needs the
// branch walk (no layout suffix).
//
// Between `_merge` and the short-circuit suffix, `_pred` or `_hyb` (backlog
// item 6, SplitGranularity): a predicate combining several atoms is one test,
// called through its own eval() (`_hyb`: only when it shares no atom with
// another predicate), e.g. minterm_tree_interned_merge_pred_obdd_nway2i.
//
// After the short-circuit suffix, `_capP` (backlog item 65,
// LeafCapFallback::Predicates): a type whose tree exceeds the leaf cap is
// rebuilt with whole-predicate tests before it is evaluated directly, e.g.
// minterm_tree_interned_merge_skip_obdd_capP_nway2i. Refused with `_pred`
// (nothing to retry).
//
// After the short-circuit suffix (and `_capP`) and before the layout's, `_nway<k>` (backlog
// item 37, k >= 2): every chain of at least k equality tests on one attribute
// is walked as one table lookup, e.g.
// minterm_tree_interned_merge_skip_obdd_nway2+fold+ref+weak+lit. Only the
// branch walk (the default layout) has it, so a layout suffix with it is
// refused; alias queries need +weak+lit for their comparisons to qualify.
// `_nway<k>i` (e.g. `_nway2i`) switches integer chains only and leaves string
// chains as tests (S15: string bisection mispredicts and loses).
//
// After `_nway<k>` (or the short-circuit suffix), `_ord<TAG>` with TAG in
// capital letters (backlog items 20/57): the atoms are refined in the order
// given by --atom-order-file (written by --order-search), e.g.
// minterm_tree_interned_merge_skip_obdd_nway2i_ordT+fold+ref+weak+lit.
//
// After all of that, ANY name, baseline included, can carry engine switches
// (evaluation/evaluation_context.hpp) as `+` tokens in any order: `+fold`
// (item 18), `+ref` (item 35), `+weak` (item 8), `+lit` (item 55, needs
// +weak), e.g. baseline+fold+ref+weak or
// minterm_tree_interned_merge+ref. They apply to both strategies, so the tree
// can be compared with today's baseline and with a baseline that has the same
// fixes.
StrategyConfig strategy_without_switches(const std::string& full_name);

StrategyConfig strategy_from_name(const std::string& full_name) {
  const size_t plus = full_name.find('+');
  StrategyConfig config = strategy_without_switches(full_name.substr(0, plus));
  size_t at = plus;
  while (at != std::string::npos) {
    const size_t next = full_name.find('+', at + 1);
    const std::string token = full_name.substr(at + 1,
                                               next == std::string::npos
                                                 ? std::string::npos
                                                 : next - at - 1);
    if (token == "fold") {
      config.switches.fold_type_checks = true;
    } else if (token == "ref") {
      config.switches.bitset_by_reference = true;
    } else if (token == "weak") {
      config.switches.specialize_weak_attributes = true;
    } else if (token == "lit") {
      config.switches.inline_literal_comparisons = true;
    } else {
      throw std::runtime_error("unknown engine switch +" + token + " in --strategy "
                               + full_name + " (known: +fold, +ref, +weak, +lit)");
    }
    at = next;
  }
  // +lit refines +weak's per-type copies and alone changes nothing: refuse it,
  // so a benchmark cannot measure a no-op by mistake.
  if (config.switches.inline_literal_comparisons
      && !config.switches.specialize_weak_attributes) {
    throw std::runtime_error("--strategy " + full_name + ": +lit needs +weak");
  }
  return config;
}

StrategyConfig strategy_without_switches(const std::string& full_name) {
  using PES = PredicateEvaluationStrategy;
  using AOS = AtomOrderingStrategy;
  using SES = StringEqualityStrategy;
  using TLS = TreeLayoutStrategy;
  if (full_name == "baseline") return {PES::Default, AOS::AsDiscovered, SES::Opaque};

  // Strip the layout suffix first; the rest is parsed as before. The longer
  // suffix is checked first, since "_array_implicit" also ends a name that
  // "_array" would not match, but "_array" must not swallow it.
  std::string name = full_name;
  TLS layout = TLS::PointerBranch;
  const std::pair<std::string, TLS> suffixes[] = {
    {"_array_implicit", TLS::ArrayImplicit},
    {"_array", TLS::ArrayCompact},
    {"_select", TLS::PointerDirectEval},
    {"_direct", TLS::PointerDirectEval},
    {"_checked", TLS::Pointer},
    {"_branch", TLS::PointerBranch},
  };
  for (const auto& [suffix, value] : suffixes) {
    if (name.size() > suffix.size() && name.ends_with(suffix)) {
      name.resize(name.size() - suffix.size());
      layout = value;
      break;
    }
  }
  // Then `_ord<TAG>` (items 20/57), after `_nway<k>`. The tag must be capital
  // letters, so `minterm_tree_ordered` is never read as one.
  std::string order_tag;
  if (const size_t at = name.rfind("_ord"); at != std::string::npos && at > 0) {
    const std::string tag = name.substr(at + 4);
    if (!tag.empty() && std::all_of(tag.begin(), tag.end(), [](unsigned char c) {
          return std::isupper(c) != 0;
        })) {
      order_tag = tag;
      name.resize(at);
    }
  }
  // Then `_nway<k>` (item 37), which sits between the short-circuit suffix
  // and the layout's; only the branch walk has the switch.
  size_t equality_switch_min_chain = 0;
  auto equality_switch_keys = EqualitySwitchKeys::All;
  if (const size_t at = name.rfind("_nway"); at != std::string::npos && at > 0) {
    std::string digits = name.substr(at + 5);
    // A trailing `i` (`_nway2i`): integer chains only.
    const bool integers_only = digits.size() > 1 && digits.back() == 'i';
    if (integers_only) digits.pop_back();
    if (!digits.empty() && std::all_of(digits.begin(), digits.end(), [](unsigned char c) {
          return std::isdigit(c) != 0;
        })) {
      equality_switch_min_chain = std::stoul(digits);
      if (integers_only) equality_switch_keys = EqualitySwitchKeys::IntegersOnly;
      if (equality_switch_min_chain < 2) {
        throw std::runtime_error("--strategy " + full_name + ": _nway needs k >= 2");
      }
      if (layout != TLS::PointerBranch) {
        throw std::runtime_error("--strategy " + full_name
                                 + ": _nway only works with the branch walk (no layout "
                                   "suffix)");
      }
      name.resize(at);
    }
  }
  // Then `_capP` (item 65), between the short-circuit suffix and `_nway<k>`.
  auto leaf_cap_fallback = LeafCapFallback::Direct;
  const std::string cap_suffix = "_capP";
  if (name.size() > cap_suffix.size() && name.ends_with(cap_suffix)) {
    name.resize(name.size() - cap_suffix.size());
    leaf_cap_fallback = LeafCapFallback::Predicates;
  }
  // Then the short-circuit suffix, which sits before the layout's (the
  // longest first, since "_skip_obdd" also ends in "_obdd").
  auto short_circuit = ShortCircuitStrategy::Off;
  const std::pair<std::string, ShortCircuitStrategy> short_circuit_suffixes[] = {
    {"_skip_obdd", ShortCircuitStrategy::Both},
    {"_obdd", ShortCircuitStrategy::DontCareReduction},
    {"_skip", ShortCircuitStrategy::SkipDecidedAtoms},
  };
  for (const auto& [suffix, value] : short_circuit_suffixes) {
    if (name.size() > suffix.size() && name.ends_with(suffix)) {
      name.resize(name.size() - suffix.size());
      short_circuit = value;
      break;
    }
  }
  // Then the split granularity (item 6), which sits before the short-circuit
  // suffix.
  auto split_granularity = SplitGranularity::Atoms;
  const std::pair<std::string, SplitGranularity> split_suffixes[] = {
    {"_pred", SplitGranularity::Predicates},
    {"_hyb", SplitGranularity::Hybrid},
  };
  for (const auto& [suffix, value] : split_suffixes) {
    if (name.size() > suffix.size() && name.ends_with(suffix)) {
      name.resize(name.size() - suffix.size());
      split_granularity = value;
      break;
    }
  }
  // Then the tree reduction (item 68), right after `_merge`.
  auto tree_reduction = TreeReduction::Leaves;
  const std::pair<std::string, TreeReduction> reduction_suffixes[] = {
    {"_full", TreeReduction::EqualSubtrees},
    {"_dag", TreeReduction::Shared},
  };
  for (const auto& [suffix, value] : reduction_suffixes) {
    if (name.size() > suffix.size() && name.ends_with(suffix)) {
      name.resize(name.size() - suffix.size());
      tree_reduction = value;
      break;
    }
  }
  if (tree_reduction == TreeReduction::Shared && layout != TLS::PointerBranch) {
    throw std::runtime_error("--strategy " + full_name
                             + ": _dag only works with the branch walk (no layout "
                               "suffix)");
  }
  // Then the opaque-atom merging suffix, which sits before all of them.
  auto merging = OpaqueAtomMergingStrategy::Off;
  const std::string merge_suffix = "_merge";
  if (name.size() > merge_suffix.size() && name.ends_with(merge_suffix)) {
    name.resize(name.size() - merge_suffix.size());
    merging = OpaqueAtomMergingStrategy::StructurallyIdentical;
  }

  StrategyConfig tree{PES::MintermTree, AOS::AsDiscovered, SES::Opaque, layout, merging};
  tree.short_circuit = short_circuit;
  tree.equality_switch_min_chain = equality_switch_min_chain;
  tree.equality_switch_keys = equality_switch_keys;
  tree.order_tag = order_tag;
  tree.split_granularity = split_granularity;
  tree.leaf_cap_fallback = leaf_cap_fallback;
  tree.tree_reduction = tree_reduction;
  if (leaf_cap_fallback == LeafCapFallback::Predicates
      && split_granularity == SplitGranularity::Predicates) {
    throw std::runtime_error("--strategy " + full_name
                             + ": _capP with _pred has nothing to retry (the tree "
                               "already tests whole predicates)");
  }
  if (name == "minterm_tree") {
  } else if (name == "minterm_tree_ordered") {
    tree.atom_ordering = AOS::MostSharedAttributesFirst;
  } else if (name == "minterm_tree_interned") {
    tree.string_equality = SES::InternedEquality;
  } else if (name == "minterm_tree_interned_ordered") {
    tree.atom_ordering = AOS::MostSharedAttributesFirst;
    tree.string_equality = SES::InternedEquality;
  } else {
    throw std::runtime_error("unknown --strategy " + full_name);
  }
  if (!CORE::Internal::Optimizations::is_minterm_tree_available()) {
    throw std::runtime_error(full_name + " requested, but this build lacks -o");
  }
  return tree;
}

const char* profile_level() {
#if defined(CORE_PROFILING_FINE)
  return "fine";
#elif defined(TRACY_ENABLE)
  return "coarse";
#else
  return "none";
#endif
}

std::string json_escape(const std::string& s) {
  std::string out;
  for (char c : s) {
    if (c == '"' || c == '\\') out.push_back('\\');
    out.push_back(c);
  }
  return out;
}

void emit(const std::string& summary, const std::string& out_json) {
  // Recorded inside the trace too, so a .tracy file describes its own run.
  TracyMessage(summary.c_str(), summary.size());
  std::cout << summary << std::endl;
  if (!out_json.empty()) {
    std::ofstream out(out_json);
    if (!out.is_open()) throw std::runtime_error("cannot write " + out_json);
    out << summary << "\n";
  }
}

// Hardware counters around the timed loop only (S10, backlog items 45/46/50).
// perf stat started with `--control fifo:CTL,ACK -D -1` counts nothing until it
// reads "enable" from CTL, and answers each command with "ack\n" on ACK. So the
// counts cover exactly the events loop: not Z3, not compiling the query, not
// reading the CSV, which a plain `perf stat core_bench` would mix in. Without the
// FIFOs (the default) every call is a no-op.
class PerfControl {
 public:
  PerfControl(const std::string& ctl_path, const std::string& ack_path) {
    if (ctl_path.empty()) return;
    if (ack_path.empty())
      throw std::runtime_error("--perf-ctl-fifo needs --perf-ack-fifo too");
    // Opening a FIFO blocks until the other end opens it; perf opens both at
    // start-up, before running this process, so this returns at once.
    ctl_.open(ctl_path);
    ack_.open(ack_path);
    if (!ctl_.is_open() || !ack_.is_open())
      throw std::runtime_error("cannot open the perf control FIFOs");
  }

  void enable() { command("enable"); }

  void disable() { command("disable"); }

 private:
  void command(const char* what) {
    if (!ctl_.is_open()) return;
    ctl_ << what << std::endl;  // perf reads whole lines: flush now
    // perf writes the C string "ack\n" including its terminating NUL, so the
    // NUL of one reply starts the line read for the next: drop NULs first.
    std::string reply;
    const bool got = static_cast<bool>(std::getline(ack_, reply));
    std::erase(reply, '\0');
    if (!got || reply != "ack")
      throw std::runtime_error(std::string("perf did not acknowledge ") + what);
  }

  std::ofstream ctl_;
  std::ifstream ack_;
};

// JSON for a number that may be NaN or infinite (JSON has neither).
std::string json_number(double value) {
  if (!std::isfinite(value)) return "null";
  std::ostringstream out;
  out.precision(9);
  out << value;
  return out.str();
}

template <typename T>
std::string json_array(const std::vector<T>& values) {
  std::string out = "[";
  for (size_t i = 0; i < values.size(); i++) {
    if (i > 0) out += ",";
    if constexpr (std::is_same_v<T, std::string>) {
      out += "\"" + json_escape(values[i]) + "\"";
    } else if constexpr (std::is_floating_point_v<T>) {
      out += json_number(values[i]);
    } else {
      out += std::to_string(values[i]);
    }
  }
  return out + "]";
}

// --order-search (backlog items 20/57; see order_search.hpp). Splits the
// relevant events into a training prefix and the rest, searches each event
// type with a tree in turn (types already searched keep their order in the
// later builds), writes the order file and prints one JSON line with every
// type's result.
int run_order_search(argparse::ArgumentParser& program,
                     const StrategyConfig& config,
                     const std::string& query_text,
                     const std::string& base,
                     std::vector<std::shared_ptr<CORE::Types::Event>>& events,
                     const CORE::Types::StreamInfo& stream_info,
                     std::ostringstream& json,
                     const std::string& out_json,
                     const std::string& score_name) {
  namespace OS = Bench::OrderSearch;
  using CORE::Internal::Optimizations::AtomOrder;
  const OS::Score score = score_name == "cost" ? OS::Score::Cost : OS::Score::Tests;
  const double fraction = std::clamp(program.get<double>("--train-fraction"), 0.0, 1.0);
  const double budget = program.get<double>("--search-seconds");
  const std::string declaration = Bench::read_file(base + "/declaration.core");

  // Rebuilds the whole query with a given order: exactly what a timed run
  // with `_ord` builds.
  const OS::BuildFn build = [&](std::shared_ptr<const AtomOrder> order) {
    auto engine = std::make_shared<Bench::BenchEvaluator>();
    engine->declare_stream(declaration);
    engine->add_query(query_text,
                      config.strategy,
                      config.atom_ordering,
                      config.string_equality,
                      config.tree_layout,
                      config.opaque_atom_merging,
                      /*keep_predicate_copy=*/true,
                      config.switches,
                      config.short_circuit,
                      config.equality_switch_min_chain,
                      config.equality_switch_keys,
                      std::move(order),
                      config.split_granularity,
                      config.leaf_cap_fallback,
                      config.tree_reduction);
    OS::Built built{engine, engine->optimized_evaluator()};
    if (built.evaluator == nullptr) {
      throw std::runtime_error("--order-search needs a tree strategy");
    }
    return built;
  };

  // The training prefix and the rest, per event type, in stream order.
  const size_t train_count = static_cast<size_t>(
    std::floor(fraction * static_cast<double>(events.size())));
  std::map<CORE::Types::UniqueEventTypeId, std::vector<CORE::Types::EventWrapper>> train,
    rest;
  for (size_t i = 0; i < events.size(); i++) {
    auto& part = i < train_count ? train : rest;
    part[events[i]->get_event_type_id()].emplace_back(events[i]);
  }
  std::map<CORE::Types::UniqueEventTypeId, std::string> type_names;
  for (const auto& info : stream_info.events_info) type_names[info.id] = info.name;

  AtomOrder chosen;
  std::vector<OS::TypeResult> results;
  for (auto& [event_type, train_events] : train) {
    OS::TypeResult result = OS::search_type(
      build, event_type, train_events, rest[event_type], score, budget, chosen);
    if (result.skipped.empty()) chosen.per_event_type[event_type] = result.best.order;
    results.push_back(std::move(result));
  }

  if (const std::string path = program.get<std::string>("--order-out"); !path.empty()) {
    std::ofstream out(path);
    if (!out.is_open()) throw std::runtime_error("cannot write " + path);
    out << "# atom order (backlog items 20/57), core_bench --order-search " << score_name
        << " --train-fraction " << fraction << "\n# event type id <TAB> discovery "
        << "indices in refine order <TAB> # the atoms in that order\n";
    for (const OS::TypeResult& result : results) {
      if (!result.skipped.empty()) continue;
      out << result.event_type << "\t";
      for (size_t k = 0; k < result.best.order.size(); k++) {
        out << (k > 0 ? " " : "") << result.best.order[k];
      }
      out << "\t# " << type_names[result.event_type] << ":";
      for (size_t index : result.best.order) out << " [" << result.names[index] << "]";
      out << "\n";
    }
  }

  auto scored = [](const OS::Scored& s) {
    return "{\"label\":\"" + s.label + "\",\"order\":" + json_array(s.order)
           + ",\"train\":" + json_number(s.train) + ",\"rest\":" + json_number(s.rest)
           + ",\"all\":" + json_number(s.all)
           + ",\"tests_all\":" + json_number(s.tests_all) + "}";
  };
  json << ",\"status\":\"ok\",\"order_search\":\"" << score_name
       << "\",\"train_fraction\":" << fraction << ",\"event_count\":" << events.size()
       << ",\"types\":[";
  for (size_t i = 0; i < results.size(); i++) {
    const OS::TypeResult& r = results[i];
    json << (i > 0 ? "," : "") << "{\"event_type\":" << r.event_type << ",\"name\":\""
         << json_escape(type_names[r.event_type]) << "\",\"atoms\":" << r.atoms
         << ",\"train_events\":" << r.train_events << ",\"rest_events\":" << r.rest_events
         << ",\"skipped\":\"" << json_escape(r.skipped)
         << "\",\"names\":" << json_array(r.names)
         << ",\"p_true\":" << json_array(r.p_true)
         << ",\"cost_ns\":" << json_array(r.cost_ns) << ",\"builds\":" << r.builds
         << ",\"passes\":" << r.passes
         << ",\"budget_hit\":" << (r.budget_hit ? "true" : "false") << ",\"starts\":[";
    for (size_t k = 0; k < r.starts.size(); k++) {
      json << (k > 0 ? "," : "") << scored(r.starts[k]);
    }
    json << "],\"best\":" << (r.skipped.empty() ? scored(r.best) : "null") << "}";
  }
  json << "],\"profile_level\":\"" << profile_level() << "\"}";
  emit(json.str(), out_json);
  return 0;
}

int run(int argc, char** argv) {
  argparse::ArgumentParser program("core_bench");
  program.add_argument("--dataset").required().help("smart_homes, taxis or stocks");
  program.add_argument("--query").required().help("query file name inside --query-dir");
  program.add_argument("--query-dir")
    .default_value(std::string{"queries_optimization"})
    .help(
      "queries_optimization (synthetic families) or queries (the repo's real queries)");
  program.add_argument("--strategy")
    .required()
    .help(
      "baseline, minterm_tree, minterm_tree_ordered, minterm_tree_interned, "
      "minterm_tree_interned_ordered; any minterm_tree* name may end in _merge (merge "
      "identical opaque atoms), then in _skip, _obdd or _skip_obdd (short-circuit, items "
      "36/38), then in _nway<k> (chains of at least k equality tests on one "
      "attribute walked as one lookup, item 37; branch walk only; _nway<k>i: integer "
      "chains only), and then in a "
      "tree-layout suffix: _checked (the original "
      "walk through operator()), _select (child picked by a cmov, the default until "
      "2026-12-04; _direct names it too), _array or _array_implicit; without one, the "
      "default branch walk (child taken by a real jump, item 53; _branch names it "
      "too). Any name, baseline "
      "included, may then carry engine switches: +fold (type checks folded, item 18), "
      "+ref (bitset by reference, item 35), +weak (weak attributes specialized, item "
      "8), +lit (with +weak only: an attribute compared with a literal becomes one "
      "CompareWithConstant, item 55), e.g. baseline+fold+ref+weak+lit");
  program.add_argument("--method")
    .default_value(std::string{"plain"})
    .help(
      "plain, split (the old copy-and-subtract method), a replay-decomposition "
      "method: predicate, replay, replay_no_out, calib, or a walk-benchmark method "
      "(tree strategies only): walk, walk_eval");
  program.add_argument("--max-events")
    .default_value(std::size_t{0})
    .scan<'u', std::size_t>()
    .help("use only the first N events of the dataset (0 = all)");
  program.add_argument("--repeat")
    .default_value(1)
    .scan<'i', int>()
    .help("repeat number, only recorded in the output");
  program.add_argument("--out-json")
    .default_value(std::string{})
    .help("also write the JSON summary to this file");
  program.add_argument("--dump-tree")
    .default_value(false)
    .implicit_value(true)
    .help("only build the query and print its minterm trees (no events, no timing)");
  program.add_argument("--perf-ctl-fifo")
    .default_value(std::string{})
    .help(
      "perf's control FIFO (perf stat --control fifo:CTL,ACK -D -1): the counters are "
      "enabled just before the timed loop and disabled just after it");
  program.add_argument("--perf-ack-fifo")
    .default_value(std::string{})
    .help("perf's acknowledgement FIFO, read after each command (with --perf-ctl-fifo)");
  program.add_argument("--order-search")
    .default_value(std::string{})
    .help(
      "tests or cost: search the atom order per event type on the first "
      "--train-fraction of the events (no engine timing; items 20/57)");
  program.add_argument("--train-fraction")
    .default_value(0.1)
    .scan<'g', double>()
    .help("with --order-search: share of the events (a prefix) the search scores on");
  program.add_argument("--search-seconds")
    .default_value(180.0)
    .scan<'g', double>()
    .help("with --order-search: time budget per event type");
  program.add_argument("--order-out")
    .default_value(std::string{})
    .help("with --order-search: write the order found to this file");
  program.add_argument("--atom-order-file")
    .default_value(std::string{})
    .help("with an _ord<TAG> strategy: the atom order to build the trees in");
  program.add_argument("--path-diff")
    .default_value(std::string{})
    .help(
      "compare every event's tree path under --strategy with the one under this "
      "strategy (no timing; both must be tree strategies)");
  program.parse_args(argc, argv);

  const std::string dataset = program.get<std::string>("--dataset");
  const std::string query = program.get<std::string>("--query");
  const std::string query_dir = program.get<std::string>("--query-dir");
  const std::string strategy_name = program.get<std::string>("--strategy");
  const std::string method = program.get<std::string>("--method");
  const auto max_events = program.get<std::size_t>("--max-events");
  const int repeat = program.get<int>("--repeat");
  const std::string out_json = program.get<std::string>("--out-json");

  const StrategyConfig config = strategy_from_name(strategy_name);
  // Items 20/57: an `_ord<TAG>` strategy needs its order file, and an order
  // file is only accepted with one, so a manifest row always says which
  // order was timed.
  const std::string order_file = program.get<std::string>("--atom-order-file");
  if (config.order_tag.empty() != order_file.empty()) {
    throw std::runtime_error("--strategy " + strategy_name
                             + ": _ord<TAG> and --atom-order-file go together");
  }
  const std::shared_ptr<const CORE::Internal::Optimizations::AtomOrder>
    atom_order = order_file.empty() ? nullptr : Bench::read_atom_order(order_file);
  const std::string order_search = program.get<std::string>("--order-search");
  if (!order_search.empty() && order_search != "tests" && order_search != "cost") {
    throw std::runtime_error("--order-search must be tests or cost");
  }
  if (!order_search.empty() && !config.order_tag.empty()) {
    throw std::runtime_error("--order-search starts from discovery order: drop _ord");
  }
  // An atom order is a permutation of atoms; with _pred/_hyb (item 6) the
  // tree's tests are not all atoms.
  if (config.split_granularity != SplitGranularity::Atoms
      && (!order_search.empty() || !config.order_tag.empty())) {
    throw std::runtime_error("--strategy " + strategy_name
                             + ": atom orders need atoms as tests (no _pred/_hyb)");
  }
  const bool is_replay = method == "replay" || method == "replay_no_out"
                         || method == "calib";
  // The walk benchmark (backlog item 26's double check): the tree walk alone.
  // walk: each atom's outcome read from a mask recorded beforehand (pure
  // traversal); walk_eval: the same loop with the real atoms.
  const bool is_walk = method == "walk" || method == "walk_eval";
  // The walk benchmark replays the binary tree's outcomes, one per test; a
  // switch (item 37) is not a test, so it is not measured that way.
  if (is_walk && config.equality_switch_min_chain > 0) {
    throw std::runtime_error("--method " + method + " does not support _nway");
  }
  if (method != "plain" && method != "split" && method != "predicate" && !is_replay
      && !is_walk) {
    throw std::runtime_error("unknown --method " + method);
  }
  auto csv = kDatasetCsv.find(dataset);
  if (csv == kDatasetCsv.end()) throw std::runtime_error("unknown --dataset " + dataset);

  // The engine fetches the "root" quill logger at construction time, so it must
  // exist; it is silenced so no log output lands inside the measured region.
  quill::Logger* logger = CORE::Internal::Logging::enable_logging_stdout();
  logger->set_log_level(quill::LogLevel::None);

  const std::string base = std::string(CORE_SOURCE_ROOT) + "/src/targets/experiments/"
                           + dataset;
  const std::string query_text = Bench::read_file(base + "/" + query_dir + "/" + query);

  Bench::BenchEvaluator engine;
  CORE::Types::StreamInfo stream_info = engine.declare_stream(
    Bench::read_file(base + "/declaration.core"));

  if (program.get<bool>("--dump-tree")) {
    // The tree is printed by the factory's own LOG_INFO lines while the query
    // compiles, so logging is switched on only around add_query and flushed
    // before exiting (quill's backend thread writes asynchronously).
    setenv("CORE_PRINT_MINTERM_TREES", "1", /*overwrite=*/1);
    logger->set_log_level(quill::LogLevel::Info);
    int code = 0;
    try {
      engine.add_query(query_text,
                       config.strategy,
                       config.atom_ordering,
                       config.string_equality,
                       config.tree_layout,
                       config.opaque_atom_merging,
                       /*keep_predicate_copy=*/false,
                       config.switches,
                       config.short_circuit,
                       config.equality_switch_min_chain,
                       config.equality_switch_keys,
                       atom_order,
                       config.split_granularity,
                       config.leaf_cap_fallback,
                       config.tree_reduction);
    } catch (const Bench::UnsupportedQuery& error) {
      std::cerr << "core_bench: " << error.what() << std::endl;
      code = 3;
    }
    logger->flush_log();
    logger->set_log_level(quill::LogLevel::None);
    return code;
  }

  std::vector<std::shared_ptr<CORE::Types::Event>> all_events;
  {
    ZoneScopedN("Bench::load_events");
    all_events = Bench::read_events_generic(base + "/" + csv->second,
                                            stream_info,
                                            max_events);
  }

  std::ostringstream json;
  json.precision(9);
  json << "{\"dataset\":\"" << json_escape(dataset) << "\",\"query\":\""
       << json_escape(query) << "\",\"query_dir\":\"" << json_escape(query_dir)
       << "\",\"strategy\":\"" << strategy_name << "\",\"method\":\"" << method
       << "\",\"repeat\":" << repeat;

  const auto compile_start = std::chrono::steady_clock::now();
  try {
    engine.add_query(query_text,
                     config.strategy,
                     config.atom_ordering,
                     config.string_equality,
                     config.tree_layout,
                     config.opaque_atom_merging,
                     // optimized_evaluator() (walk, --path-diff) needs the copy.
                     /*keep_predicate_copy=*/method != "plain"
                       || !program.get<std::string>("--path-diff").empty()
                       || !order_search.empty(),
                     config.switches,
                     config.short_circuit,
                     config.equality_switch_min_chain,
                     config.equality_switch_keys,
                     atom_order,
                     config.split_granularity,
                     config.leaf_cap_fallback,
                     config.tree_reduction);
  } catch (const Bench::UnsupportedQuery& error) {
    json << ",\"status\":\"unsupported\",\"reason\":\"" << json_escape(error.what())
         << "\",\"profile_level\":\"" << profile_level() << "\"}";
    emit(json.str(), out_json);
    return 3;
  }
  const auto compile_end = std::chrono::steady_clock::now();

  // Only event types the query reads, as the engine routes them (outside timing).
  std::vector<std::shared_ptr<CORE::Types::Event>> events;
  events.reserve(all_events.size());
  for (auto& event : all_events) {
    if (engine.is_relevant(event->get_event_type_id())) events.push_back(event);
  }

  // --order-search: the atom-order search (items 20/57), then exit.
  if (!order_search.empty()) {
    return run_order_search(
      program, config, query_text, base, events, stream_info, json, out_json, order_search);
  }

  // --path-diff: per-event path lengths under two strategies, then exit.
  if (const std::string other_name = program.get<std::string>("--path-diff");
      !other_name.empty()) {
    const StrategyConfig other_config = strategy_from_name(other_name);
    Bench::BenchEvaluator other;
    other.declare_stream(Bench::read_file(base + "/declaration.core"));
    other.add_query(query_text,
                    other_config.strategy,
                    other_config.atom_ordering,
                    other_config.string_equality,
                    other_config.tree_layout,
                    other_config.opaque_atom_merging,
                    /*keep_predicate_copy=*/true,
                    other_config.switches,
                    other_config.short_circuit,
                    other_config.equality_switch_min_chain,
                    other_config.equality_switch_keys,
                    /*atom_order=*/nullptr,
                    other_config.split_granularity,
                    other_config.leaf_cap_fallback,
                    other_config.tree_reduction);
    auto mine = engine.optimized_evaluator();
    auto theirs = other.optimized_evaluator();
    if (mine == nullptr) {
      throw std::runtime_error("--path-diff needs a tree strategy in --strategy");
    }
    // A baseline on the other side (backlog item 39): its count is the atoms
    // it evaluates after And/Or stop early (PredicateEvaluator::debug_tests),
    // checked against its own bitsets. A tree's count is every atom it
    // evaluates (debug_path_tests, backlog item 6): a test of a whole
    // predicate costs the atoms its And/Or reach, an equality switch one,
    // and predicates evaluated outside the tree count too. Events are
    // compared on those counts (`tests`, `other_tests`); `decisions` and
    // `other_decisions` keep their old meaning (nodes walked; the baseline's
    // tests), which equals the tests for an atom tree with nothing evaluated
    // outside it.
    const bool against_baseline = theirs == nullptr;
    CORE::Internal::CEA::TestCounter counter;
    size_t decisions = 0, other_decisions = 0, shorter = 0, equal = 0, longer = 0;
    size_t tests = 0, other_tests = 0, my_repeats = 0;
    size_t max_increase = 0, max_decrease = 0, other_repeats = 0;
    for (auto& event : events) {
      CORE::Types::EventWrapper wrapper(event);
      const auto mine_count = mine->debug_path_tests(wrapper, counter);
      const size_t here = mine_count.tests;
      my_repeats += mine_count.repeats;
      decisions += mine_count.decisions;
      size_t there = 0;
      if (against_baseline) {
        CORE::Types::EventWrapper baseline_wrapper(event);
        const auto count = other.baseline_tests(baseline_wrapper, counter);
        there = count.tests;
        other_repeats += count.repeats;
        other_decisions += count.tests;
      } else {
        CORE::Types::EventWrapper other_wrapper(event);
        const auto theirs_count = theirs->debug_path_tests(other_wrapper, counter);
        there = theirs_count.tests;
        other_repeats += theirs_count.repeats;
        other_decisions += theirs_count.decisions;
      }
      tests += here;
      other_tests += there;
      if (here < there) {
        shorter++;
        max_decrease = std::max(max_decrease, there - here);
      } else if (here > there) {
        longer++;
        max_increase = std::max(max_increase, here - there);
      } else {
        equal++;
      }
    }
    json << ",\"status\":\"ok\",\"path_diff_against\":\"" << json_escape(other_name)
         << "\",\"event_count\":" << events.size() << ",\"decisions\":" << decisions
         << ",\"other_decisions\":" << other_decisions << ",\"shorter\":" << shorter
         << ",\"equal\":" << equal << ",\"longer\":" << longer
         << ",\"max_increase\":" << max_increase << ",\"max_decrease\":" << max_decrease
         << ",\"against_baseline\":" << (against_baseline ? "true" : "false")
         << ",\"other_repeats\":" << other_repeats << ",\"tests\":" << tests
         << ",\"other_tests\":" << other_tests << ",\"my_repeats\":" << my_repeats
         << ",\"compile_s\":"
         << std::chrono::duration<double>(compile_end - compile_start).count()
         << ",\"profile_level\":\"" << profile_level() << "\"}";
    emit(json.str(), out_json);
    return 0;
  }

  // Replay methods: every event's bitset is recorded first, outside the timing.
  std::vector<CORE::Bitset> bitsets;
  if (is_replay) bitsets = engine.record_bitsets(events);

  // Walk methods: everything but the walk is prepared outside the timing:
  // events grouped by type (as wrappers), each event's atom outcomes as a mask
  // (walk only), and the decision count the real walk takes (to check that
  // the timed loop walks exactly the same paths).
  std::map<CORE::Types::UniqueEventTypeId, std::vector<CORE::Types::EventWrapper>>
    walk_events;
  std::map<CORE::Types::UniqueEventTypeId, std::vector<uint64_t>> walk_masks;
  size_t expected_decisions = 0;
  std::shared_ptr<CORE::Internal::Optimizations::OptimizedPredicateEvaluator> walker;
  if (is_walk) {
    walker = engine.optimized_evaluator();
    std::string unsupported;
    if (walker == nullptr) unsupported = "the walk methods need a tree strategy";
    for (size_t i = 0; walker != nullptr && i < events.size() && unsupported.empty();
         i++) {
      const CORE::Types::UniqueEventTypeId type = events[i]->get_event_type_id();
      CORE::Types::EventWrapper wrapper(events[i]);
      expected_decisions += walker->debug_path_length(wrapper);
      if (method == "walk") {
        std::optional<uint64_t> mask = walker->debug_atom_mask(wrapper);
        if (!mask)
          unsupported = "an event type has no tree or more than 64 atoms";
        else
          walk_masks[type].push_back(*mask);
      }
      walk_events[type].push_back(std::move(wrapper));
    }
    if (!unsupported.empty()) {
      json << ",\"status\":\"unsupported\",\"reason\":\"" << json_escape(unsupported)
           << "\",\"profile_level\":\"" << profile_level() << "\"}";
      emit(json.str(), out_json);
      return 3;
    }
  }
  size_t walk_decisions = 0;

  PerfControl perf(program.get<std::string>("--perf-ctl-fifo"),
                   program.get<std::string>("--perf-ack-fifo"));
  perf.enable();
  const auto loop_start = std::chrono::steady_clock::now();
  std::optional<Bench::BenchEvaluator::SplitTiming> split;
  std::optional<uint64_t> checksum;
  if (method == "split") {
    split = engine.send_all_split(events);
  } else if (method == "predicate") {
    checksum = engine.send_predicates_only(events);
  } else if (method == "calib") {
    checksum = engine.send_calibration(events, bitsets);
  } else if (method == "replay" || method == "replay_no_out") {
    engine.send_all_replay(events, bitsets, /*convert_output=*/method == "replay");
  } else if (method == "walk") {
    for (const auto& [type, masks] : walk_masks) {
      walk_decisions += walker->debug_walk_with_masks(type, masks);
    }
  } else if (method == "walk_eval") {
    for (auto& [type, wrappers] : walk_events) {
      walk_decisions += walker->debug_walk_with_eval(type, wrappers);
    }
  } else {
    engine.send_all(events);
  }
  const auto loop_end = std::chrono::steady_clock::now();
  perf.disable();
  // replay/replay_no_out sink nothing inside the loop; their checksum is taken
  // afterwards, over the same recorded bitsets.
  if (!checksum && is_replay) checksum = engine.send_calibration(events, bitsets);

  const double compile_s = std::chrono::duration<double>(compile_end - compile_start)
                             .count();
  const double loop_s = std::chrono::duration<double>(loop_end - loop_start).count();

  json << ",\"status\":\"ok\",\"dataset_events\":" << all_events.size()
       << ",\"event_count\":" << events.size();
  // Only methods that run the counting handler know the match count.
  if (method == "plain" || method == "split" || method == "replay") {
    json << ",\"matches\":" << engine.matches();
  }
  json << ",\"compile_s\":" << compile_s << ",\"loop_s\":" << loop_s;
  if (checksum)
    json << ",\"bitset_checksum\":\"" << std::hex << *checksum << std::dec << "\"";
  if (is_walk) {
    json << ",\"walk_decisions\":" << walk_decisions
         << ",\"walk_expected_decisions\":" << expected_decisions;
  }
  if (split) {
    json << ",\"split_predicate_s\":" << split->predicate_s
         << ",\"split_process_s\":" << split->process_s;
  }
  json << ",\"profile_level\":\"" << profile_level() << "\"}";
  emit(json.str(), out_json);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(argc, argv);
  } catch (const std::exception& error) {
    std::cerr << "core_bench: " << error.what() << std::endl;
    return 1;
  }
}
