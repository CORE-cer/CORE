#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <numeric>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "shared/datatypes/aliases/event_type_id.hpp"

namespace CORE::Internal::Optimizations {

// An explicit order in which the minterm tree refines its atoms, per event
// type (backlog items 20 and 57). Optional: when given, it takes the place of
// AtomOrderingStrategy for the event types it lists; every other type keeps
// the strategy's order.
//
// Why it exists. The order decides which tests an event meets first, so it
// decides how many tests the average event takes (L̄), and the run time is
// about L̄ times the cost of a test. The order written in the query can be
// close to the worst (item 20: eq_ladder_16 takes 11.6 tests per event in its
// written order and 6.1 in the order of descending frequency). The engine
// itself reads no data while it builds a tree, so the order comes from
// outside: core_bench --order-search measures candidate orders on a sample of
// events and writes the best one to a file.
//
// The contract (what an order means):
//   * The key is the event type's id. Ids are given in declaration order, so
//     they are the same in every process that declares the same streams.
//   * The value is a permutation of 0..n-1, where n is the number of atoms
//     the tree of that type is built from, and index i names the i-th of
//     those atoms in discovery order (first seen in the query, the order
//     AtomOrderingStrategy::AsDiscovered refines them in). Entry k is the
//     atom refined k-th.
//   * An order of the wrong length or that is not a permutation is an error
//     (std::invalid_argument when the tree is built): it would mean the order
//     was found for a different query or strategy.
//
// What an order changes and what it never changes. Each tree is still built
// with the solver, so its leaves, their bitsets and every result are exact
// in any order; only the shape (which test comes first) changes. One
// consequence: with ShortCircuitStrategy::SkipDecidedAtoms, the promise
// "never tests an atom the short-circuiting baseline would skip" holds for
// discovery order only; in another order an event may take more tests than
// the baseline evaluates, which the search's score accounts for.
//
// Dependency-free (no Z3), like the *_strategy.hpp headers.
struct AtomOrder {
  std::map<Types::UniqueEventTypeId, std::vector<size_t>> per_event_type;

  // For tests only: every event type NOT listed above gets a pseudo-random
  // order drawn from this seed (and the type's id), so a whole test suite
  // can be rerun under arbitrary orders without knowing each tree's atoms
  // (CORE_TEST_ATOM_ORDER=random:<seed>). nullopt: unlisted types keep the
  // strategy's order.
  std::optional<uint64_t> shuffle_seed;

  // The order for `event_type`, or nullptr when it has none.
  const std::vector<size_t>* find(Types::UniqueEventTypeId event_type) const {
    auto it = per_event_type.find(event_type);
    return it == per_event_type.end() ? nullptr : &it->second;
  }
};

// The order a type without an explicit entry gets from `shuffle_seed`: a
// permutation of 0..n-1, the same for the same seed, type and n.
inline std::vector<size_t>
shuffled_atom_order(uint64_t seed, Types::UniqueEventTypeId event_type, size_t n) {
  std::vector<size_t> order(n);
  std::iota(order.begin(), order.end(), size_t{0});
  std::mt19937_64 rng(seed * 1000003U + event_type);
  // Fisher-Yates by hand: std::shuffle's sequence is not fixed by the standard.
  for (size_t i = n; i > 1; i--) {
    const size_t j = static_cast<size_t>(rng() % i);
    std::swap(order[i - 1], order[j]);
  }
  return order;
}

// Throws std::invalid_argument unless `order` is a permutation of 0..n-1.
inline void check_atom_permutation(const std::vector<size_t>& order,
                                   size_t n,
                                   Types::UniqueEventTypeId event_type) {
  const std::string where = "atom order for event type " + std::to_string(event_type);
  if (order.size() != n) {
    throw std::invalid_argument(
      where + ": has " + std::to_string(order.size()) + " entries, but the tree has "
      + std::to_string(n) + " atoms (an order found for another query or strategy?)");
  }
  std::vector<bool> seen(n, false);
  for (size_t index : order) {
    if (index >= n || seen[index]) {
      throw std::invalid_argument(where + ": not a permutation of 0.."
                                  + std::to_string(n - 1));
    }
    seen[index] = true;
  }
}

// `items` reordered by `order`: entry k of the result is items[order[k]].
// `order` must already be checked with check_atom_permutation.
template <typename T>
std::vector<T>
apply_atom_order(const std::vector<T>& items, const std::vector<size_t>& order) {
  std::vector<T> out;
  out.reserve(order.size());
  for (size_t index : order) out.push_back(items[index]);
  return out;
}

}  // namespace CORE::Internal::Optimizations
