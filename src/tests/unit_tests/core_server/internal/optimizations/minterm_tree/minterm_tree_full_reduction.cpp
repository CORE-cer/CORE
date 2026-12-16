// TreeReduction (backlog item 68) on real CEQL, through Z3: EqualSubtrees
// removes every test whose two children are equal subtrees (OBDD rule R2 at
// every level), Shared also walks a DAG that stores equal subtrees once (R1).
// Bitsets never change; with EqualSubtrees no event walks more tests than
// without it, and with Shared every event walks exactly as with
// EqualSubtrees. The generic pass and diagram are brute-forced in
// tree_core/equal_subtrees.cpp; random workloads are in the fuzz test.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <string>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/leaf_cap_fallback_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/split_granularity_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "core_server/internal/optimizations/tree_reduction_strategy.hpp"
#include "item39_shapes.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "test_support.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests {

namespace {

using SCS = ShortCircuitStrategy;
using TLS = TreeLayoutStrategy;
using TR = TreeReduction;

// p0 = c AND a, p1 = b, atoms discovered in the order c, a, b: under c = false
// (Integer1 != 1) the tree still tests a (Integer2 = 11), and both of its
// sides then test b (Double1 > 1.5) with the same leaves.
const std::string kExample = "X[Integer1 = 1 AND Integer2 = 11] AND X[Double1 > 1.5]";

CeqlParityChecker checker(const std::string& filter,
                          TR reduction,
                          SCS option = SCS::Off,
                          TLS layout = TLS::PointerBranch,
                          Evaluation::EngineSwitches switches = {},
                          size_t equality_switch_min_chain = 0) {
  return CeqlParityChecker(filter,
                           process_catalog,
                           StringEqualityStrategy::Opaque,
                           OpaqueAtomMergingStrategy::Off,
                           layout,
                           switches,
                           option,
                           equality_switch_min_chain,
                           EqualitySwitchKeys::All,
                           /*atom_order=*/nullptr,
                           SplitGranularity::Atoms,
                           LeafCapFallback::Direct,
                           reduction);
}

}  // namespace

TEST_CASE("Equal subtrees: the example loses its redundant test",
          "[MintermTreeEvaluator][Optimizations][FullReduction]") {
  CeqlParityChecker leaves = checker(kExample, TR::Leaves);
  CeqlParityChecker full = checker(kExample, TR::EqualSubtrees);
  CeqlParityChecker shared = checker(kExample, TR::Shared);
  INFO(leaves.checker.minterm.trees_to_string());
  INFO(full.checker.minterm.trees_to_string());

  // Event type 0 has all three attributes: 7 tests, 2 of them go (the `a` test
  // under c = false and one copy of the b test). Sharing then stores the two
  // remaining equal b tests once.
  REQUIRE(full.checker.minterm.debug_equal_subtrees_removed(0) == 2);
  REQUIRE(full.checker.minterm.debug_shared_internal(0) == 4);
  REQUIRE(shared.checker.minterm.debug_shared_internal(0) == 4);
  REQUIRE(shared.checker.minterm.debug_walks_shared(0));
  REQUIRE(!full.checker.minterm.debug_walks_shared(
    0));  // not REQUIRE_FALSE: see minterm_tree_layout.cpp
  REQUIRE(!leaves.checker.minterm.debug_equal_subtrees_removed(0)
             .has_value());  // not REQUIRE_FALSE: see minterm_tree_layout.cpp
  REQUIRE(full.checker.minterm.debug_leaves_partition(0));

  // Integer1 != 1: c, a, b before, c, b after; Integer1 = 1: unchanged.
  auto miss = make_event_type_1("s", 0, 11, 2.0, 0.0);
  auto hit = make_event_type_1("s", 1, 11, 2.0, 0.0);
  REQUIRE(leaves.checker.minterm.debug_path_length(miss) == 3);
  REQUIRE(full.checker.minterm.debug_path_length(miss) == 2);
  REQUIRE(leaves.checker.minterm.debug_path_length(hit) == 3);
  REQUIRE(full.checker.minterm.debug_path_length(hit) == 3);

  REQUIRE(full.checker.minterm.describe().find("equal subtrees reduced: 2 tree nodes "
                                               "removed")
          != std::string::npos);
  REQUIRE(shared.checker.minterm.describe().find("(walked shared)") != std::string::npos);
  REQUIRE(leaves.checker.minterm.describe().find("equal subtrees") == std::string::npos);

  for (auto& event : item39_grid()) {
    full.check(event);
    shared.check(event);
    REQUIRE(full.checker.minterm.debug_path_length(event)
            <= leaves.checker.minterm.debug_path_length(event));
  }
}

