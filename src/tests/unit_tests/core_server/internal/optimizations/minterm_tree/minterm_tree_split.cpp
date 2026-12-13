// Backlog item 6: the minterm tree split on whole predicates
// (SplitGranularity::Predicates) or on whole predicates that share no atom
// (SplitGranularity::Hybrid) instead of on atoms.
//
// What these cases pin down:
//   * every granularity gives the baseline's bitsets, on item 39's AND/OR
//     shapes, with every short-circuit option, with and without the engine
//     switches, and with equality switches;
//   * a compound predicate is one test of the tree (Predicates), or stays split
//     into its atoms when one of them is shared (Hybrid);
//   * the guarantee Predicates gives: each test evaluates one predicate the
//     way the baseline does, and an event meets only some of the predicates,
//     so on every event the tree evaluates at most as many atoms as the
//     baseline (counted with debug_path_tests and the baseline's debug_tests),
//     whatever the order and the reductions;
//   * the worked example of backlog item 6 (the taxis shape), where testing a
//     whole AND loses what the atom tree learns from a failed conjunct.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/test_counter.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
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

constexpr SCS kAllOptions[] = {SCS::Off,
                               SCS::SkipDecidedAtoms,
                               SCS::DontCareReduction,
                               SCS::Both};

// Three predicates `pickup = k AND dropoff = 10 + k` (Integer1 the pickup zone,
// Integer2 the dropoff), as taxis' queries are written.
const std::string kTaxisShaped =
  "X[Integer1 = 1 AND Integer2 = 11] AND "
  "X[Integer1 = 2 AND Integer2 = 12] AND "
  "X[Integer1 = 3 AND Integer2 = 13]";

// item 39's shapes and the taxis shape.
std::vector<std::string> shapes() {
  std::vector<std::string> all = kItem39Shapes;
  all.push_back(kTaxisShaped);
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

Evaluation::EngineSwitches fold_only() {
  Evaluation::EngineSwitches fold;
  fold.fold_type_checks = true;
  return fold;
}

// A filter compiled once and checked with a given configuration. The
// CompiledFilter must outlive the checker (the predicates point into it).
struct Built {
  CompiledFilter compiled;
  ParityChecker parity;

  Built(const std::string& filter,
        SG granularity,
        SCS option = SCS::Off,
        Evaluation::EngineSwitches switches = {},
        AtomOrderingStrategy ordering = AtomOrderingStrategy::AsDiscovered,
        TLS layout = TLS::PointerBranch,
        size_t equality_switch_min_chain = 0)
      : compiled(filter),
        parity(std::move(compiled.predicates),
               MintermTreeEvaluator::kMaxLeavesPerTree,
               ordering,
               StringEqualityStrategy::Opaque,
               layout,
               OpaqueAtomMergingStrategy::Off,
               Evaluation::EvaluationContext{switches,
                                             compiled.query_catalog()
                                               .relevant_event_types()},
               option,
               equality_switch_min_chain,
               EqualitySwitchKeys::All,
               /*atom_order=*/nullptr,
               granularity) {}

  MintermTreeEvaluator& tree() { return parity.minterm; }
};

// Atoms tested by the tree / by the improved baseline (same switches) for one
// event.
size_t tree_tests(Built& built, Types::EventWrapper& event) {
  CEA::TestCounter counter;
  return built.tree().debug_path_tests(event, counter).tests;
}

size_t baseline_tests(Built& built, Types::EventWrapper& event) {
  CEA::TestCounter counter;
  return built.parity.improved.debug_tests(event, counter).tests;
}

}  // namespace

TEST_CASE("Split granularity: every shape keeps the baseline's bitsets",
          "[MintermTreeEvaluator][Optimizations][Split]") {
  for (const std::string& filter : shapes()) {
    for (SG granularity : {SG::Predicates, SG::Hybrid}) {
      for (SCS option : kAllOptions) {
        for (bool switches : {false, true}) {
          INFO("filter " << filter << "\ngranularity " << static_cast<int>(granularity)
                         << ", option " << static_cast<int>(option) << ", switches "
                         << switches);
          Built built(filter,
                      granularity,
                      option,
                      switches ? every_switch() : Evaluation::EngineSwitches{});
          INFO(built.tree().trees_to_string());
          for (auto& event : item39_grid()) built.parity.check(event);
        }
      }
    }
  }
}

