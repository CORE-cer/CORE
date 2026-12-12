#pragma once

// core_bench --order-search (backlog items 20 and 57): find, offline, the
// order in which the minterm tree should refine its atoms, from real events.
//
// The idea. The run time of the tree is about (tests per event) x (cost of a
// test). Which tests an event meets, and how many, depends on the order the
// atoms were refined in, and the order written in the query can be close to
// the worst (item 20). The engine reads no data while it builds a tree, so
// this search does it outside: it builds the query again for each candidate
// order (AtomOrder, optimizations/atom_order.hpp), walks a training sample of
// events through the tree, and keeps the order with the lowest score.
//   * score "tests" (item 20): the mean number of tests per event, L̄
//     (debug_path_length; an equality switch is one step).
//   * score "cost" (item 57): the mean over events of the summed cost of the
//     tests on the event's path, each atom's cost measured beforehand by
//     timing its eval() over the sample (debug_time_atoms). It differs from
//     "tests" only where atoms of very different cost (LIKE, arithmetic) are
//     mixed.
// Rebuilding (rather than swapping two levels inside one tree) keeps every
// pass of the real build exact: the solver's pruning, the short-circuit
// passes (items 36/38), reduce() and the equality switches all depend on the
// order, and a rebuilt tree is exactly what the engine would run.
//
// The search, per event type (each type has its own tree, so types are
// searched one at a time, the others left in discovery order):
//   1. Starting orders: discovery (the query's order); descending P(true)
//      (item 20's rule for a chain of mutually exclusive equalities: the most
//      frequent match first); ascending P(true) (an AND's rule: the test most
//      likely to fail first); for "cost" also ascending cost / P(false) (the
//      classic rule for testing an AND chain in sequence). P(true) is each
//      atom's frequency on the training sample.
//   2. Sifting (Rudell 1993, used for expected path length by Ebendt et al.
//      2004) from the best start: each atom in turn is moved to every other
//      position and the best position is kept; passes repeat until one
//      changes nothing, or until the time budget runs out.
// The score is computed on the training part of the events (a prefix of the
// stream); the final report also scores the kept orders on the rest of the
// stream (held out) and on all of it, so over-fitting to the prefix shows.
//
// Never used by the engine; needs a tree strategy, hence a build with -o.

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/optimized_predicate_evaluator.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::Benchmarking::OrderSearch {

enum class Score { Tests, Cost };

// The least a test is charged in the "cost" score, in ns. Measured with the
// event in cache (debug_time_atoms), a plain comparison can read as ~0: the
// CPU overlaps it with the call before it. A walk still pays a call and a
// branch per test (the branch-walk refit puts a decision at ~2.3 ns in the
// improved engine), so a cheap test is never free.
constexpr double kMinAtomCostNs = 1.0;

// A built query whose tree evaluator can be scored. `keep_alive` owns
// whatever the evaluator still reads (the bench engine and its catalog).
struct Built {
  std::shared_ptr<void> keep_alive;
  std::shared_ptr<Optimizations::OptimizedPredicateEvaluator> evaluator;
};

// Builds the query with the given order (nullptr = discovery order).
using BuildFn = std::function<Built(std::shared_ptr<const Optimizations::AtomOrder>)>;

// One candidate order and its scores (NaN where not computed / no events).
struct Scored {
  std::string label;
  std::vector<size_t> order;
  double train = std::numeric_limits<double>::quiet_NaN();
  double rest = std::numeric_limits<double>::quiet_NaN();
  double all = std::numeric_limits<double>::quiet_NaN();
  // Mean tests per event on all events, whatever the score (to compare a
  // cost-searched order's path length with the others).
  double tests_all = std::numeric_limits<double>::quiet_NaN();
};

struct TypeResult {
  Types::UniqueEventTypeId event_type = 0;
  size_t atoms = 0;
  size_t train_events = 0;
  size_t rest_events = 0;
  std::vector<std::string> names;  // discovery order
  std::vector<double> p_true;      // discovery order, on the training events
  std::vector<double> cost_ns;     // discovery order
  std::vector<Scored> starts;      // discovery first
  Scored best;
  size_t builds = 0;
  size_t passes = 0;
  bool budget_hit = false;
  std::string skipped;  // non-empty: why this type was not searched
};

namespace Detail {

inline double mean_score(Optimizations::OptimizedPredicateEvaluator& evaluator,
                         std::vector<Types::EventWrapper>& events,
                         Score score,
                         const std::vector<size_t>& order,
                         const std::vector<double>& cost_by_discovery) {
  if (events.empty()) return std::numeric_limits<double>::quiet_NaN();
  double total = 0;
  for (Types::EventWrapper& event : events) {
    if (score == Score::Tests) {
      total += static_cast<double>(evaluator.debug_path_length(event));
    } else {
      // Atom ids follow the refine order: id k is discovery atom order[k].
      for (size_t id : evaluator.debug_path_atom_ids(event)) {
        total += cost_by_discovery[order[id]];
      }
    }
  }
  return total / static_cast<double>(events.size());
}

inline std::vector<size_t> identity(size_t n) {
  std::vector<size_t> order(n);
  std::iota(order.begin(), order.end(), size_t{0});
  return order;
}

// Indices 0..n-1 sorted by key, ties kept in discovery order.
inline std::vector<size_t> sorted_by(const std::vector<double>& key) {
  std::vector<size_t> order = identity(key.size());
  std::stable_sort(order.begin(), order.end(), [&key](size_t a, size_t b) {
    return key[a] < key[b];
  });
  return order;
}

}  // namespace Detail

// Searches one event type. `train` / `rest` are that type's events (the
// stream's prefix and the remainder). `others` is the order already chosen for
// other types (kept in every build, so multi-type queries are consistent).
inline TypeResult search_type(const BuildFn& build,
                              Types::UniqueEventTypeId event_type,
                              std::vector<Types::EventWrapper>& train,
                              std::vector<Types::EventWrapper>& rest,
                              Score score,
                              double budget_seconds,
                              const Optimizations::AtomOrder& others) {
  using Clock = std::chrono::steady_clock;
  const auto deadline = Clock::now()
                        + std::chrono::duration_cast<Clock::duration>(
                          std::chrono::duration<double>(budget_seconds));
  TypeResult result;
  result.event_type = event_type;
  result.train_events = train.size();
  result.rest_events = rest.size();

  // The discovery-order build: atom names, frequencies and costs come from it
  // (with no order given, atom id k is discovery atom k).
  Built discovery = build(nullptr);
  const size_t n = discovery.evaluator->debug_atom_count(event_type);
  result.atoms = n;
  if (n == 0) {
    result.skipped = "no tree for this event type (evaluated directly)";
    return result;
  }
  result.names = discovery.evaluator->debug_atom_order(event_type);
  if (n <= 63) {
    std::vector<size_t> hits(n, 0);
    for (Types::EventWrapper& event : train) {
      std::optional<uint64_t> mask = discovery.evaluator->debug_atom_mask(event);
      if (!mask) continue;
      for (size_t k = 0; k < n; k++) hits[k] += (*mask >> k) & 1U;
    }
    for (size_t k = 0; k < n; k++) {
      result.p_true.push_back(train.empty() ? 0.0
                                            : static_cast<double>(hits[k])
                                                / static_cast<double>(train.size()));
    }
  }
  result.cost_ns = discovery.evaluator->debug_time_atoms(event_type, train, /*repeats=*/15);
  // What the "cost" score charges per test (see kMinAtomCostNs).
  std::vector<double> charged;
  for (double cost : result.cost_ns) charged.push_back(std::max(cost, kMinAtomCostNs));
  if (n == 1) {
    result.skipped = "one atom, nothing to order";
    return result;
  }

  // Builds the query with `order` for this type and scores it on `events`.
  // An order under which the type ends up without a tree (leaf cap) scores
  // +infinity, so it is never kept.
  auto score_on = [&](const std::vector<size_t>& order,
                      std::vector<Types::EventWrapper>& events,
                      Score which) {
    auto atom_order = std::make_shared<Optimizations::AtomOrder>(others);
    atom_order->per_event_type[event_type] = order;
    Built built = build(atom_order);
    result.builds++;
    if (built.evaluator->debug_atom_count(event_type) != n) {
      return std::numeric_limits<double>::infinity();
    }
    return Detail::mean_score(*built.evaluator, events, which, order, charged);
  };

  // 1. Starting orders.
  std::vector<std::pair<std::string, std::vector<size_t>>> starts;
  starts.emplace_back("discovery", Detail::identity(n));
  if (!result.p_true.empty()) {
    std::vector<double> minus_p(n), p(n);
    for (size_t k = 0; k < n; k++) {
      minus_p[k] = -result.p_true[k];
      p[k] = result.p_true[k];
    }
    starts.emplace_back("p_true_desc", Detail::sorted_by(minus_p));
    starts.emplace_back("p_true_asc", Detail::sorted_by(p));
    if (score == Score::Cost && result.cost_ns.size() == n) {
      std::vector<double> ratio(n);
      for (size_t k = 0; k < n; k++) {
        const double p_false = 1.0 - result.p_true[k];
        ratio[k] = p_false > 0 ? charged[k] / p_false
                               : std::numeric_limits<double>::infinity();
      }
      starts.emplace_back("cost_over_p_false", Detail::sorted_by(ratio));
    }
  }
  Scored current;
  current.train = std::numeric_limits<double>::infinity();
  for (auto& [label, order] : starts) {
    Scored s;
    s.label = label;
    s.order = order;
    s.train = score_on(order, train, score);
    result.starts.push_back(s);
    if (s.train < current.train) current = s;
  }

  // 2. Sifting from the best start. An improvement must beat the current
  // score by a relative 1e-9, so float noise never loops.
  bool improved = true;
  while (improved && !result.budget_hit) {
    improved = false;
    result.passes++;
    for (size_t atom : Detail::identity(n)) {
      if (Clock::now() > deadline) {
        result.budget_hit = true;
        break;
      }
      std::vector<size_t> without = current.order;
      const size_t from = static_cast<size_t>(
        std::find(without.begin(), without.end(), atom) - without.begin());
      without.erase(without.begin() + static_cast<std::ptrdiff_t>(from));
      Scored best_move = current;
      for (size_t to = 0; to < n; to++) {
        if (to == from) continue;
        if (Clock::now() > deadline) {
          result.budget_hit = true;
          break;
        }
        std::vector<size_t> candidate = without;
        candidate.insert(candidate.begin() + static_cast<std::ptrdiff_t>(to), atom);
        const double s = score_on(candidate, train, score);
        if (s < best_move.train * (1 - 1e-9)) {
          best_move.order = std::move(candidate);
          best_move.train = s;
        }
      }
      if (best_move.train < current.train * (1 - 1e-9)) {
        current.order = best_move.order;
        current.train = best_move.train;
        current.label = "sifted";
        improved = true;
      }
    }
  }
  result.best = current;

  // Final report: the starts and the kept order on the held-out rest and on
  // all events, in the search's score and in tests per event.
  auto report = [&](Scored& s) {
    auto atom_order = std::make_shared<Optimizations::AtomOrder>(others);
    atom_order->per_event_type[event_type] = s.order;
    Built built = build(atom_order);
    auto& evaluator = *built.evaluator;
    const double train_score = Detail::mean_score(evaluator,
                                                  train,
                                                  score,
                                                  s.order,
                                                  charged);
    const double rest_score = Detail::mean_score(evaluator, rest, score, s.order, charged);
    s.rest = rest_score;
    // The mean over all events, from the two parts' means.
    const double nt = static_cast<double>(train.size());
    const double nr = static_cast<double>(rest.size());
    s.all = rest.empty() ? train_score : (train_score * nt + rest_score * nr) / (nt + nr);
    const double tests_train = Detail::mean_score(evaluator,
                                                  train,
                                                  Score::Tests,
                                                  s.order,
                                                  charged);
    const double tests_rest = Detail::mean_score(evaluator,
                                                 rest,
                                                 Score::Tests,
                                                 s.order,
                                                 charged);
    s.tests_all = rest.empty() ? tests_train
                               : (tests_train * nt + tests_rest * nr) / (nt + nr);
  };
  for (Scored& s : result.starts) report(s);
  report(result.best);
  return result;
}

}  // namespace CORE::Internal::Benchmarking::OrderSearch
