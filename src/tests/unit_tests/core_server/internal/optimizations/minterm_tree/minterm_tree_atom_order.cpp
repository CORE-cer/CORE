// Backlog items 20 and 57 on real trees: an explicit order in which the
// minterm tree refines its atoms (AtomOrder, optimizations/atom_order.hpp),
// as core_bench --order-search finds it from event data. The trees come from
// CEQL and the original baseline is the ground truth (CeqlParityChecker): an
// order changes which test an event meets first, never the leaf's bitset.
// Also the hooks the search scores orders with (debug_path_atom_ids,
// debug_time_atoms). The Z3-free helpers are tested in tree_core/atom_order.cpp.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "test_support.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests {

namespace {

using SCS = ShortCircuitStrategy;

// event1 (type 0): String (pos 0), Integer1 (1), Integer2 (2), Double1 (3);
// event2 (type 1): Integer1 (0), Integer2 (1).
constexpr Types::UniqueEventTypeId kEvent1 = 0;
constexpr Types::UniqueEventTypeId kEvent2 = 1;

// A chain of three mutually exclusive string equalities: the shape of real
// taxis and stocks queries, where the order decides how far an event walks.
const std::string kStringChain =
  "X[String = 'a'] AND X[String = 'b'] AND X[String = "
  "'c']";

std::shared_ptr<const AtomOrder>
order_for(Types::UniqueEventTypeId event_type, std::vector<size_t> permutation) {
  auto order = std::make_shared<AtomOrder>();
  order->per_event_type[event_type] = std::move(permutation);
  return order;
}

CeqlParityChecker checker(const std::string& filter,
                          std::shared_ptr<const AtomOrder> order,
                          SCS short_circuit = SCS::Off,
                          size_t min_chain = 0) {
  Evaluation::EngineSwitches switches;
  switches.specialize_weak_attributes = true;
  switches.inline_literal_comparisons = true;
  return CeqlParityChecker(filter,
                           process_catalog,
                           StringEqualityStrategy::InternedEquality,
                           OpaqueAtomMergingStrategy::StructurallyIdentical,
                           TreeLayoutStrategy::PointerBranch,
                           switches,
                           short_circuit,
                           min_chain,
                           EqualitySwitchKeys::IntegersOnly,
                           std::move(order));
}

// Mostly 'c' (the last test in the written order), then a, b and a miss.
std::vector<Types::EventWrapper> string_events() {
  std::vector<Types::EventWrapper> result;
  for (int i = 0; i < 10; i++) result.push_back(make_event_type_1("c", i, i, 0.5, 1.0));
  for (const char* s : {"a", "b", "z"})
    result.push_back(make_event_type_1(s, 1, 2, 0.5, 1.0));
  return result;
}

// Checks every event against the baseline and returns the total path length.
size_t check_all(CeqlParityChecker& c, std::vector<Types::EventWrapper> all) {
  size_t steps = 0;
  for (Types::EventWrapper& event : all) {
    c.check(event);
    steps += c.checker.minterm.debug_path_length(event);
  }
  return steps;
}

}  // namespace

TEST_CASE("A given atom order is the order the tree refines in, with the same answers",
          "[MintermTreeEvaluator][Optimizations][AtomOrder]") {
  for (SCS short_circuit : {SCS::Off, SCS::Both}) {
    INFO("short-circuit " << static_cast<int>(short_circuit));
    CeqlParityChecker written = checker(kStringChain, nullptr, short_circuit);
    CeqlParityChecker reversed = checker(kStringChain,
                                         order_for(kEvent1, {2, 1, 0}),
                                         short_circuit);
    const std::vector<std::string> discovery = written.checker.minterm.debug_atom_order(
      kEvent1);
    REQUIRE(discovery.size() == 3);
    CHECK(reversed.checker.minterm.debug_atom_order(kEvent1)
          == std::vector<std::string>{discovery[2], discovery[1], discovery[0]});
    CHECK(reversed.checker.minterm.describe().find("atom order: given (1 event types)")
          != std::string::npos);
    CHECK(written.checker.minterm.describe().find("atom order") == std::string::npos);

    // Same answers; 'c' events stop at the first test instead of the third.
    const size_t written_steps = check_all(written, string_events());
    const size_t reversed_steps = check_all(reversed, string_events());
    CHECK(reversed_steps < written_steps);
  }
}