TEST_CASE("Split granularity: every tree layout gives the same bitsets",
          "[MintermTreeEvaluator][Optimizations][Split][Layout]") {
  for (const std::string& filter : {kItem39Shapes[1], kItem39Shapes[3], kTaxisShaped}) {
    for (TLS layout : {TLS::Pointer,
                       TLS::PointerDirectEval,
                       TLS::ArrayCompact,
                       TLS::ArrayImplicit,
                       TLS::PointerBranch}) {
      INFO("filter " << filter << ", layout " << static_cast<int>(layout));
      Built built(filter,
                  SG::Predicates,
                  SCS::Both,
                  every_switch(),
                  AtomOrderingStrategy::AsDiscovered,
                  layout);
      for (auto& event : item39_grid()) built.parity.check(event);
    }
  }
}

TEST_CASE("Predicates: a compound predicate is one test, a one-atom predicate its atom",
          "[MintermTreeEvaluator][Optimizations][Split]") {
  // Two ORs of ANDs: 8 atoms, 2 tests.
  const std::string dnf = kItem39Shapes[1];
  Built atoms(dnf, SG::Atoms);
  Built whole(dnf, SG::Predicates);
  REQUIRE(atoms.tree().debug_atom_order(0).size() == 8);
  const std::vector<std::string> tests = whole.tree().debug_atom_order(0);
  INFO(whole.tree().trees_to_string());
  REQUIRE(tests.size() == 2);
  for (const std::string& test : tests) REQUIRE(test.find("OR") != std::string::npos);
  REQUIRE(whole.tree().describe().find("; split: predicates (") != std::string::npos);
  REQUIRE(atoms.tree().describe().find("split:") == std::string::npos);
  // At most one leaf per combination of the two predicates.
  REQUIRE(whole.tree().debug_leaf_count(0) <= 4);
  REQUIRE(whole.tree().debug_leaf_count(0) <= atoms.tree().debug_leaf_count(0));

  // One-atom predicates stay atoms: the tree is the atom tree.
  const std::string flat = "X[Integer1 = 1] AND X[Integer1 = 2] AND X[Integer2 > 11]";
  Built flat_atoms(flat, SG::Atoms);
  Built flat_whole(flat, SG::Predicates);
  REQUIRE(flat_whole.tree().debug_atom_order(0) == flat_atoms.tree().debug_atom_order(0));
  // Past the summary line (which names the option), the trees print the same.
  const std::string whole_text = flat_whole.tree().trees_to_string();
  const std::string atoms_text = flat_atoms.tree().trees_to_string();
  REQUIRE(whole_text.substr(whole_text.find('\n'))
          == atoms_text.substr(atoms_text.find('\n')));
}

TEST_CASE("Predicates: never more leaves than the atom tree on item 39's shapes",
          "[MintermTreeEvaluator][Optimizations][Split]") {
  for (const std::string& filter : shapes()) {
    INFO("filter " << filter);
    Built atoms(filter, SG::Atoms);
    Built whole(filter, SG::Predicates);
    REQUIRE(whole.tree().debug_leaf_count(0) <= atoms.tree().debug_leaf_count(0));
  }
}

