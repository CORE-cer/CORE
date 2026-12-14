// Backlog item 65: what an event type whose tree exceeds the leaf cap falls
// back to.
//
// LeafCapFallback::Direct (the default) evaluates such a type directly, as
// before; LeafCapFallback::Predicates first rebuilds its tree with every
// compound predicate as one test (backlog item 6's SplitGranularity::
// Predicates), which has at most one leaf per combination of predicate values.
// The cap is lowered here (8, 4, 2 leaves) so item 39's small shapes reach it.
//
// What these cases pin down:
//   * over the cap, Predicates gives a tree where Direct evaluates directly,
//     with the baseline's bitsets, under every short-circuit option, with and
//     without the engine switches, in every layout; below the cap the option
//     changes nothing (same printed trees);
//   * a retried type keeps item 6's guarantee: no event evaluates more atoms
//     than the baseline;
//   * no retry when it cannot help (every predicate a single atom), and a
//     direct type with both reasons when the second tree is too large too;
//   * Hybrid over the cap is retried, and a given atom order (items 20/57)
//     does not stop the retry;
//   * the direct path (DirectPlan, part B of item 65) counts the atoms the
//     baseline counts and gives its bitsets, with and without the switches.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/test_counter.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/leaf_cap_fallback_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/split_granularity_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "item39_shapes.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "test_support.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests {

namespace {

using SCS = ShortCircuitStrategy;
using SG = SplitGranularity;
using TLS = TreeLayoutStrategy;
using LCF = LeafCapFallback;
// (REQUIRE(!x) rather than REQUIRE_FALSE(x) below: REQUIRE_FALSE's flags,
// Normal | FalseTest = 5, are not an enumerator, which clang-tidy's
// EnumCastOutOfRange reports inside Catch2.)

constexpr SCS kAllOptions[] = {SCS::Off,
                               SCS::SkipDecidedAtoms,
                               SCS::DontCareReduction,
                               SCS::Both};
constexpr TLS kAllLayouts[] = {TLS::PointerBranch,
                               TLS::PointerDirectEval,
                               TLS::Pointer,
                               TLS::ArrayCompact,
                               TLS::ArrayImplicit};
// The fixture's two event types (event1, event2).
constexpr Types::UniqueEventTypeId kTypes[] = {0, 1};

// Item 39's shapes and the taxis shape (three `pickup AND dropoff` predicates).
std::vector<std::string> shapes() {
  std::vector<std::string> all = kItem39Shapes;
  all.emplace_back(
    "X[Integer1 = 1 AND Integer2 = 11] AND X[Integer1 = 2 AND Integer2 = 12] AND "
    "X[Integer1 = 3 AND Integer2 = 13]");
  return all;
}

Evaluation::EngineSwitches every_switch() {
  Evaluation::EngineSwitches all;
  all.fold_type_checks = true;
  all.bitset_by_reference = true;
  all.specialize_weak_attributes = true;
  all.inline_literal_comparisons = true;
  return all;
}

// A filter compiled once and built with a lowered leaf cap. The CompiledFilter
// must outlive the checker (the predicates point into it).
struct Capped {
  CompiledFilter compiled;
  ParityChecker parity;

  Capped(const std::string& filter,
         size_t cap,
         LCF fallback,
         SG granularity = SG::Atoms,
         SCS option = SCS::Off,
         Evaluation::EngineSwitches switches = {},
         TLS layout = TLS::PointerBranch,
         std::shared_ptr<const AtomOrder> order = nullptr)
      : compiled(filter),
        parity(std::move(compiled.predicates),
               cap,
               AtomOrderingStrategy::AsDiscovered,
               StringEqualityStrategy::Opaque,
               layout,
               OpaqueAtomMergingStrategy::Off,
               Evaluation::EvaluationContext{switches,
                                             compiled.query_catalog()
                                               .relevant_event_types()},
               option,
               /*equality_switch_min_chain=*/0,
               EqualitySwitchKeys::All,
               std::move(order),
               granularity,
               fallback) {}

  MintermTreeEvaluator& tree() { return parity.minterm; }

  void check_grid() {
    for (auto& event : item39_grid()) parity.check(event);
  }
};

}  // namespace

