#pragma once

#include <cassert>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <tracy/Tracy.hpp>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/optimized_predicate_evaluator.hpp"
#include "core_server/internal/optimizations/optimized_predicate_evaluator_factory.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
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
  // type (the folded type checks), `run` the predicates that can still hold
  // for it, evaluated through eval() directly (the type is admitted, so the
  // admitted-type check operator() would do could only pass). Predicates that
  // cannot hold for the type (not admitted, not admitting any type) are in
  // neither: their bit stays 0, exactly what operator() returns for them.
  struct TypePlan {
    Bitset base;
    std::vector<std::pair<size_t, CEA::PhysicalPredicate*>> run;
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
      Optimizations::TreeLayoutStrategy::PointerDirectEval,
    Optimizations::OpaqueAtomMergingStrategy opaque_atom_merging =
      Optimizations::OpaqueAtomMergingStrategy::Off,
    const EvaluationContext& context = {})
      : PredicateEvaluator(to_shared(std::move(unique_predicates)),
                           strategy,
                           atom_ordering,
                           string_equality,
                           tree_layout,
                           opaque_atom_merging,
                           context) {}

  // The same, from predicates that are already shared (e.g. a test comparing
  // two evaluators built over the very same predicate objects).
  PredicateEvaluator(std::vector<std::shared_ptr<CEA::PhysicalPredicate>> shared_predicates,
                     Optimizations::PredicateEvaluationStrategy strategy,
                     Optimizations::AtomOrderingStrategy atom_ordering,
                     Optimizations::StringEqualityStrategy string_equality,
                     Optimizations::TreeLayoutStrategy tree_layout,
                     Optimizations::OpaqueAtomMergingStrategy opaque_atom_merging,
                     const EvaluationContext& context)
      : predicates(std::move(shared_predicates)), switches(context.switches) {
    optimized_evaluator = Optimizations::make_optimized_predicate_evaluator(
      strategy,
      predicates,
      atom_ordering,
      string_equality,
      tree_layout,
      opaque_atom_merging,
      context);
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
      out_event = plan->base;  // same size: copy-assign reuses the buffer
      for (const auto& [index, predicate] : plan->run) {
        if (predicate->eval(event)) out_event.set(index);
      }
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
      scratch = plan->base;  // same size after the first event: no allocation
      for (const auto& [index, predicate] : plan->run) {
        if (predicate->eval(event)) scratch.set(index);
      }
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
    if (!fold || context.event_types.empty()) return;
    auto plans = std::make_shared<std::vector<std::optional<TypePlan>>>();
    for (Types::UniqueEventTypeId type : context.event_types) {
      TypePlan plan{Bitset(predicates.size()), {}};
      for (size_t i = 0; i < predicates.size(); i++) {
        CEA::PhysicalPredicate* predicate = predicates[i].get();
        if (fold) {
          if (std::optional<bool> value = predicate->value_for_event_type(type)) {
            if (*value) plan.base.set(i);
            continue;
          }
        }
        if (!predicate->admits_any_event_type
            && !predicate->admissible_event_types.contains(type)) {
          continue;  // operator() returns false for this type: the bit stays 0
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