TEST_CASE("Hybrid: shared atoms keep a predicate split, the others are tested whole",
          "[MintermTreeEvaluator][Optimizations][Split]") {
  // `Integer2 > 10` is in all three predicates: every predicate stays split,
  // so the tree is the atom tree.
  const std::string share = kItem39Shapes[4];
  Built atoms(share, SG::Atoms);
  Built hybrid(share, SG::Hybrid);
  REQUIRE(hybrid.tree().debug_atom_order(0) == atoms.tree().debug_atom_order(0));
  REQUIRE(hybrid.tree().describe().find("; split: hybrid (0 compound")
          != std::string::npos);

  // The two DNFs share no atom: both are tested whole, as with Predicates.
  const std::string dnf = kItem39Shapes[1];
  Built dnf_hybrid(dnf, SG::Hybrid);
  Built dnf_whole(dnf, SG::Predicates);
  REQUIRE(dnf_hybrid.tree().debug_atom_order(0) == dnf_whole.tree().debug_atom_order(0));

  // One shared atom splits only the predicates that contain it.
  const std::string mixed =
    "X[Integer1 = 1 AND Integer2 = 11] AND "
    "X[Integer1 = 1 AND Double1 > 1.5] AND "
    "X[Integer1 = 3 AND Integer2 = 13]";
  Built mixed_hybrid(mixed, SG::Hybrid);
  const std::vector<std::string> tests = mixed_hybrid.tree().debug_atom_order(0);
  INFO(mixed_hybrid.tree().trees_to_string());
  REQUIRE(tests.size() == 5);  // 2 + 2 atoms, then the third predicate whole
  REQUIRE(tests.back().find("AND") != std::string::npos);
  for (auto& event : item39_grid()) mixed_hybrid.parity.check(event);
}

TEST_CASE("Predicates: no event tests more atoms than the baseline",
          "[MintermTreeEvaluator][Optimizations][Split]") {
  // Per event at most the baseline's tests; in total fewer wherever one
  // predicate's answer tells something about another's (not on the OR shape:
  // its two ORs are independent, so the tree evaluates both, as the baseline).
  size_t configurations_with_fewer = 0, configurations = 0;
  for (const std::string& filter : shapes()) {
    for (SCS option : kAllOptions) {
      for (AtomOrderingStrategy ordering :
           {AtomOrderingStrategy::AsDiscovered,
            AtomOrderingStrategy::MostSharedAttributesFirst}) {
        for (int regime = 0; regime < 3; regime++) {
          const Evaluation::EngineSwitches switches = regime == 0
                                                        ? Evaluation::EngineSwitches{}
                                                        : (regime == 1 ? fold_only()
                                                                       : every_switch());
          INFO("filter " << filter << "\noption " << static_cast<int>(option)
                         << ", ordering " << static_cast<int>(ordering) << ", switches "
                         << regime);
          Built built(filter, SG::Predicates, option, switches, ordering);
          size_t tree_total = 0, baseline_total = 0;
          for (auto& event : item39_grid()) {
            const size_t tree = tree_tests(built, event);
            const size_t baseline = baseline_tests(built, event);
            REQUIRE(tree <= baseline);
            tree_total += tree;
            baseline_total += baseline;
          }
          REQUIRE(tree_total <= baseline_total);
          configurations++;
          if (tree_total < baseline_total) configurations_with_fewer++;
        }
      }
    }
  }
  // Every shape but the OR one.
  REQUIRE(configurations_with_fewer
          == configurations * (shapes().size() - 1) / shapes().size());
}

TEST_CASE("Atom trees: the tests counted are the decisions",
          "[MintermTreeEvaluator][Optimizations][Split]") {
  // With the type checks folded nothing is evaluated outside an atom tree, so
  // every decision is one atom (an equality switch counts as one, too), and
  // debug_path_tests agrees with debug_path_length: core_bench --path-diff's
  // counts mean what they meant before item 6.
  for (const std::string& filter : shapes()) {
    for (size_t min_chain : {0, 2}) {
      INFO("filter " << filter << ", equality switch " << min_chain);
      Built built(filter,
                  SG::Atoms,
                  SCS::Both,
                  every_switch(),
                  AtomOrderingStrategy::AsDiscovered,
                  TLS::PointerBranch,
                  min_chain);
      CEA::TestCounter counter;
      for (auto& event : item39_grid()) {
        const auto count = built.tree().debug_path_tests(event, counter);
        REQUIRE(count.tests == count.decisions);
        REQUIRE(count.decisions == built.tree().debug_path_length(event));
      }
    }
  }
}

