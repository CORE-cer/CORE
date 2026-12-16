#include "common.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include "core_server/internal/interface/backend.hpp"
#include "core_server/internal/interface/engine_options.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/leaf_cap_fallback_strategy.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/split_granularity_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "core_server/internal/optimizations/tree_reduction_strategy.hpp"
#include "shared/datatypes/catalog/datatypes.hpp"
#include "shared/datatypes/catalog/stream_info.hpp"
#include "shared/datatypes/event.hpp"

namespace CORE::Internal::Evaluation::UnitTests {
namespace {
// CORE_TEST_ENGINE_SWITCHES (evaluation/evaluation_context.hpp): a comma-
// separated list of fold, ref, weak, lit (or empty/none), so the whole suite can be
// rerun with any combination, for the baseline and for the minterm tree.
EngineSwitches test_engine_switches() {
  EngineSwitches switches;
  // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any thread starts
  const char* requested = std::getenv("CORE_TEST_ENGINE_SWITCHES");
  const std::string value = requested == nullptr ? "" : requested;
  size_t start = 0;
  while (start <= value.size()) {
    const size_t comma = value.find(',', start);
    const std::string token = value.substr(start,
                                           comma == std::string::npos ? std::string::npos
                                                                      : comma - start);
    if (token == "fold") {
      switches.fold_type_checks = true;
    } else if (token == "ref") {
      switches.bitset_by_reference = true;
    } else if (token == "weak") {
      switches.specialize_weak_attributes = true;
    } else if (token == "lit") {  // refines weak, alone it changes nothing
      switches.inline_literal_comparisons = true;
    } else if (!token.empty() && token != "none") {
      throw std::runtime_error(
        "CORE_TEST_ENGINE_SWITCHES must list fold, ref, weak and/or "
        "lit, got '"
        + value + "'");
    }
    if (comma == std::string::npos) break;
    start = comma + 1;
  }
  return switches;
}
}  // namespace

Interface::EngineOptions test_engine_options() {
  Interface::EngineOptions options;
  options.switches = test_engine_switches();
  // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any thread starts
  const char* requested = std::getenv("CORE_TEST_PREDICATE_EVALUATION");
  if (requested == nullptr) {
    return options;
  }
  const std::string value = requested;
  if (value == "minterm_tree") {
    options.predicate_evaluation = Optimizations::PredicateEvaluationStrategy::MintermTree;
  } else if (value != "default" && !value.empty()) {
    throw std::runtime_error(
      "CORE_TEST_PREDICATE_EVALUATION must be 'default' or "
      "'minterm_tree', got '"
      + value + "'");
  }

  // With minterm_tree, CORE_TEST_TREE_LAYOUT picks how the trees are stored
  // and walked (backlog item 26), so the whole suite can be rerun through each
  // layout: branch (the default since 2026-12-04, also when unset; item 53),
  // select (the default before; `direct` names it too), pointer (the original
  // walk through operator()), array or array_implicit.
  // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any thread starts
  const char* layout = std::getenv("CORE_TEST_TREE_LAYOUT");
  const std::string layout_value = layout == nullptr ? "" : layout;
  using TLS = Optimizations::TreeLayoutStrategy;
  if (layout_value == "pointer") {
    options.tree_layout = TLS::Pointer;
  } else if (layout_value == "select" || layout_value == "direct") {
    options.tree_layout = TLS::PointerDirectEval;
  } else if (layout_value == "array") {
    options.tree_layout = TLS::ArrayCompact;
  } else if (layout_value == "array_implicit") {
    options.tree_layout = TLS::ArrayImplicit;
  } else if (layout_value == "branch") {
    options.tree_layout = TLS::PointerBranch;
  } else if (!layout_value.empty()) {
    throw std::runtime_error(
      "CORE_TEST_TREE_LAYOUT must be 'branch', 'select', 'direct', 'pointer', "
      "'array' or 'array_implicit', got '"
      + layout_value + "'");
  }

  // CORE_TEST_SHORT_CIRCUIT (backlog items 36, 38): skip, obdd or both (off,
  // or unset, is the default), so the whole suite can be rerun with the
  // tree's short-circuit options.
  // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any thread starts
  const char* short_circuit = std::getenv("CORE_TEST_SHORT_CIRCUIT");
  const std::string short_circuit_value = short_circuit == nullptr ? "" : short_circuit;
  using SCS = Optimizations::ShortCircuitStrategy;
  if (short_circuit_value == "skip") {
    options.short_circuit = SCS::SkipDecidedAtoms;
  } else if (short_circuit_value == "obdd") {
    options.short_circuit = SCS::DontCareReduction;
  } else if (short_circuit_value == "both") {
    options.short_circuit = SCS::Both;
  } else if (!short_circuit_value.empty() && short_circuit_value != "off") {
    throw std::runtime_error(
      "CORE_TEST_SHORT_CIRCUIT must be 'off', 'skip', 'obdd' or 'both', got '"
      + short_circuit_value + "'");
  }

  // CORE_TEST_SPLIT (backlog item 6): pred or hybrid (atoms, or unset, is the
  // default), so the whole suite can be rerun with compound predicates tested
  // whole by the tree.
  // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any thread starts
  const char* split = std::getenv("CORE_TEST_SPLIT");
  const std::string split_value = split == nullptr ? "" : split;
  if (split_value == "pred") {
    options.split_granularity = Optimizations::SplitGranularity::Predicates;
  } else if (split_value == "hybrid") {
    options.split_granularity = Optimizations::SplitGranularity::Hybrid;
  } else if (!split_value.empty() && split_value != "atoms") {
    throw std::runtime_error("CORE_TEST_SPLIT must be 'atoms', 'pred' or 'hybrid', got '"
                             + split_value + "'");
  }

  // CORE_TEST_CAP_FALLBACK (backlog item 65): pred retries a type whose tree
  // exceeds the leaf cap with whole-predicate tests (direct, or unset, is the
  // default).
  // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any thread starts
  const char* cap = std::getenv("CORE_TEST_CAP_FALLBACK");
  const std::string cap_value = cap == nullptr ? "" : cap;
  if (cap_value == "pred") {
    options.leaf_cap_fallback = Optimizations::LeafCapFallback::Predicates;
  } else if (!cap_value.empty() && cap_value != "direct") {
    throw std::runtime_error("CORE_TEST_CAP_FALLBACK must be 'direct' or 'pred', got '"
                             + cap_value + "'");
  }

  // CORE_TEST_TREE_REDUCTION (backlog item 68): full also removes tests whose
  // children are equal subtrees, dag does that and walks a shared diagram
  // (leaves, or unset, is the default).
  // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any thread starts
  const char* reduction = std::getenv("CORE_TEST_TREE_REDUCTION");
  const std::string reduction_value = reduction == nullptr ? "" : reduction;
  if (reduction_value == "full") {
    options.tree_reduction = Optimizations::TreeReduction::EqualSubtrees;
  } else if (reduction_value == "dag") {
    options.tree_reduction = Optimizations::TreeReduction::Shared;
  } else if (!reduction_value.empty() && reduction_value != "leaves") {
    throw std::runtime_error(
      "CORE_TEST_TREE_REDUCTION must be 'leaves', 'full' or 'dag', got '"
      + reduction_value + "'");
  }

  // CORE_TEST_EQUALITY_SWITCH (backlog item 37): the shortest chain of
  // equality tests walked as one lookup, a number >= 2 (0, or unset, is off),
  // so the whole suite can be rerun with the tree's equality switches. Alias
  // queries only get switches with CORE_TEST_ENGINE_SWITCHES=weak,lit.
  // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any thread starts
  const char* equality_switch = std::getenv("CORE_TEST_EQUALITY_SWITCH");
  std::string equality_switch_value = equality_switch == nullptr ? "" : equality_switch;
  // A trailing `i` (e.g. "2i"): integer chains only, as core_bench's `_nway2i`.
  bool integers_only = false;
  if (equality_switch_value.size() > 1 && equality_switch_value.back() == 'i') {
    integers_only = true;
    equality_switch_value.pop_back();
  }
  if (!equality_switch_value.empty()) {
    size_t parsed = 0;
    size_t min_chain = 0;
    try {
      min_chain = std::stoul(equality_switch_value, &parsed);
    } catch (const std::exception&) {
      parsed = 0;
    }
    if (parsed != equality_switch_value.size() || min_chain == 1) {
      throw std::runtime_error(
        "CORE_TEST_EQUALITY_SWITCH must be 0 or a chain length >= 2 (optionally followed "
        "by "
        "'i' for integer chains only), got '"
        + equality_switch_value + "'");
    }
    options.equality_switch_min_chain = min_chain;
    if (integers_only) {
      options.equality_switch_keys = Optimizations::EqualitySwitchKeys::IntegersOnly;
    }
  }

  // CORE_TEST_ATOM_ORDER=random:<seed> (backlog items 20/57): every tree
  // refines its atoms in a pseudo-random order drawn from the seed
  // (AtomOrder::shuffle_seed), so the whole suite can be rerun under
  // arbitrary orders; results must not change.
  // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any thread starts
  const char* atom_order = std::getenv("CORE_TEST_ATOM_ORDER");
  const std::string atom_order_value = atom_order == nullptr ? "" : atom_order;
  if (!atom_order_value.empty()) {
    const std::string prefix = "random:";
    uint64_t seed = 0;
    size_t parsed = 0;
    if (atom_order_value.starts_with(prefix)) {
      try {
        seed = std::stoull(atom_order_value.substr(prefix.size()), &parsed);
      } catch (const std::exception&) {
        parsed = 0;
      }
    }
    if (parsed == 0 || prefix.size() + parsed != atom_order_value.size()) {
      throw std::runtime_error("CORE_TEST_ATOM_ORDER must be random:<seed>, got '"
                               + atom_order_value + "'");
    }
    auto order = std::make_shared<Optimizations::AtomOrder>();
    order->shuffle_seed = seed;
    options.atom_order = std::move(order);
  }
  return options;
}

bool is_the_same_as(Types::Event event, uint64_t event_type_id, std::string name) {
  if (event.get_event_type_id() != event_type_id) {
    return false;
  }
  return event.attributes[0]->to_string() == name;
}

bool is_the_same_as(Types::Event event,
                    uint64_t event_type_id,
                    std::string name,
                    int64_t value) {
  if (event.get_event_type_id() != event_type_id) {
    return false;
  }
  return (event.attributes[0]->to_string() == name
          && std::stoll(event.attributes[1]->to_string()) == value);
}

bool is_the_same_as(Types::Event event,
                    uint64_t event_type_id,
                    std::string name,
                    int64_t value1,
                    int64_t value2) {
  if (event.get_event_type_id() != event_type_id) {
    return false;
  }
  return (event.attributes[0]->to_string() == name
          && std::stoll(event.attributes[1]->to_string()) == value1
          && std::stoll(event.attributes[2]->to_string()) == value2);
}

Types::StreamInfo basic_stock_declaration(Interface::Backend<>& backend) {
  Types::StreamInfo stream_info = backend.add_stream_type(
    {"Stock",
     {{"SELL",
       {{"name", Types::ValueTypes::STRING_VIEW}, {"price", Types::ValueTypes::INT64}}},
      {"BUY",
       {{"name", Types::ValueTypes::STRING_VIEW}, {"price", Types::ValueTypes::INT64}}}}});

  return stream_info;
}

Types::StreamInfo primary_time_stock_declaration(Interface::Backend<>& backend) {
  Types::StreamInfo stream_info = backend.add_stream_type(
    {"Stock",
     {{"SELL",
       {{"name", Types::ValueTypes::STRING_VIEW},
        {"price", Types::ValueTypes::INT64},
        {"time", Types::ValueTypes::PRIMARY_TIME}}},
      {"BUY",
       {{"name", Types::ValueTypes::STRING_VIEW},
        {"price", Types::ValueTypes::INT64},
        {"time", Types::ValueTypes::PRIMARY_TIME}}}}});

  return stream_info;
}
}  // namespace CORE::Internal::Evaluation::UnitTests
