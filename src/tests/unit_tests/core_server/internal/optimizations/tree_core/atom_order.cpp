// The Z3-free helpers of AtomOrder (backlog items 20/57,
// optimizations/atom_order.hpp): checking that an order is a permutation,
// applying it, and the test-only shuffled order. The order on real trees is
// tested in minterm_tree/minterm_tree_atom_order.cpp.

#include "core_server/internal/optimizations/atom_order.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore {

TEST_CASE("check_atom_permutation accepts permutations and refuses anything else",
          "[Optimizations][AtomOrder]") {
  CHECK_NOTHROW(check_atom_permutation({2, 0, 1}, 3, 0));
  CHECK_NOTHROW(check_atom_permutation({0}, 1, 0));
  CHECK_THROWS_AS(check_atom_permutation({0, 1}, 3, 0), std::invalid_argument);
  CHECK_THROWS_AS(check_atom_permutation({0, 1, 2, 3}, 3, 0), std::invalid_argument);
  CHECK_THROWS_AS(check_atom_permutation({0, 0, 1}, 3, 0), std::invalid_argument);
  CHECK_THROWS_AS(check_atom_permutation({0, 1, 3}, 3, 0), std::invalid_argument);
}

TEST_CASE("apply_atom_order puts items[order[k]] at position k",
          "[Optimizations][AtomOrder]") {
  const std::vector<std::string> items{"a", "b", "c", "d"};
  CHECK(apply_atom_order(items, {3, 1, 0, 2})
        == std::vector<std::string>{"d", "b", "a", "c"});
  CHECK(apply_atom_order(items, {0, 1, 2, 3}) == items);
}

TEST_CASE("find returns the listed type's order and nullptr otherwise",
          "[Optimizations][AtomOrder]") {
  AtomOrder order;
  order.per_event_type[4] = {1, 0};
  REQUIRE(order.find(4) != nullptr);
  CHECK(*order.find(4) == std::vector<size_t>{1, 0});
  CHECK(order.find(5) == nullptr);
}

TEST_CASE("shuffled_atom_order is a permutation, repeatable, and depends on the seed",
          "[Optimizations][AtomOrder]") {
  std::set<std::vector<size_t>> distinct;
  for (uint64_t seed = 0; seed < 20; seed++) {
    const std::vector<size_t> order = shuffled_atom_order(seed, 3, 8);
    CHECK_NOTHROW(check_atom_permutation(order, 8, 3));
    CHECK(order == shuffled_atom_order(seed, 3, 8));
    distinct.insert(order);
  }
  CHECK(distinct.size() >= 15);
  // The event type takes part too, so two types of one query differ.
  CHECK(shuffled_atom_order(1, 0, 8) != shuffled_atom_order(1, 1, 8));
  CHECK(shuffled_atom_order(7, 0, 0).empty());
  CHECK(shuffled_atom_order(7, 0, 1) == std::vector<size_t>{0});
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore
