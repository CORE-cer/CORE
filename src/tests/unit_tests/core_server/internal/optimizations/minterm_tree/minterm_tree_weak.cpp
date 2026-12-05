// Backlog item 8 (EngineSwitches::specialize_weak_attributes) on the minterm
// tree: the trees are built from the query's own (weakly typed) atoms, then each
// atom of an event type's tree is replaced by its copy specialized for that
// type, and so are the predicates evaluated outside the trees. The original
// baseline (no switch) is the ground truth throughout: CeqlParityChecker also
// checks the baseline built with the switch. The Z3-free parts (specialize_for
// itself, the baseline plans) are in tree_core/specialize.cpp. Item 55
// (EngineSwitches::inline_literal_comparisons, tag [Lit]) refines the copies:
// an attribute compared with a literal becomes one CompareWithConstant atom.

#include <algorithm>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "test_support.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests {

namespace {

using TLS = TreeLayoutStrategy;

constexpr TLS kAllLayouts[] = {TLS::Pointer,
                               TLS::PointerDirectEval,
                               TLS::ArrayCompact,
                               TLS::ArrayImplicit,
                               TLS::PointerBranch};

const std::vector<std::string> kFilters = {
  "X[Integer1 > 5] AND Y[Integer2 < 3]",  // a tree for each type
  "X[Integer1 > 5] AND X[Integer1 > 7]",  // related atoms
  "X[Double1 > 2.5]",                     // event2 has no tree
  "X[Integer1 > 5 OR Double1 > 2.5]",     // a weak OR
  "X[Integer1 + Integer2 * 2 > 6] AND X[Integer1 % 3 = 0]",
  "X[Double1 + 0.5 > 2.5] AND X[String = 'a']",  // opaque atoms
  "X[String LIKE 'a.*'] AND X[Integer1 LIKE '6.*']",
  "X[Integer2 != 0 AND Integer1 / Integer2 > 1] AND X[Integer1 > 5]",
  "X[5 < Integer1] AND X[2.5 >= Double1] AND X[String != 'a']",  // literal on the left
};

Evaluation::EngineSwitches
weak_switches(bool fold = false, bool by_reference = false, bool inline_literals = false) {
  Evaluation::EngineSwitches switches;
  switches.specialize_weak_attributes = true;
  switches.fold_type_checks = fold;
  switches.bitset_by_reference = by_reference;
  switches.inline_literal_comparisons = inline_literals;
  return switches;
}

CeqlParityChecker
checker(const std::string& filter, TLS layout, Evaluation::EngineSwitches switches) {
  return CeqlParityChecker(filter,
                           process_catalog,
                           StringEqualityStrategy::InternedEquality,
                           OpaqueAtomMergingStrategy::StructurallyIdentical,
                           layout,
                           switches);
}

std::vector<Types::EventWrapper> sample_events() {
  std::vector<Types::EventWrapper> events;
  for (int64_t i : {0, 3, 6, 9}) {
    for (int64_t j : {0, 1, 2}) {
      events.push_back(
        make_event_type_1(j == 1 ? "a" : "b", i, j, 0.5 * static_cast<double>(i), 1.0));
      events.push_back(make_event_type_2(i, j));
    }
  }
  return events;
}

}  // namespace

TEST_CASE("Specialized weak attributes give the original bitsets through every layout",
          "[MintermTreeEvaluator][Optimizations][Weak][Specialize][Lit]") {
  for (const std::string& filter : kFilters) {
    for (TLS layout : kAllLayouts) {
      for (int combination = 0; combination < 8; combination++) {
        const bool fold = (combination & 1) != 0;
        const bool by_reference = (combination & 2) != 0;
        const bool inline_literals = (combination & 4) != 0;
        INFO("filter: " << filter << ", layout " << static_cast<int>(layout)
                        << ", fold: " << fold << ", ref: " << by_reference
                        << ", lit: " << inline_literals);
        CeqlParityChecker parity = checker(filter,
                                           layout,
                                           weak_switches(fold,
                                                         by_reference,
                                                         inline_literals));
        for (Types::EventWrapper& event : sample_events()) {
          parity.check(event);
        }
      }
    }
  }
}

TEST_CASE("Specializing the atoms changes no tree: same leaves, same walk, same print",
          "[MintermTreeEvaluator][Optimizations][Weak][Specialize][Lit]") {
  for (const std::string& filter : kFilters) {
    for (TLS layout : kAllLayouts) {
      for (bool inline_literals : {false, true}) {
        INFO("filter: " << filter << ", layout " << static_cast<int>(layout)
                        << ", lit: " << inline_literals);
        CeqlParityChecker off = checker(filter, layout, {});
        CeqlParityChecker on = checker(filter,
                                       layout,
                                       weak_switches(false, false, inline_literals));
        for (Types::UniqueEventTypeId type :
             {Types::UniqueEventTypeId{0}, Types::UniqueEventTypeId{1}}) {
          REQUIRE(on.checker.minterm.debug_leaf_count(type)
                  == off.checker.minterm.debug_leaf_count(type));
          REQUIRE(on.checker.minterm.debug_atom_order(type)
                  == off.checker.minterm.debug_atom_order(type));
        }
        for (Types::EventWrapper& event : sample_events()) {
          REQUIRE(on.checker.minterm.debug_path_length(event)
                  == off.checker.minterm.debug_path_length(event));
          // The walk benchmark's recorded outcomes (they call the atoms too).
          REQUIRE(on.checker.minterm.debug_atom_mask(event)
                  == off.checker.minterm.debug_atom_mask(event));
        }
        // The printed trees name the query's own atoms, so they only differ in
        // the note that the switch is on.
        const std::string note = inline_literals ? "; weak attributes specialized "
                                                   "(literal comparisons inlined)"
                                                 : "; weak attributes specialized";
        std::string printed = on.checker.minterm.trees_to_string();
        const size_t at = printed.find(note);
        REQUIRE(at != std::string::npos);
        printed.erase(at, note.size());
        REQUIRE(printed == off.checker.minterm.trees_to_string());
      }
    }
  }
}