TEST_CASE("Over the leaf cap, Predicates retries with whole-predicate tests",
          "[MintermTreeEvaluator][Optimizations][CapFallback]") {
  // Cap 8: a whole-predicate tree of item 39's two- or three-predicate shapes
  // has at most 8 leaves, while their atom trees often have more.
  size_t retried = 0;
  for (const std::string& filter : shapes()) {
    for (SCS option : kAllOptions) {
      for (bool switches_on : {false, true}) {
        for (TLS layout : kAllLayouts) {
          const Evaluation::EngineSwitches switches = switches_on
                                                        ? every_switch()
                                                        : Evaluation::EngineSwitches{};
          INFO("filter " << filter << "\noption " << static_cast<int>(option)
                         << ", switches " << switches_on << ", layout "
                         << static_cast<int>(layout));
          Capped direct(filter, 8, LCF::Direct, SG::Atoms, option, switches, layout);
          Capped retry(filter, 8, LCF::Predicates, SG::Atoms, option, switches, layout);
          INFO("direct: " << direct.tree().describe());
          INFO("retry:  " << retry.tree().describe());
          direct.check_grid();
          retry.check_grid();
          bool any = false;
          for (Types::UniqueEventTypeId type : kTypes) {
            REQUIRE(!direct.tree().debug_cap_fallback(type));
            if (!direct.tree().uses_direct_evaluation(type)) {
              // Below the cap the option changes nothing.
              REQUIRE(!retry.tree().debug_cap_fallback(type));
              continue;
            }
            // Every shape here has a compound predicate, and its
            // whole-predicate tree fits in 8 leaves.
            REQUIRE(retry.tree().debug_cap_fallback(type));
            REQUIRE(!retry.tree().uses_direct_evaluation(type));
            REQUIRE(retry.tree().debug_leaf_count(type) <= 8);
            any = true;
          }
          if (any) {
            retried++;
            REQUIRE(retry.tree().describe().find("split on whole predicates")
                    != std::string::npos);
          } else {
            REQUIRE(retry.tree().trees_to_string() == direct.tree().trees_to_string());
          }
        }
      }
    }
  }
  // Most shapes reach the cap in most configurations.
  INFO("configurations retried: " << retried);
  REQUIRE(retried >= shapes().size() * 4 * 2 * 5 / 2);
}

TEST_CASE("A retried type never evaluates more atoms than the baseline",
          "[MintermTreeEvaluator][Optimizations][CapFallback]") {
  // Item 6's guarantee carries over: on a type rebuilt with whole predicates,
  // each test is one predicate evaluated as the baseline does it.
  for (const std::string& filter : shapes()) {
    for (SCS option : kAllOptions) {
      for (bool switches_on : {false, true}) {
        INFO("filter " << filter << "\noption " << static_cast<int>(option)
                       << ", switches " << switches_on);
        Capped retry(filter,
                     8,
                     LCF::Predicates,
                     SG::Atoms,
                     option,
                     switches_on ? every_switch() : Evaluation::EngineSwitches{});
        CEA::TestCounter counter;
        for (auto& event : item39_grid()) {
          if (!retry.tree().debug_cap_fallback(event.get_unique_event_type_id()))
            continue;
          const size_t tree = retry.tree().debug_path_tests(event, counter).tests;
          const size_t baseline = retry.parity.improved.debug_tests(event, counter).tests;
          REQUIRE(tree <= baseline);
        }
      }
    }
  }
}

TEST_CASE("No retry when every predicate is a single atom",
          "[MintermTreeEvaluator][Optimizations][CapFallback]") {
  // A whole-predicate tree of one-atom predicates is the atom tree, so the
  // type is evaluated directly at once, with the same reason as Direct.
  const std::string filter =
    "X[Integer1 = 1] AND X[Integer1 = 2] AND X[Integer2 = 11] AND X[Integer2 = 12] AND "
    "X[Double1 > 1.5]";
  Capped direct(filter, 2, LCF::Direct);
  Capped retry(filter, 2, LCF::Predicates);
  REQUIRE(direct.tree().uses_direct_evaluation(0));
  for (Types::UniqueEventTypeId type : kTypes) {
    REQUIRE(!retry.tree().debug_cap_fallback(type));
    REQUIRE(retry.tree().uses_direct_evaluation(type)
            == direct.tree().uses_direct_evaluation(type));
  }
  REQUIRE(retry.tree().describe() == direct.tree().describe());
  retry.check_grid();
}