TEST_CASE("Equal subtrees: skipping decided atoms leaves nothing to remove here",
          "[MintermTreeEvaluator][Optimizations][FullReduction][ShortCircuit]") {
  // SkipDecidedAtoms never splits on `a` once p0 is decided (c = false), so
  // the example's equal subtrees are never built; with the don't-care
  // reduction too the tree is the same.
  for (SCS option : {SCS::SkipDecidedAtoms, SCS::Both}) {
    INFO("option " << static_cast<int>(option));
    CeqlParityChecker full = checker(kExample, TR::EqualSubtrees, option);
    REQUIRE(full.checker.minterm.debug_equal_subtrees_removed(0) == 0);
  }
}

TEST_CASE("Shared walk: only the branch walk uses it",
          "[MintermTreeEvaluator][Optimizations][FullReduction][Layout]") {
  for (TLS layout :
       {TLS::Pointer, TLS::PointerDirectEval, TLS::ArrayCompact, TLS::ArrayImplicit}) {
    INFO("layout " << static_cast<int>(layout));
    CeqlParityChecker shared = checker(kExample, TR::Shared, SCS::Off, layout);
    REQUIRE(!shared.checker.minterm.debug_walks_shared(
      0));  // not REQUIRE_FALSE: see minterm_tree_layout.cpp
    // The tree is still reduced, and the size it would have shared is reported.
    REQUIRE(shared.checker.minterm.debug_equal_subtrees_removed(0) == 2);
    REQUIRE(shared.checker.minterm.describe().find("shared walk: not used by this tree "
                                                   "layout")
            != std::string::npos);
    for (auto& event : item39_grid()) shared.check(event);
  }
}

TEST_CASE("Equal subtrees on item 39's shapes, every short-circuit option",
          "[MintermTreeEvaluator][Optimizations][FullReduction][Item39]") {
  // ORs, ORs of ANDs, ANDs of ORs, nesting and shared atoms: the bitsets stay
  // the baseline's, no event walks more tests than without the reduction
  // (unless the don't-care reduction runs too, see below), and
  // the shared walk (with every engine switch and the equality switch) gives
  // the same answers.
  Evaluation::EngineSwitches all;
  all.fold_type_checks = true;
  all.bitset_by_reference = true;
  all.specialize_weak_attributes = true;
  all.inline_literal_comparisons = true;
  size_t removed_in_all = 0;
  for (const std::string& shape : kItem39Shapes) {
    for (SCS option :
         {SCS::Off, SCS::SkipDecidedAtoms, SCS::DontCareReduction, SCS::Both}) {
      INFO("shape " << shape << ", option " << static_cast<int>(option));
      CeqlParityChecker leaves = checker(shape, TR::Leaves, option);
      CeqlParityChecker full = checker(shape, TR::EqualSubtrees, option);
      CeqlParityChecker shared = checker(shape,
                                         TR::Shared,
                                         option,
                                         TLS::PointerBranch,
                                         all,
                                         /*equality_switch_min_chain=*/2);
      removed_in_all += full.checker.minterm.debug_equal_subtrees_removed(0).value_or(0);
      for (auto& event : item39_grid()) {
        full.check(event);
        shared.check(event);
        // With the don't-care reduction the two trees can differ beyond the
        // removed tests (that pass picks among children by size, and promises
        // no path), so "never longer" is checked without it.
        if (!reduces_dont_cares(option)) {
          REQUIRE(full.checker.minterm.debug_path_length(event)
                  <= leaves.checker.minterm.debug_path_length(event));
        }
      }
    }
  }
  INFO("tree nodes removed over all shapes and options: " << removed_in_all);
  REQUIRE(removed_in_all > 0);
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
