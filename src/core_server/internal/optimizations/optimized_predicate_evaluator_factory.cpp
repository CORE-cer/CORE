#include "core_server/internal/optimizations/optimized_predicate_evaluator_factory.hpp"

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/leaf_cap_fallback_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/optimized_predicate_evaluator.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/split_granularity_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "core_server/internal/optimizations/tree_reduction_strategy.hpp"

// CORE_ENABLE_MINTERM_OPTIMIZATION is defined by CMake for THIS file only (see
// set_source_files_properties in CMakeLists.txt), and never in a header: every
// other file must compile the same way whether or not the optimization is
// built, otherwise class layouts could differ between translation units.
#ifdef CORE_ENABLE_MINTERM_OPTIMIZATION
#include <quill/Frontend.h>
#include <quill/LogMacros.h>
#include <quill/Logger.h>

#include "core_server/internal/optimizations/minterm_tree/minterm_tree_evaluator.hpp"
#include "core_server/internal/optimizations/minterm_tree/tree_printing.hpp"
#endif

namespace CORE::Internal::Optimizations {

bool is_minterm_tree_available() {
#ifdef CORE_ENABLE_MINTERM_OPTIMIZATION
  return true;
#else
  return false;
#endif
}

std::shared_ptr<OptimizedPredicateEvaluator> make_optimized_predicate_evaluator(
  PredicateEvaluationStrategy strategy,
  const std::vector<std::shared_ptr<CEA::PhysicalPredicate>>& predicates,
  AtomOrderingStrategy atom_ordering,
  StringEqualityStrategy string_equality,
  TreeLayoutStrategy tree_layout,
  OpaqueAtomMergingStrategy opaque_atom_merging,
  const Evaluation::EvaluationContext& context,
  ShortCircuitStrategy short_circuit,
  size_t equality_switch_min_chain,
  EqualitySwitchKeys equality_switch_keys,
  std::shared_ptr<const AtomOrder> atom_order,
  SplitGranularity split_granularity,
  LeafCapFallback leaf_cap_fallback,
  TreeReduction tree_reduction) {
  switch (strategy) {
    case PredicateEvaluationStrategy::Default:
      return nullptr;

    case PredicateEvaluationStrategy::MintermTree: {
#ifdef CORE_ENABLE_MINTERM_OPTIMIZATION
      auto evaluator = std::make_shared<MintermTree::MintermTreeEvaluator>(
        predicates,
        MintermTree::MintermTreeEvaluator::kMaxLeavesPerTree,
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

      // Make the run self-documenting so a benchmark can confirm the
      // optimization was really active. (There is no logger when no server
      // exists, e.g. in unit tests.)
      quill::Logger* logger = quill::Frontend::get_logger("root");
      if (logger != nullptr) {
        LOG_INFO(logger, "Predicate evaluation: {}", evaluator->describe());
        // Debugging aid: CORE_PRINT_MINTERM_TREES=1 also logs the trees built.
        if (MintermTree::print_trees_requested()) {
          LOG_INFO(logger, "Minterm trees:\n{}", evaluator->trees_to_string());
        }
      }
      return evaluator;
#else
      throw std::runtime_error(
        "The minterm-tree optimization was requested, but this build of CORE does not "
        "include it. Rebuild with -DCORE_ENABLE_MINTERM_OPTIMIZATION=ON (the build "
        "scripts accept -o).");
#endif
    }
  }
  throw std::logic_error("Unknown PredicateEvaluationStrategy");
}

}  // namespace CORE::Internal::Optimizations