TEST_CASE("A whole-predicate tree over the cap too: direct, with both reasons",
          "[MintermTreeEvaluator][Optimizations][CapFallback]") {
  // Three compound predicates, two of them exclusive (Integer1 = 1 vs = 2):
  // more than two regions either way, so a cap of 2 stops both trees.
  const std::string filter = kItem39Shapes.back();  // the share shape
  Capped retry(filter, 2, LCF::Predicates);
  INFO(retry.tree().describe());
  REQUIRE(retry.tree().uses_direct_evaluation(0));
  REQUIRE(!retry.tree().debug_cap_fallback(0));
  REQUIRE(retry.tree().describe().find("exceeded 2 leaves; with whole predicates: ")
          != std::string::npos);
  retry.check_grid();
}

TEST_CASE("Hybrid over the cap is retried with whole predicates",
          "[MintermTreeEvaluator][Optimizations][CapFallback]") {
  // Integer2 > 10 is shared, so Hybrid keeps both predicates split into atoms
  // (five atoms, more than 4 leaves); with whole predicates it is at most 4.
  const std::string filter =
    "X[(Integer1 = 1 OR Integer1 = 2) AND Integer2 > 10] AND "
    "X[(Integer1 = 3 OR Double1 > 1.0) AND Integer2 > 10]";
  Capped direct(filter, 4, LCF::Direct, SG::Hybrid);
  Capped retry(filter, 4, LCF::Predicates, SG::Hybrid);
  INFO("direct: " << direct.tree().describe());
  INFO("retry:  " << retry.tree().describe());
  REQUIRE(direct.tree().uses_direct_evaluation(0));
  REQUIRE(retry.tree().debug_cap_fallback(0));
  REQUIRE(retry.tree().debug_leaf_count(0) <= 4);
  // The split summary counts only the trees built with Hybrid itself.
  REQUIRE(retry.tree().describe().find("split: hybrid (0 compound") != std::string::npos);
  retry.check_grid();
}

TEST_CASE("A given atom order does not stop the retry",
          "[MintermTreeEvaluator][Optimizations][CapFallback]") {
  // Items 20/57: an order is a permutation of a type's atoms. A type retried
  // with whole predicates goes without it; the bitsets stay the baseline's.
  const std::string filter = kItem39Shapes[1];  // dnf
  auto order = std::make_shared<AtomOrder>();
  order->shuffle_seed = 7;  // a random order for every type
  Capped direct(filter, 8, LCF::Direct, SG::Atoms, SCS::Off, {}, TLS::PointerBranch, order);
  Capped
    retry(filter, 8, LCF::Predicates, SG::Atoms, SCS::Off, {}, TLS::PointerBranch, order);
  INFO("retry: " << retry.tree().describe());
  REQUIRE(direct.tree().uses_direct_evaluation(0));
  REQUIRE(retry.tree().debug_cap_fallback(0));
  retry.check_grid();
}

TEST_CASE("The direct path counts and answers what the baseline does",
          "[MintermTreeEvaluator][Optimizations][CapFallback]") {
  // Part B of item 65: a type without a tree runs a plan built like the
  // baseline's TypePlan (only the predicates that can hold, through eval(),
  // with the type checks folded; every one through operator() without). Its
  // count of atoms equals the baseline's on every event, and so do its bits.
  for (const std::string& filter : shapes()) {
    for (int regime = 0; regime < 3; regime++) {
      Evaluation::EngineSwitches switches;
      if (regime >= 1) switches.fold_type_checks = true;
      if (regime == 2) switches = every_switch();
      INFO("filter " << filter << ", switches " << regime);
      Capped direct(filter, 2, LCF::Direct, SG::Atoms, SCS::Off, switches);
      INFO(direct.tree().describe());
      REQUIRE(direct.tree().uses_direct_evaluation(0));
      direct.check_grid();
      CEA::TestCounter counter;
      for (auto& event : item39_grid()) {
        if (!direct.tree().uses_direct_evaluation(event.get_unique_event_type_id())) {
          continue;
        }
        REQUIRE(direct.tree().debug_path_tests(event, counter).tests
                == direct.parity.improved.debug_tests(event, counter).tests);
      }
    }
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
