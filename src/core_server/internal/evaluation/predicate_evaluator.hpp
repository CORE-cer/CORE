#pragma once

#include <cassert>
#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tracy/Tracy.hpp>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/test_counter.hpp"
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
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/bitset.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::Evaluation {

struct PredicateEvaluator {
  std::vector<std::shared_ptr<CEA::PhysicalPredicate>> predicates;

  // Optional replacement for the evaluation loop below, selected per query by
  // `strategy` (null means "use the loop"). Copies of a PredicateEvaluator
  // (e.g. one per PARTITION BY partition) share the same instance, so it is
  // built only once per query. It also keeps its own shared_ptrs to the
  // predicates, so it stays valid however the copies come and go.
  std::shared_ptr<Optimizations::OptimizedPredicateEvaluator> optimized_evaluator;

  // The engine switches this query was built with (evaluation_context.hpp).
  EngineSwitches switches;

  // The baseline's per-event-type precomputation (EngineSwitches
  // fold_type_checks, backlog item 18; specialize_weak_attributes, item 8).
  // For one event type: `base` holds the bits that are a constant for that
  // type (the folded type checks), `run` the predicates still evaluated on
  // every event of it: copies specialized for the type (item 8, owned by the
  // plan) or the query's own predicates.
  //
  // How `run` is evaluated depends on fold_type_checks, so that each switch
  // only changes what it is about:
  //   - on: `run` leaves out the predicates that cannot hold for the type (not
  //     admitted, not admitting any type: their bit stays 0, what operator()
  //     returns for them) and the rest go through eval() directly, since the
  //     admitted-type check operator() would do could only pass;
  //   - off (`gated`): every predicate is there and goes through operator(),
  //     admitted-type check included, exactly as without any switch.
  struct TypePlan {
    Bitset base;
    std::vector<std::pair<size_t, CEA::PhysicalPredicate*>> run;
    bool gated = false;
    std::vector<std::unique_ptr<CEA::PhysicalPredicate>> owned;

    // Move-only, and explicitly so: it owns the copies, and a vector of plans
    // must not try to copy them when it grows.
    TypePlan() = default;
    ~TypePlan() = default;
    TypePlan(const TypePlan&) = delete;
    TypePlan& operator=(const TypePlan&) = delete;
    TypePlan(TypePlan&&) = default;
    TypePlan& operator=(TypePlan&&) = default;

    // The bitset of `event` (of this plan's type), into `out`: it ends up the
    // size of `base`, so a buffer of that size is reused without allocating.
    void evaluate(Types::EventWrapper& event, Bitset& out) const {
      out = base;
      if (gated) {
        for (const auto& [index, predicate] : run) {
          if ((*predicate)(event)) out.set(index);
        }
      } else {
        for (const auto& [index, predicate] : run) {
          if (predicate->eval(event)) out.set(index);
        }
      }
    }
  };

  // Indexed by event type id; empty unless the baseline is used with one of
  // the switches above and the query's event types are known. Built once and
  // never modified, so copies share it.
  std::shared_ptr<const std::vector<std::optional<TypePlan>>> type_plans;

  // The buffer evaluate() fills (backlog item 35). One per copy, i.e. one per
  // Evaluator; each query runs on one thread, so nothing else touches it.
  Bitset scratch;

  PredicateEvaluator(
    std::vector<std::unique_ptr<CEA::PhysicalPredicate>>&& unique_predicates,
    Optimizations::PredicateEvaluationStrategy strategy =
      Optimizations::PredicateEvaluationStrategy::Default,
    Optimizations::AtomOrderingStrategy atom_ordering =
      Optimizations::AtomOrderingStrategy::AsDiscovered,
    Optimizations::StringEqualityStrategy string_equality =
      Optimizations::StringEqualityStrategy::Opaque,
    Optimizations::TreeLayoutStrategy tree_layout =
      Optimizations::TreeLayoutStrategy::PointerBranch,
    Optimizations::OpaqueAtomMergingStrategy opaque_atom_merging =
      Optimizations::OpaqueAtomMergingStrategy::Off,
    const EvaluationContext& context = {},
    Optimizations::ShortCircuitStrategy short_circuit =
      Optimizations::ShortCircuitStrategy::Off,
    size_t equality_switch_min_chain = 0,
    Optimizations::EqualitySwitchKeys equality_switch_keys =
      Optimizations::EqualitySwitchKeys::All,
    std::shared_ptr<const Optimizations::AtomOrder> atom_order = nullptr,
    Optimizations::SplitGranularity split_granularity =
      Optimizations::SplitGranularity::Atoms,
    Optimizations::LeafCapFallback leaf_cap_fallback =
      Optimizations::LeafCapFallback::Direct,
    Optimizations::TreeReduction tree_reduction = Optimizations::TreeReduction::Leaves)
      : PredicateEvaluator(to_shared(std::move(unique_predicates)),
                           strategy,
                           atom_ordering,
                           string_equality,
                           tree_layout,
                           opaque_atom_merging,
                           context,
                           short_circuit,
                           equality_switch_min_chain,
                           equality_switch_keys,
                           std::move(atom_order),
                           split_granularity,
                           leaf_cap_fallback,
                           tree_reduction) {}

  // The same, from predicates that are already shared (e.g. a test comparing
  // two evaluators built over the very same predicate objects).
  PredicateEvaluator(
    std::vector<std::shared_ptr<CEA::PhysicalPredicate>> shared_predicates,
    Optimizations::PredicateEvaluationStrategy strategy,
    Optimizations::AtomOrderingStrategy atom_ordering,
    Optimizations::StringEqualityStrategy string_equality,
    Optimizations::TreeLayoutStrategy tree_layout,
    Optimizations::OpaqueAtomMergingStrategy opaque_atom_merging,
    const EvaluationContext& context,
    Optimizations::ShortCircuitStrategy short_circuit =
      Optimizations::ShortCircuitStrategy::Off,
    size_t equality_switch_min_chain = 0,
    Optimizations::EqualitySwitchKeys equality_switch_keys =
      Optimizations::EqualitySwitchKeys::All,
    std::shared_ptr<const Optimizations::AtomOrder> atom_order = nullptr,
    Optimizations::SplitGranularity split_granularity =
      Optimizations::SplitGranularity::Atoms,
    Optimizations::LeafCapFallback leaf_cap_fallback =
      Optimizations::LeafCapFallback::Direct,
    Optimizations::TreeReduction tree_reduction = Optimizations::TreeReduction::Leaves)
      : predicates(std::move(shared_predicates)), switches(context.switches) {
    optimized_evaluator = Optimizations::make_optimized_predicate_evaluator(
      strategy,
      predicates,
      atom_ordering,
      string_equality,
      tree_layout,
      opaque_atom_merging,
      context,
      short_circuit,
      equality_switch_min_chain,
      equality_switch_keys,
      std::move(atom_order),
      split_granularity,
      leaf_cap_fallback,
      tree_reduction);
    if (optimized_evaluator == nullptr) build_type_plans(context);
  }

  Bitset operator()(Types::EventWrapper& event) {
    ZoneScopedN("PredicateEvaluator::operator()");
    if (optimized_evaluator) {
      return (*optimized_evaluator)(event);
    }
    Bitset out_event(predicates.size());
    if (const TypePlan* plan = plan_for(event.get_unique_event_type_id());
        plan != nullptr) {
      plan->evaluate(event, out_event);
      return out_event;
    }
    for (size_t i = 0; i < predicates.size(); i++) {
      if ((*predicates[i])(event)) {
        out_event.set(i);
      }
    }
    return out_event;
  }

  // The same answer, by reference: what the engine calls on every event.
  // With EngineSwitches::bitset_by_reference (backlog item 35) the answer is
  // either a bitset the optimized evaluator owns (a minterm-tree leaf) or
  // `scratch`, filled in place and reused from event to event: no allocation
  // per event. Switched off, it reproduces exactly what the engine did before:
  // a new Bitset per event (moved into scratch, which frees the previous one).
  // The reference is valid until the next call on this PredicateEvaluator.
  const Bitset& evaluate(Types::EventWrapper& event) {
    if (!switches.bitset_by_reference) {
      scratch = (*this)(event);
      return scratch;
    }
    ZoneScopedN("PredicateEvaluator::operator()");
    if (optimized_evaluator) {
      return optimized_evaluator->evaluate(event, scratch);
    }
    if (const TypePlan* plan = plan_for(event.get_unique_event_type_id());
        plan != nullptr) {
      plan->evaluate(event, scratch);  // allocates on the first event only
      return scratch;
    }
    if (scratch.size() == predicates.size()) {
      scratch.reset();
    } else {
      scratch = Bitset(predicates.size());
    }
    for (size_t i = 0; i < predicates.size(); i++) {
      if ((*predicates[i])(event)) scratch.set(i);
    }
    return scratch;
  }

  // What debug_tests() reports for one event.
  struct TestCount {
    size_t tests = 0;    // atoms evaluated, after And/Or stop early
    size_t repeats = 0;  // of those, atoms already evaluated on this event
  };

  // Tests and benchmarks only (backlog item 39): how many atoms the baseline
  // evaluates on `event`, walking exactly what evaluate() walks (this type's
  // plan, or every predicate through operator()). The folded type checks in a
  // plan's `base` cost nothing per event, so they count 0. Counting re-evaluates
  // every predicate (see CEA::TestCounter); the answers are checked against
  // operator(), and a difference throws std::logic_error. Only for the
  // baseline: with an optimized evaluator it throws.
  TestCount debug_tests(Types::EventWrapper& event, CEA::TestCounter& counter) {
    if (optimized_evaluator) {
      throw std::logic_error("debug_tests counts the baseline's tests only");
    }
    counter.start_event();
    TestCount count;
    Bitset values(predicates.size());
    auto visit = [&](size_t index, CEA::PhysicalPredicate* predicate, bool gated) {
      const CEA::TestCounter::Result result = counter.count(predicate, event, gated);
      count.tests += result.tests;
      if (result.value) values.set(index);
    };
    if (const TypePlan* plan = plan_for(event.get_unique_event_type_id());
        plan != nullptr) {
      values = plan->base;
      for (const auto& [index, predicate] : plan->run)
        visit(index, predicate, plan->gated);
    } else {
      for (size_t i = 0; i < predicates.size(); i++) visit(i, predicates[i].get(), true);
    }
    count.repeats = counter.repeats();
    if (values != (*this)(event)) {
      throw std::logic_error(
        "debug_tests: the counted evaluation disagrees with the baseline");
    }
    return count;
  }

  const TypePlan* plan_for(Types::UniqueEventTypeId event_type) const {
    if (type_plans == nullptr || event_type >= type_plans->size()) return nullptr;
    const std::optional<TypePlan>& plan = (*type_plans)[event_type];
    return plan.has_value() ? &*plan : nullptr;
  }

  std::string to_string() const {
    std::string out = "Physical predicates:\n";
    for (auto& pred : predicates) {
      out += "    " + pred->to_string() + "\n";
    }
    return out;
  }

 private:
  static std::vector<std::shared_ptr<CEA::PhysicalPredicate>>
  to_shared(std::vector<std::unique_ptr<CEA::PhysicalPredicate>>&& unique_predicates) {
    std::vector<std::shared_ptr<CEA::PhysicalPredicate>> shared;
    shared.reserve(unique_predicates.size());
    for (auto& unique_pred : unique_predicates) shared.push_back(std::move(unique_pred));
    return shared;
  }

  // Builds type_plans (see TypePlan) for every event type of the query, when a
  // switch that needs them is on. Without the query's event types there is
  // nothing to build: every event then takes the original loop.
  void build_type_plans(const EvaluationContext& context) {
    const bool fold = context.switches.fold_type_checks;
    const bool specialize = context.switches.specialize_weak_attributes;
    if ((!fold && !specialize) || context.event_types.empty()) return;
    // How the copies are made (item 55: literal comparisons inlined or not).
    const CEA::SpecializeOptions options{
      .literal_comparisons = context.switches.inline_literal_comparisons};
    auto plans = std::make_shared<std::vector<std::optional<TypePlan>>>();
    for (Types::UniqueEventTypeId type : context.event_types) {
      TypePlan plan;
      plan.base = Bitset(predicates.size());
      plan.gated = !fold;
      for (size_t i = 0; i < predicates.size(); i++) {
        CEA::PhysicalPredicate* predicate = predicates[i].get();
        if (fold) {
          if (std::optional<bool> value = predicate->value_for_event_type(type)) {
            if (*value) plan.base.set(i);
            continue;
          }
        }
        const bool can_hold = predicate->admits_any_event_type
                              || predicate->admissible_event_types.contains(type);
        // operator() returns false for this type: the bit stays 0.
        if (fold && !can_hold) continue;
        if (specialize && can_hold) {
          if (auto copy = predicate->specialize_for(type, options); copy != nullptr) {
            predicate = copy.get();
            plan.owned.push_back(std::move(copy));
          }
        }
        plan.run.emplace_back(i, predicate);
      }
      if (type >= plans->size()) plans->resize(type + 1);
      (*plans)[type] = std::move(plan);
    }
    type_plans = std::move(plans);
  }
};

}  // namespace CORE::Internal::Evaluation