TEST_CASE("Inlined, the tree's literal comparisons are CompareWithConstant atoms",
          "[MintermTreeEvaluator][Optimizations][Weak][Specialize][Lit]") {
  // event1: String (pos 0), Integer1 (1), Integer2 (2), Double1 (3).
  const std::string filter =
    "X[5 < Integer1] AND X[Integer2 = 1] AND X[Integer1 + 1 > "
    "3]";
  for (TLS layout : kAllLayouts) {
    INFO("layout " << static_cast<int>(layout));
    CeqlParityChecker plain = checker(filter, layout, weak_switches());
    CeqlParityChecker inlined = checker(filter, layout, weak_switches(false, false, true));
    const std::vector<std::string> before = plain.checker.minterm.debug_walked_atoms(0);
    const std::vector<std::string> after = inlined.checker.minterm.debug_walked_atoms(0);
    INFO("before: " << before.size() << " atoms, after: " << after.size());
    REQUIRE(before.size() == after.size());
    // CompareWithConstant prints "Event[pos] op value"; a literal on the left
    // is mirrored. The arithmetic comparison stays a CompareMathExprs.
    auto has = [](const std::vector<std::string>& atoms, const std::string& text) {
      return std::find(atoms.begin(), atoms.end(), text) != atoms.end();
    };
    REQUIRE(has(before, "5<Attribute[1]"));
    REQUIRE(has(after, "Event[1] > 5"));
    REQUIRE(has(before, "Attribute[2]==1"));
    REQUIRE(has(after, "Event[2] == 1"));
    REQUIRE(has(after, "(Attribute[1] + 1)>3"));
    for (Types::EventWrapper& event : sample_events()) {
      inlined.check(event);
    }
  }
}

TEST_CASE("The walk benchmark hooks work on specialized atoms",
          "[MintermTreeEvaluator][Optimizations][Weak][Specialize]") {
  for (TLS layout : kAllLayouts) {
    INFO("layout " << static_cast<int>(layout));
    CeqlParityChecker parity = checker("X[Integer1 > 5] AND X[Integer2 = 1]",
                                       layout,
                                       weak_switches());
    MintermTreeEvaluator& minterm = parity.checker.minterm;
    std::vector<Types::EventWrapper> events;
    for (Types::EventWrapper& event : sample_events()) {
      if (event.get_unique_event_type_id() == 0) events.push_back(std::move(event));
    }
    size_t expected = 0;
    std::vector<uint64_t> masks;
    for (Types::EventWrapper& event : events) {
      expected += minterm.debug_path_length(event);
      std::optional<uint64_t> mask = minterm.debug_atom_mask(event);
      REQUIRE(mask.has_value());
      masks.push_back(mask.value_or(0));
    }
    REQUIRE(expected > 0);
    REQUIRE(minterm.debug_walk_with_masks(0, masks) == expected);
    REQUIRE(minterm.debug_walk_with_eval(0, events) == expected);
  }
}

TEST_CASE("A type over the leaf cap is evaluated directly with specialized predicates",
          "[MintermTreeEvaluator][Optimizations][Weak][Specialize][Lit]") {
  for (int combination = 0; combination < 4; combination++) {
    const bool fold = (combination & 1) != 0;
    const bool inline_literals = (combination & 2) != 0;
    for (TLS layout : kAllLayouts) {
      INFO("fold: " << fold << ", lit: " << inline_literals << ", layout "
                    << static_cast<int>(layout));
      CompiledFilter compiled(
        "X[Integer1 > 5] AND X[Integer2 = 1] AND X[Integer1 - Integer2 > 2] AND "
        "X[Integer1 > 3 OR Double1 < 2.0]");
      const Evaluation::EvaluationContext
        context{weak_switches(fold, /*by_reference=*/true, inline_literals),
                compiled.query_catalog().relevant_event_types()};
      ParityChecker parity(std::move(compiled.predicates),
                           /*max_leaves_per_tree=*/2,
                           AtomOrderingStrategy::AsDiscovered,
                           StringEqualityStrategy::Opaque,
                           layout,
                           OpaqueAtomMergingStrategy::Off,
                           context);
      REQUIRE(parity.minterm.uses_direct_evaluation(0));
      REQUIRE(parity.minterm.uses_direct_evaluation(1));
      for (Types::EventWrapper& event : sample_events()) {
        parity.check(event);
      }
    }
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