TEST_CASE("An event type the order does not list keeps discovery order",
          "[MintermTreeEvaluator][Optimizations][AtomOrder]") {
  // Integer1 exists in both event types, so both get a tree; only event2's
  // order is given.
  const std::string filter = "X[Integer1 > 5] AND X[Integer2 > 3] AND X[Integer1 < 9]";
  CeqlParityChecker written = checker(filter, nullptr);
  CeqlParityChecker given = checker(filter, order_for(kEvent2, {1, 2, 0}));
  CHECK(given.checker.minterm.debug_atom_order(kEvent1)
        == written.checker.minterm.debug_atom_order(kEvent1));
  const std::vector<std::string> discovery = written.checker.minterm.debug_atom_order(
    kEvent2);
  REQUIRE(discovery.size() == 3);
  CHECK(given.checker.minterm.debug_atom_order(kEvent2)
        == std::vector<std::string>{discovery[1], discovery[2], discovery[0]});
  std::vector<Types::EventWrapper> all;
  for (int64_t i = 0; i < 12; i++) {
    all.push_back(make_event_type_1("s", i, i % 6, 0.5, 1.0));
    all.push_back(make_event_type_2(i, (i + 3) % 6));
  }
  check_all(given, std::move(all));
}

TEST_CASE("An atom order of the wrong size or with repeats is refused",
          "[MintermTreeEvaluator][Optimizations][AtomOrder]") {
  CHECK_THROWS_AS(checker(kStringChain, order_for(kEvent1, {0, 1})),
                  std::invalid_argument);
  CHECK_THROWS_AS(checker(kStringChain, order_for(kEvent1, {0, 1, 1})),
                  std::invalid_argument);
  CHECK_THROWS_AS(checker(kStringChain, order_for(kEvent1, {0, 1, 3})),
                  std::invalid_argument);
}

TEST_CASE("A shuffle seed gives every type a repeatable order and the same answers",
          "[MintermTreeEvaluator][Optimizations][AtomOrder]") {
  const std::string filter =
    "X[Integer1 = 1] AND X[Integer1 = 4] AND X[Integer2 > 2] AND X[String = 'a'] AND "
    "X[Integer1 = 7]";
  CeqlParityChecker written = checker(filter, nullptr);
  size_t orders_that_differ = 0;
  for (uint64_t seed = 0; seed < 6; seed++) {
    INFO("seed " << seed);
    auto order = std::make_shared<AtomOrder>();
    order->shuffle_seed = seed;
    CeqlParityChecker first = checker(filter, order, SCS::Both, 2);
    CeqlParityChecker again = checker(filter, order, SCS::Both, 2);
    CHECK(first.checker.minterm.debug_atom_order(kEvent1)
          == again.checker.minterm.debug_atom_order(kEvent1));
    if (first.checker.minterm.debug_atom_order(kEvent1)
        != written.checker.minterm.debug_atom_order(kEvent1)) {
      orders_that_differ++;
    }
    std::vector<Types::EventWrapper> all;
    for (int64_t i = -1; i < 9; i++) {
      for (const char* s : {"a", "b"})
        all.push_back(make_event_type_1(s, i, i % 5, 0.5, 1.0));
      all.push_back(make_event_type_2(i, i % 5));
    }
    check_all(first, std::move(all));
  }
  CHECK(orders_that_differ >= 4);
}

TEST_CASE("The order-search hooks: path atom ids and atom costs",
          "[MintermTreeEvaluator][Optimizations][AtomOrder]") {
  // With and without an equality switch (a switch step reports the id of its
  // chain's first atom), in the written and a given order.
  const std::string filter =
    "X[Integer1 = 1] AND X[Integer1 = 4] AND X[Integer1 = 7] AND X[Integer2 > "
    "2]";
  for (size_t min_chain : {size_t{0}, size_t{2}}) {
    for (bool reorder : {false, true}) {
      INFO("min chain " << min_chain << ", reordered " << reorder);
      CeqlParityChecker c = checker(filter,
                                    reorder ? order_for(kEvent1, {3, 2, 1, 0}) : nullptr,
                                    SCS::Both,
                                    min_chain);
      MintermTreeEvaluator& tree = c.checker.minterm;
      const size_t n = tree.debug_atom_count(kEvent1);
      CHECK(n == 4);
      std::vector<Types::EventWrapper> all;
      for (int64_t i = 0; i < 9; i++)
        all.push_back(make_event_type_1("s", i, i % 5, 0.5, 1.0));
      for (Types::EventWrapper& event : all) {
        const std::vector<size_t> ids = tree.debug_path_atom_ids(event);
        CHECK(ids.size() == tree.debug_path_length(event));
        REQUIRE(!ids.empty());
        CHECK(ids.front() == 0);  // the root tests the first atom refined
        for (size_t id : ids) CHECK(id < n);
      }
      const std::vector<double> costs = tree.debug_time_atoms(kEvent1, all, 2);
      REQUIRE(costs.size() == n);
      for (double cost : costs) CHECK(cost >= 0.0);
      // A type without a tree has no atoms to report.
      CHECK(tree.debug_atom_count(7) == 0);
    }
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