TEST_CASE("Predicates on the taxis shape: what a failed conjunct no longer tells",
          "[MintermTreeEvaluator][Optimizations][Split]") {
  // Backlog item 6's worked example. The baseline evaluates each
  // `pickup = k AND dropoff = 10 + k` and stops at a false pickup.
  Built atoms(kTaxisShaped, SG::Atoms, SCS::Both, fold_only());
  Built whole(kTaxisShaped, SG::Predicates, SCS::Both, fold_only());
  INFO(atoms.tree().trees_to_string());
  INFO(whole.tree().trees_to_string());

  // A typical trip (no pickup matches): 3 tests everywhere.
  auto typical = make_event_type_1("s", 0, 10, 0.0, 0.0);
  REQUIRE(baseline_tests(whole, typical) == 3);
  REQUIRE(tree_tests(atoms, typical) == 3);
  REQUIRE(tree_tests(whole, typical) == 3);

  // pickup = 1, dropoff != 11: the first AND fails at its dropoff. The atom
  // tree knows the pickup is 1, so the other two predicates are false; the
  // whole-predicate tree only knows "not (pickup = 1 and dropoff = 11)", so it
  // still tests the other two.
  auto dropoff_missed = make_event_type_1("s", 1, 10, 0.0, 0.0);
  REQUIRE(baseline_tests(whole, dropoff_missed) == 4);
  REQUIRE(tree_tests(atoms, dropoff_missed) == 2);
  REQUIRE(tree_tests(whole, dropoff_missed) == 4);

  // pickup = 1, dropoff = 11: the first AND holds, which decides the others.
  auto matched = make_event_type_1("s", 1, 11, 0.0, 0.0);
  REQUIRE(baseline_tests(whole, matched) == 4);
  REQUIRE(tree_tests(whole, matched) == 2);
  REQUIRE(tree_tests(atoms, matched) <= 3);
}

TEST_CASE("Predicates with equality switches: one-atom chains still get a switch",
          "[MintermTreeEvaluator][Optimizations][Split][Switch]") {
  // Three one-atom equalities on Integer1 (a chain) next to a compound
  // predicate: the chain is switched, the compound is one test.
  const std::string filter =
    "X[Integer1 = 1] AND X[Integer1 = 2] AND X[Integer1 = 3] AND "
    "X[Integer2 = 11 OR Double1 > 1.5]";
  Built built(filter,
              SG::Predicates,
              SCS::Both,
              every_switch(),
              AtomOrderingStrategy::AsDiscovered,
              TLS::PointerBranch,
              /*equality_switch_min_chain=*/2);
  INFO(built.tree().describe());
  // The chain of three, in each event type's tree that has it.
  REQUIRE(built.tree().describe().find("largest 3, chains of at least 2")
          != std::string::npos);
  REQUIRE(built.tree().debug_atom_order(0).size() == 4);
  for (auto& event : item39_grid()) built.parity.check(event);
}

TEST_CASE("Predicates or Hybrid with a given atom order is refused",
          "[MintermTreeEvaluator][Optimizations][Split][AtomOrder]") {
  auto order = std::make_shared<AtomOrder>();
  order->shuffle_seed = 1;
  for (SG granularity : {SG::Predicates, SG::Hybrid}) {
    CompiledFilter compiled(kTaxisShaped);
    std::vector<std::shared_ptr<CEA::PhysicalPredicate>> predicates;
    for (auto& predicate : compiled.predicates)
      predicates.push_back(std::move(predicate));
    REQUIRE_THROWS_AS(MintermTreeEvaluator(predicates,
                                           MintermTreeEvaluator::kMaxLeavesPerTree,
                                           AtomOrderingStrategy::AsDiscovered,
                                           StringEqualityStrategy::Opaque,
                                           TLS::PointerBranch,
                                           OpaqueAtomMergingStrategy::Off,
                                           Evaluation::EvaluationContext{},
                                           SCS::Off,
                                           0,
                                           EqualitySwitchKeys::All,
                                           order,
                                           granularity),
                      std::invalid_argument);
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
