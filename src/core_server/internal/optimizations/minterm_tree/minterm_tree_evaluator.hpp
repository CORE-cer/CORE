#pragma once

#include <z3++.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <ratio>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/or_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/leaf_cap_fallback_strategy.hpp"
#include "core_server/internal/optimizations/minterm_tree/atom_extractor.hpp"
#include "core_server/internal/optimizations/minterm_tree/atom_ordering.hpp"
#include "core_server/internal/optimizations/minterm_tree/equality_switch.hpp"
#include "core_server/internal/optimizations/minterm_tree/minterm_generator.hpp"
#include "core_server/internal/optimizations/minterm_tree/physical_predicate_z3_algebra.hpp"
#include "core_server/internal/optimizations/minterm_tree/physical_predicate_z3_translator.hpp"
#include "core_server/internal/optimizations/minterm_tree/shared_tree.hpp"
#include "core_server/internal/optimizations/minterm_tree/speculation_safety.hpp"
#include "core_server/internal/optimizations/minterm_tree/tree.hpp"
#include "core_server/internal/optimizations/minterm_tree/tree_printing.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/optimized_predicate_evaluator.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/split_granularity_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "core_server/internal/optimizations/tree_reduction_strategy.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/bitset.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "shared/profiling/zones.hpp"

namespace CORE::Internal::Optimizations::MintermTree {

// A faster, drop-in alternative to Evaluation::PredicateEvaluator: for the
// same predicates and the same event it returns the same Bitset (bit i is set
// iff predicate i is satisfied).
//
// THE PROBLEM IT ADDRESSES. PredicateEvaluator evaluates every predicate
// independently for every event, even when they are related (if `price > 100`
// is true, `price > 50` must be true too).
//
// THE IDEA. Some vocabulary:
//   atom     an indivisible predicate such as `Integer1 > 100`. Each query
//            predicate is an atom or an And/Or/Not combination of atoms.
//   minterm  one region of the event space, defined by saying for each atom
//            whether it is true or false. Only regions that can actually occur
//            exist (`price > 100` together with `NOT price > 50` cannot).
//   opaque   an atom the solver cannot reason about (regex, strings, ...). It
//            is still evaluated natively, it just is not related to others.
// We build a binary tree whose nodes each test one atom and whose leaves are the
// minterms. Deciding which minterm an event falls in needs only the atoms on
// ONE root-to-leaf path, and each leaf already knows which of the query's
// predicates are true there.
//
// TWO PHASES.
//   Build (once per query; Z3 is used only here):
//     1. Split the predicates: those that admit any event type (stream/event
//        name checks), and those containing an atom that could fail if it were
//        evaluated when the baseline would have skipped it (integer division
//        by a possibly-zero divisor, see speculation_safety.hpp), are simply
//        evaluated directly at runtime. (An Or that admits any event type but
//        whose atoms all name theirs is not one of those, see
//        direct_evaluation_reason.)
//     2. For each event type, take the atoms that can apply to it and translate
//        them into Z3 formulas (see PhysicalPredicateZ3Translator).
//     3. Refine a tree with those atoms (one split per atom, only where both
//        outcomes are possible).
//     4. For every leaf, precompute a bitmask: predicate i is set iff the leaf's
//        region implies predicate i's formula.
//     5. Collapse any node whose two children turned out to agree on every bit
//        (MintermTreeNode::reduce): a split that decides nothing is neither
//        stored nor evaluated again.
//   Run (per event, Z3 is never touched):
//     1. Evaluate the directly-evaluated predicates.
//     2. Walk the event's type tree from the root, evaluating each node's atom
//        natively to choose left (true) or right (false), down to a leaf.
//     3. OR the leaf's precomputed bitmask into the result.
//   How the tree is stored and walked is TreeLayoutStrategy (backlog item 26):
//   today's pointer nodes by default, or a flat array copied from them after
//   step 5 (build step 6). Every layout reaches the same leaf for an event.
//
// EVALUATION ORDER. The baseline is lazy (And/Or stop early), the tree is not:
// it evaluates every atom on its path. That is only safe for atoms that cannot
// fail, which is why the ones that can are kept out of the trees (step 1).
//
// SAFETY NET. If building a type's tree fails (Z3 cannot decide a formula, the
// tree would exceed kMaxLeavesPerTree, or a predicate is shaped in a way the
// tree cannot reproduce), events of that type are evaluated directly like the
// baseline does, so results are always the same.
//
// CORRECTNESS INVARIANT. The Z3 model may be less precise than reality (leading
// to fewer shared decisions) but must never be *stricter*: it must not claim a
// relation between atoms that native evaluation can contradict.
class MintermTreeEvaluator : public OptimizedPredicateEvaluator {
  // What a type without a tree evaluates per event (backlog item 65; defined
  // with the other members below).
  struct DirectPlan;

 public:
  // Trees with more leaves than this are abandoned (n independent atoms give
  // up to 2^n leaves), and their event type is evaluated directly instead.
  static constexpr size_t kMaxLeavesPerTree = 4096;

  // TreeLayoutStrategy::ArrayImplicit stores every slot of a full binary tree
  // of the tree's depth: 2^(depth+1) - 1 slots of 16 bytes. Past this depth
  // (32 MB) the type's tree uses ArrayCompact instead, and describe() says so.
  static constexpr size_t kMaxImplicitTreeDepth = 20;

  // ShortCircuitStrategy::DontCareReduction checks each removal with the
  // solver; at most this many checks per tree, so a large tree (up to
  // kMaxLeavesPerTree leaves) cannot make compiling a query slow. Past it the
  // tree keeps the tests not yet removed (still exact).
  static constexpr size_t kMaxDontCareChecks = 20000;

  // `predicates` is the query's full predicate list; bit i of the result
  // corresponds to predicates[i]. The evaluator co-owns the predicates, so it
  // stays valid however the caller's copies come and go. `max_leaves_per_tree`
  // is only lowered by tests, to exercise the fallback cheaply. `atom_ordering`
  // and `string_equality` default to today's behaviour, unchanged; each comes
  // after the previous parameters so no existing call site that only passes
  // some of them needs to change. `tree_layout` (backlog item 26) only changes
  // how a built tree is stored and walked, never what it computes.
  // `opaque_atom_merging` (backlog item 33) can only make a tree smaller: it
  // tells the translator that structurally identical opaque atoms are one
  // condition, never anything native evaluation could contradict.
  // `equality_switch_min_chain` (backlog item 37; 0, the default, is off):
  // with the branch walk, every chain of at least that many equality tests on
  // one attribute is walked as one table lookup (see equality_switch.hpp);
  // the trees and their answers are unchanged, other layouts ignore it.
  // `equality_switch_keys` = IntegersOnly leaves string chains as tests.
  // `atom_order` (backlog items 20/57; nullptr, the default, is none): an
  // explicit refine order for the event types it lists, in place of
  // `atom_ordering` (see atom_order.hpp); trees and answers stay exact.
  // `split_granularity` (backlog item 6): what one test is, an atom (the
  // default) or a whole compound predicate (split_granularity_strategy.hpp);
  // with anything but Atoms, a given `atom_order` throws
  // std::invalid_argument, since its permutation is over atoms.
  // `leaf_cap_fallback` (backlog item 65): with Predicates, a type whose tree
  // exceeds `max_leaves_per_tree` is first rebuilt with whole-predicate tests
  // before it is evaluated directly (leaf_cap_fallback_strategy.hpp); a given
  // `atom_order` does not apply to that type's second tree.
  // `tree_reduction` (backlog item 68): EqualSubtrees also removes tests whose
  // two children are equal subtrees (OBDD rule R2 at every level); Shared does
  // that and walks a DAG storing equal subtrees once (R1, the reduced OBDD;
  // branch walk only). See tree_reduction_strategy.hpp.
  explicit MintermTreeEvaluator(
    const std::vector<std::shared_ptr<CEA::PhysicalPredicate>>& predicates,
    size_t max_leaves_per_tree = kMaxLeavesPerTree,
    AtomOrderingStrategy atom_ordering = AtomOrderingStrategy::AsDiscovered,
    StringEqualityStrategy string_equality = StringEqualityStrategy::Opaque,
    TreeLayoutStrategy tree_layout = TreeLayoutStrategy::PointerBranch,
    OpaqueAtomMergingStrategy opaque_atom_merging = OpaqueAtomMergingStrategy::Off,
    const Evaluation::EvaluationContext& context = {},
    ShortCircuitStrategy short_circuit = ShortCircuitStrategy::Off,
    size_t equality_switch_min_chain = 0,
    EqualitySwitchKeys equality_switch_keys = EqualitySwitchKeys::All,
    std::shared_ptr<const AtomOrder> atom_order = nullptr,
    SplitGranularity split_granularity = SplitGranularity::Atoms,
    LeafCapFallback leaf_cap_fallback = LeafCapFallback::Direct,
    TreeReduction tree_reduction = TreeReduction::Leaves)
      : predicates_(predicates),
        context_(context),
        max_leaves_per_tree_(max_leaves_per_tree),
        atom_ordering_(atom_ordering),
        string_equality_(string_equality),
        tree_layout_(tree_layout),
        opaque_atom_merging_(opaque_atom_merging),
        short_circuit_(short_circuit),
        equality_switch_min_chain_(equality_switch_min_chain),
        equality_switch_keys_(equality_switch_keys),
        atom_order_(std::move(atom_order)),
        split_granularity_(split_granularity),
        leaf_cap_fallback_(leaf_cap_fallback),
        tree_reduction_(tree_reduction),
        translator_(ctx_, string_equality, opaque_atom_merging),
        algebra_(ctx_) {
    if (split_granularity_ != SplitGranularity::Atoms && atom_order_ != nullptr) {
      throw std::invalid_argument(
        "a given atom order needs SplitGranularity::Atoms (its permutation is over "
        "atoms, not over a tree's tests)");
    }
    build();
  }

  MintermTreeEvaluator(const MintermTreeEvaluator&) = delete;
  MintermTreeEvaluator& operator=(const MintermTreeEvaluator&) = delete;

  Bitset operator()(Types::EventWrapper& event) override {
    ZoneScopedN("MintermTree::eval");
    Types::UniqueEventTypeId event_type = event.get_unique_event_type_id();
    Bitset result(predicates_.size());

    // Predicates that admit any event type are evaluated directly, except the
    // type-only ones when they are folded (EngineSwitches::fold_type_checks,
    // backlog item 18): then this type's base already holds their values, and
    // so does every leaf of its tree.
    {
      CORE_ZONE_FINE("MintermTree::catch_all");
      if (const Bitset* base = folded_base_for(event_type); base != nullptr) {
        result = *base;  // same size: copy-assign reuses the buffer
        evaluate_listed(runtime_catch_all_, event, result);
      } else {
        evaluate_listed(catch_all_, event, result);
      }
    }

    if (const Bitset* leaf = walk_to_leaf(event, event_type); leaf != nullptr) {
      // The leaf already knows which predicates hold in its region.
      result |= *leaf;
      return result;
    }

    if (const DirectPlan* plan = direct_plan_for(event_type); plan != nullptr) {
      // No tree for this event type (see SAFETY NET): evaluate as the baseline.
      evaluate_directly(*plan, event, result);
    }
    // Otherwise no optimizable predicate admits this event type: all bits 0.
    return result;
  }

  // By reference (EngineSwitches::bitset_by_reference, backlog item 35; only
  // called when it is on). With the type checks folded (item 18) and no other
  // predicate evaluated per event, the leaf reached IS the complete answer and
  // is returned as it is: no allocation, no copy, no OR. Otherwise the answer
  // is assembled in the caller's `scratch`, whose buffer is reused (a copy or a
  // reset of a same-size bitset allocates nothing).
  const Bitset& evaluate(Types::EventWrapper& event, Bitset& scratch) override {
    ZoneScopedN("MintermTree::eval");
    const Types::UniqueEventTypeId event_type = event.get_unique_event_type_id();
    // A type without a tree has a direct plan (backlog item 65: a per-type
    // vector, not a lookup in the std::map of reasons on every event).
    const DirectPlan* direct = direct_plan_for(event_type);

    if (const Bitset* base = folded_base_for(event_type); base != nullptr) {
      const Bitset* leaf = walk_to_leaf(event, event_type);
      if (runtime_catch_all_.empty() && direct == nullptr) {
        // A leaf already holds this type's folded checks; a type without a
        // tree is answered by its base alone.
        return leaf != nullptr ? *leaf : *base;
      }
      scratch = leaf != nullptr ? *leaf : *base;
      {
        CORE_ZONE_FINE("MintermTree::catch_all");
        evaluate_listed(runtime_catch_all_, event, scratch);
      }
      if (leaf == nullptr && direct != nullptr)
        evaluate_directly(*direct, event, scratch);
      return scratch;
    }

    // Not folded: what operator() computes, in the reused buffer.
    if (scratch.size() == predicates_.size()) {
      scratch.reset();
    } else {
      scratch = Bitset(predicates_.size());
    }
    {
      CORE_ZONE_FINE("MintermTree::catch_all");
      evaluate_listed(catch_all_, event, scratch);
    }
    if (const Bitset* leaf = walk_to_leaf(event, event_type); leaf != nullptr) {
      scratch |= *leaf;
    } else if (direct != nullptr) {
      evaluate_directly(*direct, event, scratch);
    }
    return scratch;
  }

  // The SAFETY NET path for a type without a tree: evaluates the optimizable
  // predicates as the baseline does, through the type's plan (see DirectPlan).
  static void
  evaluate_directly(const DirectPlan& plan, Types::EventWrapper& event, Bitset& result) {
    CORE_ZONE_FINE("MintermTree::direct_fallback");
    if (plan.gated) {
      for (const auto& [index, predicate] : plan.run) {
        if ((*predicate)(event)) result.set(index);
      }
      return;
    }
    for (const auto& [index, predicate] : plan.run) {
      if (predicate->eval(event)) result.set(index);
    }
  }

  // Evaluates the predicates in `list` (catch_all_ or its runtime part) on
  // `event`, setting their bits.
  void evaluate_listed(const std::vector<std::pair<size_t, CEA::PhysicalPredicate*>>& list,
                       Types::EventWrapper& event,
                       Bitset& result) const {
    if (list.empty()) return;
    const std::vector<CEA::PhysicalPredicate*>* specialized = specialized_for(
      event.get_unique_event_type_id());
    if (specialized == nullptr) {
      for (const auto& [index, predicate] : list) {
        if ((*predicate)(event)) result.set(index);
      }
      return;
    }
    for (const auto& [index, predicate] : list) {
      if ((*(*specialized)[index])(event)) result.set(index);
    }
  }

  // Walks `event_type`'s tree for `event` with the selected layout and returns
  // the bitset of the leaf reached, or nullptr if the type has no tree. The
  // leaf bitsets are never modified after build(), so the pointer stays valid
  // for the evaluator's life.
  const Bitset*
  walk_to_leaf(Types::EventWrapper& event, Types::UniqueEventTypeId event_type) const {
    // The layout is fixed for the evaluator's life, so this branch always goes
    // the same way and costs (next to) nothing; every layout pays it equally.
    if (is_pointer_layout()) {
      MintermTreeNode<z3::expr>* node = tree_for(event_type);
      if (node == nullptr) return nullptr;
      CORE_ZONE_FINE("MintermTree::tree_walk");
      // Walk down the tree: each internal node's atom decides left or right.
      if (tree_layout_ == TreeLayoutStrategy::Pointer) {
        // operator() re-checks that the atom admits this event type.
        while (!node->isLeaf()) {
          node = (*node->split_atom)(event) ? node->left.get() : node->right.get();
        }
      } else if (tree_layout_ == TreeLayoutStrategy::PointerBranch) {
        // The default since 2026-12-04 (item 53): the same eval() call as
        // below, but the side is taken by a real jump (see branch_child), so
        // the CPU can start the next atom early.
        if (uses_shared_walk()) {
          // Item 68 (TreeReduction::Shared): the same walk over the shared
          // diagram, whose nodes are copies of the tree's (same path).
          return &walk_shared(event, *shared_for(event_type)).satisfied_predicates;
        }
        if (uses_equality_switches()) {
          // Item 37: the first node of a chain of equality tests carries a
          // table that jumps straight to where the chain would end. A
          // separate loop, so the walk without the option is unchanged.
          while (!node->isLeaf()) {
            node = node->eq_switch != nullptr
                     ? node->eq_switch->child(event)
                     : branch_child(node, node->split_atom->eval(event));
          }
        } else {
          while (!node->isLeaf()) {
            node = branch_child(node, node->split_atom->eval(event));
          }
        }
      } else {
        // PointerDirectEval, the select walk. eval() skips operator()'s check:
        // every atom in this type's tree admits the type
        // (build_tree_for_event_type selects only those), so the check could
        // only ever pass. The `?:` below compiles to a cmov (see branch_child).
        while (!node->isLeaf()) {
          node = node->split_atom->eval(event) ? node->left.get() : node->right.get();
        }
      }
      return &node->satisfied_predicates;
    }
    const FlatTree* flat = flat_for(event_type);
    if (flat == nullptr) return nullptr;
    CORE_ZONE_FINE("MintermTree::tree_walk");
    // The atom's truth value comes straight from eval() (see flat_walk).
    return &flat->leaf_bits[flat_walk</*kCountSteps=*/false>(
      *flat, [&event](CEA::PhysicalPredicate* atom, size_t /*index*/) {
        return atom->eval(event);
      })];
  }

  // Debug-only: walks the tree exactly like operator() does for this event,
  // but returns how many decisions were taken instead of the result Bitset.
  // Mirrors operator()'s tree-walk branch line for line; never called from
  // operator() itself, so the hot, timed path stays exactly as it was. Exists
  // only for the ground-truth path-length validation
  // (minterm_tree_path_length.cpp), which checks the average of this value
  // over real events against tests/benchmark/path_length_model.py's
  // analytical estimate of the same quantity. Returns 0 if this event type
  // has no tree (falls back to direct evaluation, or no optimizable
  // predicate admits it) - neither case arises for the queries this is
  // actually run on, but a tree-less event type has no decisions to count
  // either way.
  //
  // With an array layout it counts the decisions of the array walk instead
  // (the same walk as flat_walk, counted), so tests can check that every
  // layout takes exactly the same number of decisions as the pointer tree.
  size_t debug_path_length(Types::EventWrapper& event) override {
    Types::UniqueEventTypeId event_type = event.get_unique_event_type_id();
    if (tree_layout_ == TreeLayoutStrategy::ArrayCompact
        || tree_layout_ == TreeLayoutStrategy::ArrayImplicit) {
      const FlatTree* flat = flat_for(event_type);
      if (flat == nullptr) return 0;
      size_t steps = 0;
      flat_walk</*kCountSteps=*/true>(
        *flat,
        [&event](CEA::PhysicalPredicate* atom, size_t /*index*/) {
          return atom->eval(event);
        },
        &steps);
      return steps;
    }
    MintermTreeNode<z3::expr>* node = tree_for(event_type);
    if (node == nullptr) return 0;
    size_t steps = 0;
    while (!node->isLeaf()) {
      steps++;
      // An equality switch (item 37) is one step, as in the real walk.
      if (uses_equality_switches() && node->eq_switch != nullptr) {
        node = node->eq_switch->child(event);
        continue;
      }
      node = (*node->split_atom)(event) ? node->left.get() : node->right.get();
    }
    return steps;
  }

  // Every atom evaluated for `event` (backlog item 6), counted like the
  // baseline's debug_tests: the predicates evaluated directly (catch-all,
  // its runtime part when type checks are folded, or every tree predicate for
  // a type without a tree), then each test on the walk, which costs the atoms
  // its own And/Or reach (one for an atom; CEA::TestCounter mirrors eval()),
  // or one for an equality switch. The walk is the pointer tree's, which takes
  // the same path as every layout; the leaf reached is checked against the
  // real walk's, and a difference throws std::logic_error.
  PathTests
  debug_path_tests(Types::EventWrapper& event, CEA::TestCounter& counter) override {
    const Types::UniqueEventTypeId event_type = event.get_unique_event_type_id();
    counter.start_event();
    PathTests out;
    const std::vector<CEA::PhysicalPredicate*>* specialized = specialized_for(event_type);
    auto direct = [&](size_t index, CEA::PhysicalPredicate* predicate) {
      CEA::PhysicalPredicate* called = specialized != nullptr ? (*specialized)[index]
                                                              : predicate;
      out.tests += counter.count(called, event, /*gated=*/true).tests;
    };
    for (const auto& [index, predicate] :
         folded_base_for(event_type) != nullptr ? runtime_catch_all_ : catch_all_) {
      direct(index, predicate);
    }

    const MintermTreeNode<z3::expr>* node = tree_for(event_type);
    if (node == nullptr) {
      // The direct plan, counted as it runs (as the baseline's TypePlan is).
      if (const DirectPlan* plan = direct_plan_for(event_type); plan != nullptr) {
        for (const auto& [index, predicate] : plan->run) {
          out.tests += counter.count(predicate, event, plan->gated).tests;
        }
      }
      out.repeats = counter.repeats();
      return out;
    }
    while (!node->isLeaf()) {
      out.decisions++;
      if (uses_equality_switches() && node->eq_switch != nullptr) {
        out.tests++;
        node = node->eq_switch->child(event);
        continue;
      }
      const CEA::TestCounter::Result result = counter.count(node->split_atom,
                                                            event,
                                                            /*gated=*/false);
      out.tests += result.tests;
      node = result.value ? node->left.get() : node->right.get();
    }
    const Bitset* reached = walk_to_leaf(event, event_type);
    if (reached == nullptr || *reached != node->satisfied_predicates) {
      throw std::logic_error("debug_path_tests: the counted walk reached another leaf");
    }
    out.repeats = counter.repeats();
    return out;
  }

  // ---- Atom-order search hooks (core_bench --order-search) ----------------

  size_t debug_atom_count(Types::UniqueEventTypeId event_type) const override {
    auto it = atoms_per_type_.find(event_type);
    return it == atoms_per_type_.end() || tree_for(event_type) == nullptr
             ? 0
             : it->second.size();
  }

  // The same walk as debug_path_length's pointer walk, recording each tested
  // node's atom_id (its atom's position in atoms_per_type_, the refine order).
  std::vector<size_t> debug_path_atom_ids(Types::EventWrapper& event) override {
    std::vector<size_t> ids;
    MintermTreeNode<z3::expr>* node = tree_for(event.get_unique_event_type_id());
    if (node == nullptr) return ids;
    while (!node->isLeaf()) {
      ids.push_back(node->atom_id);
      if (uses_equality_switches() && node->eq_switch != nullptr) {
        node = node->eq_switch->child(event);
        continue;
      }
      node = (*node->split_atom)(event) ? node->left.get() : node->right.get();
    }
    return ids;
  }

  // Each atom's cost as a walk pays it past the first test: the event is
  // already in cache. Every loop first calls a reference atom (the first one)
  // on each event, which pays the event's cache miss; an atom's cost is the
  // loop with it minus the loop with the reference alone. Timing an atom on
  // its own would add that miss to every atom and flatten their differences
  // (S17's smoke run: a LIKE read as ~4 comparisons that way).
  //
  // The loops are interleaved: each of `repeats` rounds times the reference
  // loop and then every atom's loop once, and each loop keeps its fastest
  // round. Timing the reference once and then the atoms one after another
  // (the first version) let the clock's drift during the measurement show up
  // as cost: on smart_homes q2, six identical `household_id == c` atoms read
  // 7.3, 7.2, 4.9, 0, 0 and 2.5 ns in the order they were timed.
  std::vector<double> debug_time_atoms(Types::UniqueEventTypeId event_type,
                                       std::vector<Types::EventWrapper>& events,
                                       size_t repeats) override {
    std::vector<double> costs;
    auto it = atoms_per_type_.find(event_type);
    if (it == atoms_per_type_.end() || it->second.empty() || events.empty()) return costs;
    const std::vector<CEA::PhysicalPredicate*>& atoms = it->second;
    CEA::PhysicalPredicate* reference = atoms.front();
    // ns per event of one loop over `events`: the reference alone
    // (atom == nullptr) or the reference followed by `atom`.
    auto time_loop = [&](CEA::PhysicalPredicate* atom) {
      size_t hits = 0;
      const auto start = std::chrono::steady_clock::now();
      if (atom == nullptr) {
        for (Types::EventWrapper& event : events) hits += reference->eval(event) ? 1 : 0;
      } else {
        for (Types::EventWrapper& event : events) {
          hits += reference->eval(event) ? 1 : 0;
          hits += atom->eval(event) ? 1 : 0;
        }
      }
      const auto end = std::chrono::steady_clock::now();
      // Keep `hits` observable so the loop cannot be removed.
      asm volatile("" : : "r"(hits));  // NOLINT(hicpp-no-assembler)
      return std::chrono::duration<double, std::nano>(end - start).count()
             / static_cast<double>(events.size());
    };
    double base = std::numeric_limits<double>::infinity();
    std::vector<double> best(atoms.size(), std::numeric_limits<double>::infinity());
    for (size_t r = 0; r < std::max<size_t>(repeats, 1); r++) {
      base = std::min(base, time_loop(nullptr));
      for (size_t i = 0; i < atoms.size(); i++)
        best[i] = std::min(best[i], time_loop(atoms[i]));
    }
    for (double loop : best) costs.push_back(std::max(0.0, loop - base));
    return costs;
  }

  // The length of each chain of event_type's tree walked as one equality
  // switch (backlog item 37), in pre-order; empty if none, if the option is
  // off or the layout ignores it, or if the type has no tree.
  std::vector<size_t> debug_equality_switches(Types::UniqueEventTypeId event_type) const {
    auto it = equality_switches_per_type_.find(event_type);
    return it == equality_switches_per_type_.end() ? std::vector<size_t>{} : it->second;
  }

  // Number of leaves in the tree built for `event_type` (0 if none). Lets tests
  // show that correlated atoms do not blow up into every combination.
  size_t debug_leaf_count(Types::UniqueEventTypeId event_type) {
    MintermTreeNode<z3::expr>* tree = tree_for(event_type);
    if (tree == nullptr) return 0;
    std::vector<MintermTreeNode<z3::expr>*> leaves;
    tree->collectLeaves(leaves);
    return leaves.size();
  }

  // True when the leaves' regions (phi) of event_type's tree are a partition:
  // satisfiable, pairwise disjoint, covering. Only the tree printer reads the
  // regions after the build, but a reduction that left them stale (backlog
  // item 38 without recompute_regions) would print wrong regions; tests check
  // it here. False if the type has no tree.
  bool debug_leaves_partition(Types::UniqueEventTypeId event_type) {
    MintermTreeNode<z3::expr>* tree = tree_for(event_type);
    if (tree == nullptr) return false;
    std::vector<MintermTreeNode<z3::expr>*> leaves;
    tree->collectLeaves(leaves);
    std::vector<z3::expr> regions;
    for (MintermTreeNode<z3::expr>* leaf : leaves) regions.push_back(leaf->phi);
    return algebra_.isPartition(regions);
  }

  // How many internal nodes MintermTreeNode::reduce() collapsed into leaves
  // for event_type's tree (0 if none, or if no tree exists for that type).
  size_t debug_reduced_node_count(Types::UniqueEventTypeId event_type) const {
    auto it = reduced_nodes_per_type_.find(event_type);
    return it == reduced_nodes_per_type_.end() ? 0 : it->second;
  }

  // How many tests the don't-care reduction (ShortCircuitStrategy, backlog
  // item 38) removed from event_type's tree (0 if none, or no tree).
  size_t debug_dont_care_removed_count(Types::UniqueEventTypeId event_type) const {
    auto it = dont_care_removed_per_type_.find(event_type);
    return it == dont_care_removed_per_type_.end() ? 0 : it->second;
  }

  // The atoms admitting event_type, as to_string(), in the order they were
  // actually refined in (whatever AtomOrderingStrategy produced it). Empty if
  // the type has no tree.
  std::vector<std::string>
  debug_atom_order(Types::UniqueEventTypeId event_type) const override {
    auto it = atom_order_per_type_.find(event_type);
    return it == atom_order_per_type_.end() ? std::vector<std::string>{} : it->second;
  }

  // The atoms `event_type`'s walk actually calls, as to_string(), by atom id:
  // the specialized copies when EngineSwitches::specialize_weak_attributes is
  // on (debug_atom_order and the printed trees name the query's own atoms).
  // Empty if the type has no tree.
  std::vector<std::string> debug_walked_atoms(Types::UniqueEventTypeId event_type) const {
    std::vector<std::string> out;
    auto it = atoms_per_type_.find(event_type);
    if (it == atoms_per_type_.end()) return out;
    for (const CEA::PhysicalPredicate* atom : it->second)
      out.push_back(atom->to_string());
    return out;
  }

  // The layout `event_type`'s tree is actually walked with: tree_layout_,
  // except that ArrayImplicit falls back to ArrayCompact for a tree deeper
  // than kMaxImplicitTreeDepth. Meaningless for a type without a tree.
  TreeLayoutStrategy debug_layout_in_use(Types::UniqueEventTypeId event_type) const {
    const FlatTree* flat = flat_for(event_type);
    if (flat != nullptr && tree_layout_ == TreeLayoutStrategy::ArrayImplicit
        && !flat->implicit) {
      return TreeLayoutStrategy::ArrayCompact;
    }
    return tree_layout_;
  }

  // ---- Walk benchmark hooks (core_bench --method walk / walk_eval) ---------
  //
  // They answer "what does the WALK cost, apart from the atoms?" (backlog
  // item 26's double check). A decision is the atom's eval() plus a few
  // instructions of walking; with ~30 ns atoms a layout's effect on those few
  // instructions is lost in the noise. So core_bench first records, for each
  // event, the outcome of every atom of its type's tree as one bit of a mask
  // (debug_atom_mask, untimed), then times the walk with each atom's eval()
  // replaced by reading its bit (debug_walk_with_masks). That leaves exactly
  // the traversal: the node loads, the index arithmetic and the loop exit, on
  // the real trees and the real sequence of outcomes. debug_walk_with_eval
  // times the same loop with the real atoms, so the difference between the
  // two is the atoms' share. Never called by the engine.

  // Bit k = the outcome of atom k of this event's type tree (atom ids follow
  // the order atoms were refined in). nullopt if the type has no tree or more
  // than 63 atoms (the array walk reads bit id + 1, see tagged_flat_trees_).
  std::optional<uint64_t> debug_atom_mask(Types::EventWrapper& event) override {
    auto atoms = atoms_per_type_.find(event.get_unique_event_type_id());
    if (atoms == atoms_per_type_.end() || atoms->second.size() > 63
        || tree_for(event.get_unique_event_type_id()) == nullptr) {
      return std::nullopt;
    }
    uint64_t mask = 0;
    for (size_t k = 0; k < atoms->second.size(); k++) {
      if (atoms->second[k]->eval(event)) mask |= uint64_t{1} << k;
    }
    return mask;
  }

  // Walks `event_type`'s tree once per mask with the selected layout, reading
  // each atom's outcome from the mask. Returns the total number of decisions
  // (equal to the sum of debug_path_length over the same events, which
  // core_bench checks), so the work cannot be optimized away.
  size_t debug_walk_with_masks(Types::UniqueEventTypeId event_type,
                               const std::vector<uint64_t>& masks) override {
    size_t decisions = 0;
    if (uses_shared_walk()) {
      const SharedNode* root = checked_shared(event_type).root();
      for (uint64_t mask : masks) {
        decisions += pointer_walk_steps</*kBranch=*/true>(root,
                                                          [mask](const SharedNode* node) {
                                                            return ((mask >> node->atom_id)
                                                                    & 1U)
                                                                   != 0;
                                                          });
      }
      return decisions;
    }
    if (tree_layout_ == TreeLayoutStrategy::PointerBranch) {
      const MintermTreeNode<z3::expr>* root = &checked_tree(event_type);
      for (uint64_t mask : masks) {
        decisions += pointer_walk_steps</*kBranch=*/true>(
          root, [mask](const MintermTreeNode<z3::expr>* node) {
            return ((mask >> node->atom_id) & 1U) != 0;
          });
      }
      return decisions;
    }
    if (is_pointer_layout()) {
      const MintermTreeNode<z3::expr>* root = &checked_tree(event_type);
      for (uint64_t mask : masks) {
        decisions += pointer_walk_steps(root,
                                        [mask](const MintermTreeNode<z3::expr>* node) {
                                          return ((mask >> node->atom_id) & 1U) != 0;
                                        });
      }
      return decisions;
    }
    // The tagged copy: each node's atom field holds (atom id + 1), so reading
    // the outcome takes exactly the loads the real walk takes to reach the
    // atom (see tagged_flat_trees_). Bit id + 1 of the shifted mask is atom
    // id's outcome.
    const FlatTree& tree = tagged_flat_trees_.at(event_type);
    for (uint64_t mask : masks) {
      const uint64_t shifted = mask << 1U;
      flat_walk</*kCountSteps=*/true>(
        tree,
        [shifted](CEA::PhysicalPredicate* tag, size_t /*index*/) {
          // NOLINTNEXTLINE(performance-no-int-to-ptr): the tag is an id, not a pointer
          return ((shifted >> reinterpret_cast<uintptr_t>(tag)) & 1U) != 0;
        },
        &decisions);
    }
    return decisions;
  }

  // The same loop with the real atoms, called the way each layout calls them
  // (operator() for Pointer, eval() otherwise). Returns the total decisions.
  size_t debug_walk_with_eval(Types::UniqueEventTypeId event_type,
                              std::vector<Types::EventWrapper>& events) override {
    size_t decisions = 0;
    if (tree_layout_ == TreeLayoutStrategy::Pointer) {
      const MintermTreeNode<z3::expr>* root = &checked_tree(event_type);
      for (Types::EventWrapper& event : events) {
        decisions += pointer_walk_steps(root,
                                        [&event](const MintermTreeNode<z3::expr>* node) {
                                          return (*node->split_atom)(event);
                                        });
      }
      return decisions;
    }
    if (uses_shared_walk()) {
      const SharedNode* root = checked_shared(event_type).root();
      for (Types::EventWrapper& event : events) {
        decisions += pointer_walk_steps</*kBranch=*/true>(root,
                                                          [&event](const SharedNode* node) {
                                                            return node->split_atom->eval(
                                                              event);
                                                          });
      }
      return decisions;
    }
    if (tree_layout_ == TreeLayoutStrategy::PointerBranch) {
      const MintermTreeNode<z3::expr>* root = &checked_tree(event_type);
      for (Types::EventWrapper& event : events) {
        decisions += pointer_walk_steps</*kBranch=*/true>(
          root, [&event](const MintermTreeNode<z3::expr>* node) {
            return node->split_atom->eval(event);
          });
      }
      return decisions;
    }
    if (tree_layout_ == TreeLayoutStrategy::PointerDirectEval) {
      const MintermTreeNode<z3::expr>* root = &checked_tree(event_type);
      for (Types::EventWrapper& event : events) {
        decisions += pointer_walk_steps(root,
                                        [&event](const MintermTreeNode<z3::expr>* node) {
                                          return node->split_atom->eval(event);
                                        });
      }
      return decisions;
    }
    const FlatTree& tree = checked_flat(event_type);
    for (Types::EventWrapper& event : events) {
      flat_walk</*kCountSteps=*/true>(
        tree,
        [&event](CEA::PhysicalPredicate* atom, size_t /*index*/) {
          return atom->eval(event);
        },
        &decisions);
    }
    return decisions;
  }

  // True if `event_type` has no tree and is evaluated directly (SAFETY NET).
  bool uses_direct_evaluation(Types::UniqueEventTypeId event_type) const {
    return direct_event_types_.contains(event_type);
  }

  // True if `event_type`'s tree exceeded the leaf cap and was rebuilt with
  // whole-predicate tests (LeafCapFallback::Predicates, backlog item 65).
  bool debug_cap_fallback(Types::UniqueEventTypeId event_type) const {
    return cap_fallbacks_.contains(event_type);
  }

  // TreeReduction other than Leaves (backlog item 68; tests): internal nodes
  // reduce_equal_subtrees removed from `event_type`'s tree, and its internal
  // nodes once equal subtrees are shared (the shared diagram's, with
  // TreeReduction::Shared and the branch walk). nullopt without a tree or
  // with TreeReduction::Leaves.
  std::optional<size_t>
  debug_equal_subtrees_removed(Types::UniqueEventTypeId event_type) const {
    auto found = equal_subtrees_removed_per_type_.find(event_type);
    if (found == equal_subtrees_removed_per_type_.end()) return std::nullopt;
    return found->second;
  }

  std::optional<size_t> debug_shared_internal(Types::UniqueEventTypeId event_type) const {
    auto found = shared_internal_per_type_.find(event_type);
    if (found == shared_internal_per_type_.end()) return std::nullopt;
    return found->second;
  }

  // Whether `event_type` is walked on a shared diagram (tests).
  bool debug_walks_shared(Types::UniqueEventTypeId event_type) const {
    return shared_for(event_type) != nullptr;
  }

  // One-line summary, useful to confirm the optimization is active in a run.
  std::string describe() const {
    std::string out = "MintermTreeEvaluator: " + std::to_string(predicates_.size())
                      + " predicates (" + std::to_string(catch_all_.size())
                      + " evaluated directly), " + std::to_string(atom_count_)
                      + " atoms (" + std::to_string(translator_.opaque_atom_count())
                      + " opaque), " + std::to_string(tree_count()) + " trees with "
                      + std::to_string(total_leaves_) + " leaves in total (largest "
                      + std::to_string(max_leaves_) + ", "
                      + std::to_string(reduced_nodes_) + " reduced)";
    // Only mentioned when non-default, so the printed text for the default
    // strategy (AsDiscovered) stays byte-identical to before this option
    // existed - no existing exact-text test needs to change for it.
    if (atom_order_ != nullptr) {
      out += "; atom order: given (" + std::to_string(atom_order_->per_event_type.size())
             + " event types"
             + (atom_order_->shuffle_seed.has_value() ? ", others shuffled)" : ")");
    } else if (atom_ordering_ == AtomOrderingStrategy::MostSharedAttributesFirst) {
      out += "; atom ordering: most-shared-attributes-first";
    }
    // Same convention: only mentioned when non-default.
    if (string_equality_ == StringEqualityStrategy::InternedEquality) {
      out += "; string equality: interned";
    }
    // Same convention: only mentioned when non-default.
    if (opaque_atom_merging_ == OpaqueAtomMergingStrategy::StructurallyIdentical) {
      out += "; opaque atom merging: on ("
             + std::to_string(translator_.merged_opaque_atom_count()) + " merged)";
    }
    // Same convention: only mentioned when non-default (and the counts above
    // keep their meaning: folded predicates still count as evaluated directly).
    if (!type_only_catch_all_.empty()) {
      out += "; type checks folded: " + std::to_string(type_only_catch_all_.size());
    }
    // Same convention: only mentioned when non-default.
    if (context_.switches.specialize_weak_attributes) {
      out += "; weak attributes specialized";
      if (context_.switches.inline_literal_comparisons) {
        out += " (literal comparisons inlined)";
      }
    }
    // Same convention: only mentioned when non-default.
    if (skips_decided_atoms(short_circuit_)) {
      out += "; short-circuit: decided atoms skipped";
    }
    if (reduces_dont_cares(short_circuit_)) {
      out += "; short-circuit: don't-care reduction ("
             + std::to_string(dont_care_removed_) + " tests removed)";
    }
    // Same convention: only mentioned when non-default.
    if (reduces_equal_subtrees(tree_reduction_)) {
      out += "; equal subtrees reduced: " + std::to_string(equal_subtrees_removed_)
             + " tree nodes removed, " + std::to_string(tree_internal_) + " tests left, "
             + std::to_string(shared_internal_) + " if shared";
      if (tree_reduction_ == TreeReduction::Shared) {
        out += uses_shared_walk() ? " (walked shared)"
                                  : " (shared walk: not used by this tree layout)";
      }
    }
    // Same convention: only mentioned when non-default.
    if (split_granularity_ != SplitGranularity::Atoms) {
      out += std::string("; split: ")
             + (split_granularity_ == SplitGranularity::Predicates ? "predicates"
                                                                   : "hybrid")
             + " (" + std::to_string(compound_units_)
             + " compound predicates tested whole)";
    }
    // Same convention: only mentioned when non-default.
    if (equality_switch_min_chain_ > 0) {
      if (uses_equality_switches()) {
        size_t switches = 0;
        size_t values = 0;
        size_t largest = 0;
        for (const auto& [event_type, lengths] : equality_switches_per_type_) {
          for (size_t length : lengths) {
            switches++;
            values += length;
            largest = std::max(largest, length);
          }
        }
        out += "; equality switches: " + std::to_string(switches) + " ("
               + std::to_string(values) + " values in all, largest "
               + std::to_string(largest) + ", chains of at least "
               + std::to_string(std::max<size_t>(equality_switch_min_chain_, 2))
               + (equality_switch_keys_ == EqualitySwitchKeys::IntegersOnly
                    ? ", integer keys only)"
                    : ")");
      } else {
        out += "; equality switches: not used by this tree layout";
      }
    }
    // Same convention: only mentioned when non-default.
    switch (tree_layout_) {
      case TreeLayoutStrategy::Pointer:
        out += "; tree layout: pointer, checked operator()";
        break;
      case TreeLayoutStrategy::PointerDirectEval:
        out += "; tree layout: pointer, select";
        break;
      case TreeLayoutStrategy::ArrayCompact:
        out += "; tree layout: compact array";
        break;
      case TreeLayoutStrategy::ArrayImplicit:
        out += "; tree layout: implicit array";
        break;
      case TreeLayoutStrategy::PointerBranch:  // the default since 2026-12-04
        break;
    }
    for (const auto& [event_type, depth] : implicit_fallbacks_) {
      out += "; event type " + std::to_string(event_type) + " too deep for the implicit "
             "array (depth " + std::to_string(depth) + "), compact array used";
    }
    for (const auto& [event_type, fallback] : cap_fallbacks_) {
      out += "; event type " + std::to_string(event_type) + " split on whole predicates ("
             + std::to_string(fallback.compound_units)
             + " compound predicates tested whole; " + fallback.reason + ")";
    }
    for (const auto& [event_type, reason] : direct_event_types_) {
      out += "; event type " + std::to_string(event_type) + " evaluated directly ("
             + reason + ")";
    }
    return out;
  }

  // The trees this evaluator built, in an orderly, readable form, for debugging
  // (mostly from unit tests: it shows what the optimization built for a set of
  // predicates). For example, for the predicates `x > 100`, `x > 50`, `x < 10`
  // on one event type:
  //
  //   MintermTreeEvaluator: 3 predicates (0 evaluated directly), 3 atoms (0 opaque), ...
  //
  //   Predicates
  //     [0] Event[1] > 100   (tree)
  //     [1] Event[1] > 50   (tree)
  //     [2] Event[1] < 10   (tree)
  //
  //   Event type 0: 4 leaves, 3 atoms
  //     Event[1] > 100 ?
  //     +-- true:  leaf #0 -> p0 p1   region: ...
  //     `-- false: Event[1] > 50 ?
  //         +-- true:  leaf #1 -> p1   region: ...
  //         `-- false: Event[1] < 10 ?
  //             +-- true:  leaf #2 -> p2   region: ...
  //             `-- false: leaf #3 -> (none)   region: ...
  //
  // Each internal node is the condition tested for an event (left = true, right
  // = false), each leaf lists the predicates (p<index>) that hold in its region.
  // Opaque atoms are tagged [opaque]; predicates and event types evaluated
  // directly say why. Read-only: printing never changes how events are evaluated.
  std::string trees_to_string(const TreePrintOptions& options = {}) const {
    std::ostringstream out;
    print_trees(out, options);
    return out.str();
  }

  void print_trees(std::ostream& out, const TreePrintOptions& options = {}) const {
    out << describe() << "\n\nPredicates\n";
    for (size_t i = 0; i < predicates_.size(); i++) {
      out << "  [" << i << "] " << predicates_[i]->to_string() << "   ";
      auto reason = catch_all_reasons_.find(i);
      if (reason != catch_all_reasons_.end()) {
        out << "(direct: " << reason->second << ")\n";
      } else {
        out << "(tree)\n";
      }
    }

    std::set<Types::UniqueEventTypeId> event_types;
    for (Types::UniqueEventTypeId type = 0; type < trees_.size(); type++) {
      if (trees_[type] != nullptr) event_types.insert(type);
    }
    for (const auto& [event_type, reason] : direct_event_types_)
      event_types.insert(event_type);

    MintermTreeNode<z3::expr>::Printer printer = make_printer(options);
    for (Types::UniqueEventTypeId event_type : event_types) {
      out << "\nEvent type " << event_type;
      const MintermTreeNode<z3::expr>* tree = tree_for(event_type);
      if (tree == nullptr) {
        out << ": evaluated directly (" << direct_event_types_.at(event_type) << ")\n";
        continue;
      }
      std::vector<const MintermTreeNode<z3::expr>*> leaves;
      tree->collectLeaves(leaves);
      std::set<const CEA::PhysicalPredicate*> atoms;
      collect_split_atoms(*tree, atoms);
      out << ": " << leaves.size() << " leaves, " << atoms.size() << " atoms";
      if (cap_fallbacks_.contains(event_type)) {
        out << " (split on whole predicates: " << cap_fallbacks_.at(event_type).reason
            << ")";
      }
      out << "\n";
      tree->print(out, printer, "  ");
    }
  }

 private:
  // Declaration order matters for destruction: the trees (which hold Z3
  // expressions) must be destroyed before the Z3 context they belong to, and
  // the predicates outlive everything that points into them.
  std::vector<std::shared_ptr<CEA::PhysicalPredicate>> predicates_;
  // The engine switches and the query's event types (evaluation_context.hpp).
  Evaluation::EvaluationContext context_;
  size_t max_leaves_per_tree_;
  AtomOrderingStrategy atom_ordering_;
  StringEqualityStrategy string_equality_;
  TreeLayoutStrategy tree_layout_;
  OpaqueAtomMergingStrategy opaque_atom_merging_;
  ShortCircuitStrategy short_circuit_;
  // Backlog item 37: the shortest chain of equality tests given a switch (0 =
  // off), and per event type the length of each chain that got one.
  size_t equality_switch_min_chain_;
  // Which chains qualify: all, or integer ones only (strings stay tests).
  EqualitySwitchKeys equality_switch_keys_;
  // Backlog items 20/57: an explicit refine order per event type, or nullptr.
  // Read only while building.
  std::shared_ptr<const AtomOrder> atom_order_;
  // Backlog item 6: atoms or whole predicates as the trees' tests.
  SplitGranularity split_granularity_;
  LeafCapFallback leaf_cap_fallback_;
  // Backlog item 68: how far each tree is reduced, and whether it is walked
  // as a shared diagram (see tree_reduction_strategy.hpp).
  TreeReduction tree_reduction_;
  std::map<Types::UniqueEventTypeId, std::vector<size_t>> equality_switches_per_type_;
  z3::context ctx_;
  PhysicalPredicateZ3Translator translator_;
  PhysicalPredicateZ3Algebra algebra_;

  // Predicates evaluated directly on every event (index, predicate).
  std::vector<std::pair<size_t, CEA::PhysicalPredicate*>> catch_all_;
  // With EngineSwitches::fold_type_checks (backlog item 18), catch_all_ split
  // in two: the predicates whose value depends only on the event's type
  // (PhysicalPredicate::value_for_event_type has a value for every type of the
  // query: CheckStreamTypePredicate, CheckEventNamePredicate), whose values are
  // folded into folded_base_ and into every leaf, and the rest, still
  // evaluated on every event. Both empty when the switch is off.
  std::vector<std::pair<size_t, CEA::PhysicalPredicate*>> type_only_catch_all_;
  std::vector<std::pair<size_t, CEA::PhysicalPredicate*>> runtime_catch_all_;
  // Indexed by event type id: the type-only predicates' values for that type
  // (sized predicates_.size()), for every type of the query
  // (EvaluationContext::event_types) when folding is on; empty otherwise.
  std::vector<std::optional<Bitset>> folded_base_;
  // Why each of those is evaluated directly (index -> reason, for printing).
  std::map<size_t, std::string> catch_all_reasons_;
  // Indices of the predicates the trees are responsible for.
  std::vector<size_t> optimizable_indices_;
  // One minterm tree per event type, indexed by its id (null = no tree). Event
  // type ids are small and dense (their position in the catalog), so this is a
  // direct index instead of a hash lookup on every event.
  std::vector<std::unique_ptr<MintermTreeNode<z3::expr>>> trees_;
  // Event types without a tree, with the reason (for describe()).
  std::map<Types::UniqueEventTypeId, std::string> direct_event_types_;

  // What a type without a tree evaluates on each event (backlog item 65),
  // built once at the end of build() and mirroring the baseline's
  // PredicateEvaluator::TypePlan, so that a type evaluated directly costs what
  // the baseline costs:
  //   - with EngineSwitches::fold_type_checks, `run` holds only the optimizable
  //     predicates that can hold for the type (admitted, or admitting every
  //     type), called through eval(): the admitted-type check operator() does
  //     could only pass, and the others' bits stay 0, as operator() leaves
  //     them;
  //   - without it (`gated`), every optimizable predicate, through operator(),
  //     exactly as before the switch existed.
  // Either way the type's specialized copy is called when there is one (item
  // 8). Indexed by type id; empty for a type with a tree.
  struct DirectPlan {
    std::vector<std::pair<size_t, CEA::PhysicalPredicate*>> run;
    bool gated = true;
  };

  std::vector<std::optional<DirectPlan>> direct_plans_;

  const DirectPlan* direct_plan_for(Types::UniqueEventTypeId event_type) const {
    if (event_type >= direct_plans_.size()) return nullptr;
    const std::optional<DirectPlan>& plan = direct_plans_[event_type];
    return plan.has_value() ? &*plan : nullptr;
  }

  // Types whose atom tree exceeded the leaf cap and that were rebuilt with
  // whole-predicate tests (LeafCapFallback::Predicates, backlog item 65): why
  // (the cap's message) and how many compound predicates the new tree tests.
  struct CapFallback {
    std::string reason;
    size_t compound_units = 0;
  };

  std::map<Types::UniqueEventTypeId, CapFallback> cap_fallbacks_;

  // ---- Weak attributes specialized (EngineSwitches, backlog item 8) --------
  //
  // The trees are built from the query's own atoms (translation, merging and
  // the Z3 caches all know them by address), and only then is each atom of an
  // event type's tree replaced by its copy specialized for that type (see
  // PhysicalPredicate::specialize_for): the walks are the same, the atoms they
  // call are cheaper. All empty when the switch is off.

  // The copies, owned here for the evaluator's life.
  std::vector<std::unique_ptr<CEA::PhysicalPredicate>> specialized_copies_;
  // Tree atoms only: copy -> the query's own atom, for printing.
  std::unordered_map<const CEA::PhysicalPredicate*, const CEA::PhysicalPredicate*>
    original_atoms_;
  // Indexed by event type id, then by predicate index: what to call for the
  // predicates evaluated outside the trees (catch_all_, and for a type without
  // a tree all of them): the specialized copy, or the predicate itself if it
  // has none. Empty for a type where nothing has a copy.
  std::vector<std::vector<CEA::PhysicalPredicate*>> specialized_predicates_;

  const std::vector<CEA::PhysicalPredicate*>*
  specialized_for(Types::UniqueEventTypeId event_type) const {
    if (event_type >= specialized_predicates_.size()
        || specialized_predicates_[event_type].empty()) {
      return nullptr;
    }
    return &specialized_predicates_[event_type];
  }

  const CEA::PhysicalPredicate* original_of(const CEA::PhysicalPredicate* atom) const {
    auto it = original_atoms_.find(atom);
    return it == original_atoms_.end() ? atom : it->second;
  }

  // ---- Array layouts (TreeLayoutStrategy::ArrayCompact / ArrayImplicit) ----
  //
  // The same tree as trees_ (built, then reduced), copied into contiguous
  // memory so the walk follows indices instead of unique_ptrs. trees_ keeps
  // the pointer version, which printing and the debug_* methods read. Only
  // filled when an array layout is selected.

  // ArrayCompact: one entry per INTERNAL node, in breadth-first order (the
  // root, if it is not a leaf, is nodes[0]). Leaves are not nodes: a child
  // index >= 0 is the next internal node, a negative one is ~leaf_index into
  // leaf_bits. child[1] is the "atom true" side (the pointer tree's left),
  // child[0] the "atom false" side, so the atom's bool picks the child
  // directly, with no if/else on its outcome.
  struct FlatNode {
    CEA::PhysicalPredicate* atom;
    std::array<int32_t, 2> child;
  };

  // ArrayImplicit: slot i of a full binary tree; its children are 2i+1 (atom
  // false) and 2i+2 (atom true), so no child index is stored and the next
  // slot is simply 2i + 1 + atom(event). atom == nullptr marks a leaf, whose
  // bits are leaf_bits[leaf]. Slots under a leaf are never reached and stay
  // empty.
  struct ImplicitSlot {
    CEA::PhysicalPredicate* atom = nullptr;
    int32_t leaf = -1;
  };

  struct FlatTree {
    bool implicit = false;            // which of the two arrays below is used
    std::vector<FlatNode> nodes;      // ArrayCompact
    int32_t root = 0;                 // ArrayCompact: nodes index, or ~leaf
    std::vector<ImplicitSlot> slots;  // ArrayImplicit
    std::vector<Bitset> leaf_bits;    // both: leaf index -> satisfied predicates
  };

  // Indexed by event type id, like trees_ (empty = no array for that type).
  std::vector<std::optional<FlatTree>> flat_trees_;

  // TreeReduction::Shared with the branch walk (backlog item 68): each type's
  // finished tree as a shared diagram, the copy the walk uses (trees_ keeps
  // the tree, which printing and the debug_* methods read, as with the
  // arrays). Indexed by event type id; null = none.
  std::vector<std::unique_ptr<SharedTree>> shared_trees_;

  // ---- Per-type lookups (trees_, flat_trees_, folded_base_) ----------------
  MintermTreeNode<z3::expr>* tree_for(Types::UniqueEventTypeId event_type) const {
    return event_type < trees_.size() ? trees_[event_type].get() : nullptr;
  }

  const FlatTree* flat_for(Types::UniqueEventTypeId event_type) const {
    if (event_type >= flat_trees_.size()) return nullptr;
    const std::optional<FlatTree>& flat = flat_trees_[event_type];
    return flat.has_value() ? &*flat : nullptr;
  }

  const SharedTree* shared_for(Types::UniqueEventTypeId event_type) const {
    return event_type < shared_trees_.size() ? shared_trees_[event_type].get() : nullptr;
  }

  const SharedTree& checked_shared(Types::UniqueEventTypeId event_type) const {
    const SharedTree* shared = shared_for(event_type);
    if (shared == nullptr)
      throw std::out_of_range("no shared diagram for this event type");
    return *shared;
  }

  const Bitset* folded_base_for(Types::UniqueEventTypeId event_type) const {
    if (event_type >= folded_base_.size()) return nullptr;
    const std::optional<Bitset>& base = folded_base_[event_type];
    return base.has_value() ? &*base : nullptr;
  }

  // Like the map .at() these replaced (benchmark hooks): throws if missing.
  const MintermTreeNode<z3::expr>&
  checked_tree(Types::UniqueEventTypeId event_type) const {
    const MintermTreeNode<z3::expr>* tree = tree_for(event_type);
    if (tree == nullptr) throw std::out_of_range("no minterm tree for this event type");
    return *tree;
  }

  const FlatTree& checked_flat(Types::UniqueEventTypeId event_type) const {
    const FlatTree* flat = flat_for(event_type);
    if (flat == nullptr) throw std::out_of_range("no array tree for this event type");
    return *flat;
  }

  size_t tree_count() const {
    return static_cast<size_t>(
      std::count_if(trees_.begin(), trees_.end(), [](const auto& tree) {
        return tree != nullptr;
      }));
  }

  template <typename T>
  static void put(std::vector<T>& by_type, Types::UniqueEventTypeId event_type, T value) {
    if (event_type >= by_type.size()) by_type.resize(event_type + 1);
    by_type[event_type] = std::move(value);
  }

  // Walk benchmark only: per event type, its tree's atoms in refine order;
  // atom k is bit k of debug_atom_mask's mask and every node's atom_id.
  std::unordered_map<Types::UniqueEventTypeId, std::vector<CEA::PhysicalPredicate*>>
    atoms_per_type_;
  // Walk benchmark only (array layouts): a copy of each flat tree in which
  // every atom pointer is replaced by the tag (atom id + 1), never a real
  // address. The mask walk reads the tag exactly where the real walk reads
  // the atom pointer, so both do the same loads in the same order; only the
  // virtual eval() call becomes a shift. (+1 keeps an implicit leaf, whose
  // atom is nullptr, distinguishable from atom 0.)
  std::unordered_map<Types::UniqueEventTypeId, FlatTree> tagged_flat_trees_;

  static FlatTree
  tag_atoms(FlatTree tree, const std::vector<CEA::PhysicalPredicate*>& atoms) {
    std::unordered_map<const CEA::PhysicalPredicate*, uintptr_t> tag;
    for (size_t k = 0; k < atoms.size(); k++) tag.emplace(atoms[k], k + 1);
    auto as_tag = [&tag](CEA::PhysicalPredicate* atom) {
      // NOLINTNEXTLINE(performance-no-int-to-ptr): a tag, never dereferenced
      return reinterpret_cast<CEA::PhysicalPredicate*>(tag.at(atom));
    };
    for (FlatNode& node : tree.nodes) node.atom = as_tag(node.atom);
    for (ImplicitSlot& slot : tree.slots) {
      if (slot.atom != nullptr) slot.atom = as_tag(slot.atom);
    }
    return tree;
  }

  // Sets every internal node's atom_id to its atom's position in `ids`.
  static void
  assign_atom_ids(MintermTreeNode<z3::expr>& node,
                  const std::unordered_map<const CEA::PhysicalPredicate*, uint32_t>& ids) {
    if (node.isLeaf()) return;
    node.atom_id = ids.at(node.split_atom);
    assign_atom_ids(*node.left, ids);
    assign_atom_ids(*node.right, ids);
  }

  // Replaces every internal node's atom by `copies[atom_id]`.
  static void replace_atoms(MintermTreeNode<z3::expr>& node,
                            const std::vector<CEA::PhysicalPredicate*>& copies) {
    if (node.isLeaf()) return;
    node.split_atom = copies[node.atom_id];
    replace_atoms(*node.left, copies);
    replace_atoms(*node.right, copies);
  }

  // How specialize_for makes the per-type copies: with
  // EngineSwitches::inline_literal_comparisons (item 55), an attribute
  // compared with a literal becomes one CompareWithConstant atom.
  CEA::SpecializeOptions specialize_options() const {
    return {.literal_comparisons = context_.switches.inline_literal_comparisons};
  }

  // `atoms`, each one replaced by its copy specialized for `event_type` (or
  // kept, if it has none).
  std::vector<CEA::PhysicalPredicate*>
  specialize_atoms(const std::vector<CEA::PhysicalPredicate*>& atoms,
                   Types::UniqueEventTypeId event_type) {
    std::vector<CEA::PhysicalPredicate*> out;
    out.reserve(atoms.size());
    for (CEA::PhysicalPredicate* atom : atoms) {
      std::unique_ptr<CEA::PhysicalPredicate>
        copy = atom->specialize_for(event_type, specialize_options());
      if (copy == nullptr) {
        out.push_back(atom);
        continue;
      }
      original_atoms_.emplace(copy.get(), atom);
      out.push_back(copy.get());
      specialized_copies_.push_back(std::move(copy));
    }
    return out;
  }

  // Fills specialized_predicates_ for `event_type`: the predicates evaluated
  // outside its tree.
  void specialize_outside_tree(Types::UniqueEventTypeId event_type) {
    std::vector<CEA::PhysicalPredicate*> row;
    auto specialize = [&](size_t index) {
      std::unique_ptr<CEA::PhysicalPredicate>
        copy = predicates_[index]->specialize_for(event_type, specialize_options());
      if (copy == nullptr) return;
      if (row.empty()) {
        row.reserve(predicates_.size());
        for (const auto& predicate : predicates_) row.push_back(predicate.get());
      }
      row[index] = copy.get();
      specialized_copies_.push_back(std::move(copy));
    };
    // A predicate that can't hold for the type keeps the original: operator()
    // stops at the admitted-type check before reading anything.
    auto can_hold = [&](size_t index) {
      return predicates_[index]->admits_any_event_type
             || predicates_[index]->admissible_event_types.contains(event_type);
    };
    for (const auto& [index, predicate] : catch_all_) {
      if (can_hold(index)) specialize(index);
    }
    if (direct_event_types_.contains(event_type)) {
      for (size_t index : optimizable_indices_) {
        if (can_hold(index)) specialize(index);
      }
    }
    if (!row.empty()) put(specialized_predicates_, event_type, std::move(row));
  }

  // Types whose tree was too deep for ArrayImplicit (type -> depth).
  std::map<Types::UniqueEventTypeId, size_t> implicit_fallbacks_;

  // The array walk: returns the index (into leaf_bits) of the leaf reached.
  // `outcome(atom, index)` gives the truth value of the node's atom, where
  // index is the node's position in tree.nodes / tree.slots. The engine passes
  // a lambda calling atom->eval(event) and ignoring index; the walk benchmark
  // passes one that reads the atom's bit from a recorded mask instead. Both
  // are inlined, so the engine's walk is exactly the code below with eval().
  // With kCountSteps (debug and benchmark only) it also counts the decisions
  // into *steps; the engine instantiates it with false, so its walk contains
  // no counting at all.
  template <bool kCountSteps, typename Outcome>
  static size_t
  flat_walk(const FlatTree& tree, Outcome&& outcome, size_t* steps = nullptr) {
    if (tree.implicit) {
      size_t i = 0;
      while (tree.slots[i].atom != nullptr) {
        if constexpr (kCountSteps) (*steps)++;
        // false -> 2i+1, true -> 2i+2: the outcome (0 or 1) is added, no if.
        i = 2 * i + 1 + static_cast<size_t>(outcome(tree.slots[i].atom, i));
      }
      return static_cast<size_t>(tree.slots[i].leaf);
    }
    int32_t i = tree.root;
    while (i >= 0) {
      if constexpr (kCountSteps) (*steps)++;
      const auto at = static_cast<size_t>(i);
      const FlatNode& node = tree.nodes[at];
      i = node.child[static_cast<size_t>(outcome(node.atom, at))];
    }
    const int32_t leaf = ~i;  // a leaf is stored as ~(its index), always >= 0 here
    return static_cast<size_t>(leaf);
  }

  // The pointer tree's walk with the outcome supplied by `outcome(node)`, as
  // flat_walk. Benchmark only (debug_walk_with_*): the engine's own pointer
  // walk in operator() stays as it was. Returns the number of decisions.
  // kBranch picks the child through branch_child (PointerBranch, item 53).
  template <bool kBranch = false, typename Node, typename Outcome>
  static size_t pointer_walk_steps(const Node* node, Outcome&& outcome) {
    size_t steps = 0;
    while (!node->isLeaf()) {
      steps++;
      if constexpr (kBranch) {
        node = branch_child(node, outcome(node));
      } else {
        node = outcome(node) ? child_ptr(node->left) : child_ptr(node->right);
      }
    }
    return steps;
  }

  // The child of `node` for `outcome`, chosen by a conditional jump (backlog
  // item 53, TreeLayoutStrategy::PointerBranch). Written as `outcome ? left :
  // right`, clang emits a cmov: no branch, so the next node's address (and the
  // next atom's loads) waits for this atom's result. An asm statement with
  // side effects cannot be if-converted, so with one in a single arm the
  // compiler must keep the jump; the CPU then predicts the side and starts the
  // next atom before this one returns. The asm emits no instruction.
  template <typename Node>
  static Node* branch_child(Node* node, bool outcome) {
    if (outcome) {
      asm volatile("");  // NOLINT(hicpp-no-assembler): keeps the branch, emits nothing
      return child_ptr(node->left);
    }
    return child_ptr(node->right);
  }

  // A child as a plain pointer: the tree owns its children, a SharedTree's
  // nodes point to theirs.
  template <typename Node>
  static Node* child_ptr(const std::unique_ptr<Node>& child) {
    return child.get();
  }

  template <typename Node>
  static Node* child_ptr(Node* child) {
    return child;
  }

  // The branch walk over a shared diagram (TreeReduction::Shared, item 68),
  // with the equality switches when they are on. Returns the leaf reached.
  const SharedNode&
  walk_shared(Types::EventWrapper& event, const SharedTree& shared) const {
    const SharedNode* node = shared.root();
    if (uses_equality_switches()) {
      while (!node->isLeaf()) {
        node = node->eq_switch != nullptr
                 ? node->eq_switch->child(event)
                 : branch_child(node, node->split_atom->eval(event));
      }
      return *node;
    }
    while (!node->isLeaf()) {
      node = branch_child(node, node->split_atom->eval(event));
    }
    return *node;
  }

  // Whether the walk runs on the shared diagrams (item 68): only the branch
  // walk, the default layout, has them.
  bool uses_shared_walk() const {
    return tree_reduction_ == TreeReduction::Shared
           && tree_layout_ == TreeLayoutStrategy::PointerBranch;
  }

  // Whether the walk takes the equality switches (backlog item 37): only the
  // branch walk, the default layout, has them.
  bool uses_equality_switches() const {
    return equality_switch_min_chain_ > 0
           && tree_layout_ == TreeLayoutStrategy::PointerBranch;
  }

  // The layouts walked over the pointer nodes (no flat copy is built).
  bool is_pointer_layout() const {
    return tree_layout_ == TreeLayoutStrategy::Pointer
           || tree_layout_ == TreeLayoutStrategy::PointerDirectEval
           || tree_layout_ == TreeLayoutStrategy::PointerBranch;
  }

  // Copies a built (and reduced) pointer tree into the compact array, breadth
  // first: `order` lists the internal nodes in the order they get their index,
  // so nodes[k] always describes order[k].
  static FlatTree flatten_compact(const MintermTreeNode<z3::expr>& root) {
    FlatTree out;
    if (root.isLeaf()) {
      out.leaf_bits.push_back(root.satisfied_predicates);
      out.root = ~int32_t{0};
      return out;
    }
    std::vector<const MintermTreeNode<z3::expr>*> order{&root};
    // A child's index: a new leaf_bits entry for a leaf, or its future place in
    // `order`/nodes for an internal node.
    auto index_of = [&](const MintermTreeNode<z3::expr>* child) -> int32_t {
      if (child->isLeaf()) {
        out.leaf_bits.push_back(child->satisfied_predicates);
        return ~static_cast<int32_t>(out.leaf_bits.size() - 1);
      }
      order.push_back(child);
      return static_cast<int32_t>(order.size() - 1);
    };
    for (size_t k = 0; k < order.size(); k++) {
      const MintermTreeNode<z3::expr>* node = order[k];
      FlatNode flat{node->split_atom, {0, 0}};
      flat.child[1] = index_of(node->left.get());   // atom true
      flat.child[0] = index_of(node->right.get());  // atom false
      out.nodes.push_back(flat);
    }
    out.root = 0;
    return out;
  }

  // Number of decisions on the longest root-to-leaf path (0 for a lone leaf).
  static size_t tree_depth(const MintermTreeNode<z3::expr>& node) {
    if (node.isLeaf()) return 0;
    return 1 + std::max(tree_depth(*node.left), tree_depth(*node.right));
  }

  // Copies a built (and reduced) pointer tree into the implicit array. The
  // caller has checked the depth, so the array (2^(depth+1) - 1 slots) is
  // bounded.
  static FlatTree flatten_implicit(const MintermTreeNode<z3::expr>& root, size_t depth) {
    FlatTree out;
    out.implicit = true;
    out.slots.resize((size_t{1} << (depth + 1)) - 1);
    place_implicit(root, 0, out);
    return out;
  }

  static void
  place_implicit(const MintermTreeNode<z3::expr>& node, size_t slot, FlatTree& out) {
    if (node.isLeaf()) {
      out.leaf_bits.push_back(node.satisfied_predicates);
      out.slots[slot].leaf = static_cast<int32_t>(out.leaf_bits.size() - 1);
      return;
    }
    out.slots[slot].atom = node.split_atom;
    place_implicit(*node.right, 2 * slot + 1, out);  // atom false
    place_implicit(*node.left, 2 * slot + 2, out);   // atom true
  }

  size_t atom_count_ = 0;
  // Backlog item 6: compound predicates tested whole, over every type's tree.
  size_t compound_units_ = 0;
  size_t total_leaves_ = 0;
  size_t max_leaves_ = 0;
  size_t reduced_nodes_ = 0;
  // Per event type: how many internal nodes MintermTreeNode::reduce()
  // collapsed for that type's tree. Absent for a type with no tree.
  std::unordered_map<Types::UniqueEventTypeId, size_t> reduced_nodes_per_type_;
  // Per event type, and in total: tests removed by the don't-care reduction
  // (ShortCircuitStrategy, backlog item 38).
  std::unordered_map<Types::UniqueEventTypeId, size_t> dont_care_removed_per_type_;
  size_t dont_care_removed_ = 0;
  // Per event type, and in total (TreeReduction other than Leaves, backlog
  // item 68): internal nodes removed by reduce_equal_subtrees, and the
  // internal nodes of the finished tree once equal subtrees are shared (R1;
  // the size of the shared diagram the walk uses with TreeReduction::Shared).
  std::unordered_map<Types::UniqueEventTypeId, size_t> equal_subtrees_removed_per_type_;
  size_t equal_subtrees_removed_ = 0;
  std::unordered_map<Types::UniqueEventTypeId, size_t> shared_internal_per_type_;
  size_t tree_internal_ = 0;
  size_t shared_internal_ = 0;
  // Per event type: the atoms, as to_string(), in the order they were refined
  // in (see debug_atom_order). Testing only.
  std::unordered_map<Types::UniqueEventTypeId, std::vector<std::string>> atom_order_per_type_;

  void build() {
    ZoneScopedN("MintermTree::build");
    // Step 1: decide which predicates the trees handle. A predicate that admits
    // any event type, or that contains an atom doing so, cannot be tied to one
    // event type's tree, so it is evaluated directly.
    std::vector<CEA::PhysicalPredicate*> optimizable_roots;
    for (size_t i = 0; i < predicates_.size(); i++) {
      CEA::PhysicalPredicate* predicate = predicates_[i].get();
      std::optional<std::string> reason = direct_evaluation_reason(predicate);
      if (!reason.has_value()) {
        optimizable_indices_.push_back(i);
        optimizable_roots.push_back(predicate);
      } else {
        catch_all_.emplace_back(i, predicate);
        catch_all_reasons_[i] = *reason;
      }
    }

    fold_type_only_predicates();

    std::vector<CEA::PhysicalPredicate*> atoms = GetAllAtomicPhysicalPredicates(
      optimizable_roots);
    atom_count_ = atoms.size();

    // The event types we must handle: any type some optimizable predicate or
    // atom admits.
    std::set<Types::UniqueEventTypeId> event_types;
    for (CEA::PhysicalPredicate* root : optimizable_roots) {
      event_types.insert(root->admissible_event_types.begin(),
                         root->admissible_event_types.end());
    }
    for (CEA::PhysicalPredicate* atom : atoms) {
      event_types.insert(atom->admissible_event_types.begin(),
                         atom->admissible_event_types.end());
    }

    for (Types::UniqueEventTypeId event_type : event_types) {
      try {
        compound_units_ += build_tree_for_event_type(event_type, atoms, split_granularity_);
      } catch (const SatUnknownError& error) {
        use_direct_evaluation(event_type, error.what());
      } catch (const MintermTreeTooLargeError& error) {
        retry_with_whole_predicates(event_type, atoms, error.what());
      } catch (const z3::exception& error) {
        use_direct_evaluation(event_type, error.msg());
      }
    }

    // Item 8, once it is known which types have no tree.
    if (context_.switches.specialize_weak_attributes) {
      event_types.insert(context_.event_types.begin(), context_.event_types.end());
      for (Types::UniqueEventTypeId event_type : event_types) {
        specialize_outside_tree(event_type);
      }
    }

    // Item 65: the plans of the types without a tree, after specialization so
    // they call the copies.
    for (const auto& [event_type, reason] : direct_event_types_) {
      build_direct_plan(event_type);
    }
  }

  // A type whose tree exceeded the leaf cap (backlog item 65). With
  // LeafCapFallback::Predicates, its tree is built again with every compound
  // predicate as one test (SplitGranularity::Predicates): at most one leaf per
  // combination of predicate values, usually far fewer than the atom tree's.
  // Not retried (evaluated directly, as before) when the option is off, when
  // the first tree already tested whole predicates, or when no predicate of
  // the type is compound (the second tree would be the same tree). If the
  // second tree fails too, the type is evaluated directly, and the reason
  // names both attempts.
  void retry_with_whole_predicates(Types::UniqueEventTypeId event_type,
                                   const std::vector<CEA::PhysicalPredicate*>& atoms,
                                   const std::string& reason) {
    if (leaf_cap_fallback_ != LeafCapFallback::Predicates
        || split_granularity_ == SplitGranularity::Predicates
        || !has_compound_predicate(event_type)) {
      use_direct_evaluation(event_type, reason);
      return;
    }
    const std::string second = "; with whole predicates: ";
    try {
      const size_t compound = build_tree_for_event_type(event_type,
                                                        atoms,
                                                        SplitGranularity::Predicates);
      // A type with nothing to build a tree from is evaluated directly
      // without throwing (see build_tree_for_event_type).
      if (tree_for(event_type) != nullptr) {
        cap_fallbacks_[event_type] = CapFallback{reason, compound};
      }
    } catch (const SatUnknownError& error) {
      use_direct_evaluation(event_type, reason + second + error.what());
    } catch (const MintermTreeTooLargeError& error) {
      use_direct_evaluation(event_type, reason + second + error.what());
    } catch (const z3::exception& error) {
      use_direct_evaluation(event_type, reason + second + error.msg());
    }
  }

  // True if some tree predicate that can hold for `event_type` combines
  // several atoms (And/Or/Not).
  bool has_compound_predicate(Types::UniqueEventTypeId event_type) const {
    return std::any_of(
      optimizable_indices_.begin(), optimizable_indices_.end(), [&](size_t index) {
        const CEA::PhysicalPredicate* predicate = predicates_[index].get();
        return predicate->is_compound()
               && (predicate->admits_any_event_type
                   || predicate->admissible_event_types.contains(event_type));
      });
  }

  // Fills direct_plans_ for a type without a tree (see DirectPlan).
  void build_direct_plan(Types::UniqueEventTypeId event_type) {
    DirectPlan plan;
    plan.gated = !context_.switches.fold_type_checks;
    const std::vector<CEA::PhysicalPredicate*>* specialized = specialized_for(event_type);
    for (size_t index : optimizable_indices_) {
      CEA::PhysicalPredicate* predicate = predicates_[index].get();
      const bool can_hold = predicate->admits_any_event_type
                            || predicate->admissible_event_types.contains(event_type);
      if (!plan.gated && !can_hold) continue;  // operator() would say false
      if (specialized != nullptr) predicate = (*specialized)[index];
      plan.run.emplace_back(index, predicate);
    }
    put(direct_plans_, event_type, std::optional<DirectPlan>(std::move(plan)));
  }

  // Why a predicate must be evaluated directly, or nullopt if the trees can
  // handle it. A predicate is optimizable if it names specific event types and so
  // do all of its atoms, and none of its atoms can fail when evaluated
  // speculatively (a division that the baseline's short-circuit might have
  // guarded).
  //
  // A compound predicate (And/Or/Not) that admits any event type is nevertheless
  // handled by the trees. The CEQL visitor for weakly typed filters builds
  // `alias[a OR b]` with the constructor that admits every event type (it
  // computes the union of the children's event types but does not apply it),
  // and an And or Not whose children are all such Ors admits every type too
  // (`alias[(a OR b) AND (c OR d)]`, backlog item 39; before that only a
  // top-level Or was accepted, and these stayed direct). That is harmless at
  // runtime: the event-type checks still happen inside, at each Or's children
  // (operator()), and the translation mirrors exactly where they happen (gated
  // or not, see PhysicalPredicate::translate). So as long as every atom names
  // its event types, the trees can handle it; an event type whose formula would
  // need an atom evaluated outside its types falls back through
  // tree_can_reproduce. An atom that admits every event type (stream/event name
  // checks, ...) depends on the event itself and stays direct.
  static std::optional<std::string>
  direct_evaluation_reason(CEA::PhysicalPredicate* predicate) {
    const std::string admits_any = "it admits any event type";
    if (predicate->admits_any_event_type && !predicate->is_compound()) {
      return admits_any;
    }
    std::vector<CEA::PhysicalPredicate*> atoms;
    GetAllAtomicPhysicalPredicates(predicate, atoms);
    for (CEA::PhysicalPredicate* atom : atoms) {
      if (atom->admits_any_event_type) return admits_any;
      if (!speculation_safe(atom)) {
        return "an atom could fail if evaluated early (integer division or modulo by an "
               "unknown divisor)";
      }
    }
    return std::nullopt;
  }

  // ---- Printing -------------------------------------------------------------

  // The distinct atoms tested somewhere in a tree.
  static void collect_split_atoms(const MintermTreeNode<z3::expr>& node,
                                  std::set<const CEA::PhysicalPredicate*>& atoms) {
    if (node.isLeaf()) return;
    atoms.insert(node.split_atom);
    collect_split_atoms(*node.left, atoms);
    collect_split_atoms(*node.right, atoms);
  }

  // A formula on one line, cut to `max_chars` (Z3 prints multi-line, indented).
  static std::string compact(const std::string& text, size_t max_chars) {
    std::string out;
    for (char c : text) {
      bool space = c == ' ' || c == '\n' || c == '\t';
      if (space && (out.empty() || out.back() == ' ')) continue;
      out.push_back(space ? ' ' : c);
    }
    if (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > max_chars) out = out.substr(0, max_chars) + "...";
    return out;
  }

  MintermTreeNode<z3::expr>::Printer make_printer(const TreePrintOptions& options) const {
    MintermTreeNode<z3::expr>::Printer printer;
    printer.atom_label = [this](const CEA::PhysicalPredicate* atom) {
      const CEA::PhysicalPredicate* original = original_of(atom);
      return original->to_string() + (translator_.is_opaque(original) ? " [opaque]" : "");
    };
    printer.leaf_label = [this](const MintermTreeNode<z3::expr>& leaf) {
      std::string bits;
      for (size_t i = 0; i < predicates_.size() && i < leaf.satisfied_predicates.size();
           i++) {
        if (!leaf.satisfied_predicates.test(i)) continue;
        if (!bits.empty()) bits += " ";
        bits += "p" + std::to_string(i);
      }
      return bits.empty() ? std::string("(none)") : bits;
    };
    if (options.show_regions) {
      printer.region_label =
        [max_chars = options.max_region_chars](const z3::expr& region) {
          return compact(region.to_string(), max_chars);
        };
    }
    return printer;
  }

  // Can the tree reproduce `node`'s evaluation for events of `event_type`?
  // The tree only knows the atoms that admit the event type. At runtime, though,
  // the children of And/Not are evaluated without any type check (eval()), so
  // such a child that does not admit the type would be evaluated but missing
  // from the tree. The CEQL visitors never build that shape (an And admits the
  // intersection of its children's types), but hand-built predicates can.
  static bool tree_can_reproduce(const CEA::PhysicalPredicate* node,
                                 Types::UniqueEventTypeId event_type,
                                 bool gated) {
    bool admitted = node->admits_any_event_type
                    || node->admissible_event_types.contains(event_type);
    // Gated and not admitted: never evaluated, its formula is a constant false.
    if (gated && !admitted) return true;
    if (!node->is_compound()) return admitted;

    // Or evaluates its children through operator() (gated); And/Not do not.
    bool children_gated = dynamic_cast<const CEA::OrPredicate*>(node) != nullptr;
    for (const CEA::PhysicalPredicate* child : node->get_children()) {
      if (!tree_can_reproduce(child, event_type, children_gated)) return false;
    }
    return true;
  }

  // EngineSwitches::fold_type_checks (backlog item 18). Splits catch_all_ into
  // the predicates whose value depends only on the event's type, for EVERY
  // type the query can receive (value_for_event_type has a value for each of
  // context_.event_types), and the rest; then computes each type's base: the
  // type-only predicates' values for that type. Their bits are later ORed
  // into every leaf of that type's tree, and the per-event loop skips them.
  // A type outside context_.event_types gets no base and is evaluated as
  // before. No-op when the switch is off or no event types were given.
  void fold_type_only_predicates() {
    if (!context_.switches.fold_type_checks || context_.event_types.empty()) return;
    for (const auto& [index, predicate] : catch_all_) {
      bool type_only = true;
      for (Types::UniqueEventTypeId type : context_.event_types) {
        if (!predicate->value_for_event_type(type).has_value()) {
          type_only = false;
          break;
        }
      }
      (type_only ? type_only_catch_all_ : runtime_catch_all_).emplace_back(index, predicate);
    }
    for (Types::UniqueEventTypeId type : context_.event_types) {
      Bitset base(predicates_.size());
      for (const auto& [index, predicate] : type_only_catch_all_) {
        if (predicate->value_for_event_type(type).value_or(false)) base.set(index);
      }
      put(folded_base_, type, std::optional<Bitset>(std::move(base)));
    }
  }

  void
  use_direct_evaluation(Types::UniqueEventTypeId event_type, const std::string& reason) {
    if (event_type < trees_.size()) trees_[event_type].reset();
    if (event_type < flat_trees_.size()) flat_trees_[event_type].reset();
    tagged_flat_trees_.erase(event_type);
    direct_event_types_[event_type] = reason;
  }

  // Backlog item 6 (SplitGranularity Predicates / Hybrid): turns one type's
  // atoms (`atoms`, `formulas`: step 2's lists) into the tests its tree is
  // refined with. A compound predicate (And/Or/Not) becomes ONE test, called
  // through its own eval() so the baseline's short-circuit runs inside it, with
  // the predicate's formula (`predicate_formulas`); a one-atom predicate stays
  // its atom. With Hybrid, a compound predicate stays split into its atoms
  // when one of them is shared with another predicate of this type, i.e. has
  // the same Z3 formula (the translator hash-conses, and merged opaque atoms
  // share one boolean), so a shared atom is still tested once per event.
  //
  // Tests come in predicate order and, inside a split predicate, in its
  // atoms' order: the discovery order the atoms had. An atom no tree
  // predicate of this type contains (its And does not admit the type) is
  // dropped: no bit depends on it.
  size_t split_units(SplitGranularity granularity,
                     const std::vector<std::pair<size_t, z3::expr>>& predicate_formulas,
                     std::vector<CEA::PhysicalPredicate*>& atoms,
                     std::vector<z3::expr>& formulas) {
    std::unordered_map<const CEA::PhysicalPredicate*, size_t> position;
    for (size_t k = 0; k < atoms.size(); k++) position.emplace(atoms[k], k);

    // Each predicate's atoms that apply to this type (positions in `atoms`),
    // and how many predicates contain each atom formula.
    std::vector<std::vector<size_t>> owned(predicate_formulas.size());
    std::unordered_map<unsigned, size_t> predicates_with_formula;
    for (size_t p = 0; p < predicate_formulas.size(); p++) {
      std::vector<CEA::PhysicalPredicate*> found;
      GetAllAtomicPhysicalPredicates(predicates_[predicate_formulas[p].first].get(),
                                     found);
      std::set<unsigned> ids;
      for (CEA::PhysicalPredicate* atom : found) {
        auto it = position.find(atom);
        if (it == position.end()) continue;  // gated off for this type (inside an Or)
        owned[p].push_back(it->second);
        ids.insert(formulas[it->second].id());
      }
      for (unsigned id : ids) predicates_with_formula[id]++;
    }

    std::vector<CEA::PhysicalPredicate*> units;
    std::vector<z3::expr> unit_formulas;
    std::set<size_t> taken;  // atom positions already made tests
    size_t compound = 0;
    for (size_t p = 0; p < predicate_formulas.size(); p++) {
      CEA::PhysicalPredicate* predicate = predicates_[predicate_formulas[p].first].get();
      bool whole = predicate->is_compound();
      if (whole && granularity == SplitGranularity::Hybrid) {
        for (size_t k : owned[p]) {
          if (predicates_with_formula[formulas[k].id()] > 1) {
            whole = false;
            break;
          }
        }
      }
      if (whole) {
        units.push_back(predicate);
        unit_formulas.push_back(predicate_formulas[p].second);
        compound++;
        continue;
      }
      for (size_t k : owned[p]) {
        if (taken.insert(k).second) {
          units.push_back(atoms[k]);
          unit_formulas.push_back(formulas[k]);
        }
      }
    }
    atoms = std::move(units);
    formulas = std::move(unit_formulas);
    return compound;
  }

  // For each atom (in `atoms`' order), the formulas of the tree predicates
  // containing it, for SkipDecidedAtoms (backlog item 36). Ownership is by atom
  // pointer, found by walking each predicate down to its atoms; a predicate
  // that has no formula for this event type (it does not admit it) is false
  // here whatever the atom says, so it is left out.
  std::vector<std::vector<z3::expr>>
  owner_formulas(const std::vector<CEA::PhysicalPredicate*>& atoms,
                 const std::vector<std::pair<size_t, z3::expr>>& predicate_formulas) const {
    std::unordered_map<const CEA::PhysicalPredicate*, std::vector<z3::expr>> by_atom;
    for (const auto& [index, formula] : predicate_formulas) {
      std::vector<CEA::PhysicalPredicate*> found;
      GetAllAtomicPhysicalPredicates(predicates_[index].get(), found);
      std::set<const CEA::PhysicalPredicate*> seen;
      for (CEA::PhysicalPredicate* atom : found) {
        if (seen.insert(atom).second) by_atom[atom].push_back(formula);
      }
    }
    std::vector<std::vector<z3::expr>> owners;
    owners.reserve(atoms.size());
    for (CEA::PhysicalPredicate* atom : atoms) {
      auto it = by_atom.find(atom);
      owners.push_back(it == by_atom.end() ? std::vector<z3::expr>{} : it->second);
    }
    return owners;
  }

  // Steps 2-6 of the build phase for one event type, with `granularity`'s
  // tests (split_granularity_, or Predicates when retrying a type over the
  // leaf cap, backlog item 65). Returns how many compound predicates the tree
  // tests whole (0 with Atoms); the caller adds it up only once the tree is
  // built, so a tree that throws counts nothing.
  size_t build_tree_for_event_type(Types::UniqueEventTypeId event_type,
                                   const std::vector<CEA::PhysicalPredicate*>& atoms,
                                   SplitGranularity granularity) {
    ZoneScopedN("MintermTree::build_type");
    for (size_t index : optimizable_indices_) {
      if (!tree_can_reproduce(predicates_[index].get(), event_type, /*gated=*/true)) {
        use_direct_evaluation(event_type, "predicate shape the tree cannot reproduce");
        return 0;
      }
    }

    std::vector<CEA::PhysicalPredicate*> selected_atoms;
    std::vector<z3::expr> selected_formulas;
    std::vector<std::pair<size_t, z3::expr>> predicate_formulas;
    {
      ZoneScopedN("MintermTree::z3_translate");
      // Step 2: the atoms that can apply to this event type, as Z3 formulas.
      for (CEA::PhysicalPredicate* atom : atoms) {
        if (!atom->admissible_event_types.contains(event_type)) continue;
        selected_atoms.push_back(atom);
        selected_formulas.push_back(translator_.translate_atom(atom, event_type));
      }

      // Which predicates can fire for this event type, as Z3 formulas. Computed
      // once here rather than once per leaf.
      for (size_t index : optimizable_indices_) {
        const CEA::PhysicalPredicate* predicate = predicates_[index].get();
        // A predicate that admits every event type (a weakly typed Or, see
        // direct_evaluation_reason) applies here too: its formula is false unless
        // one of its atoms names this event type.
        if (!predicate->admits_any_event_type
            && !predicate->admissible_event_types.contains(event_type)) {
          continue;
        }
        predicate_formulas.emplace_back(index,
                                        translator_.translate_formula(predicate,
                                                                      event_type));
      }
    }

    if (selected_atoms.empty()) {
      // Nothing to split on (should not happen for well-formed queries); stay
      // safe by evaluating this event type directly.
      if (!predicate_formulas.empty()) {
        use_direct_evaluation(event_type, "no atoms to build a tree from");
      }
      return 0;
    }

    // Step 2a (backlog item 6, SplitGranularity Predicates or Hybrid): some
    // compound predicates become tests themselves, in place of their atoms.
    // From here on "atoms" means the tree's tests, whatever they are: every
    // later step (ordering, refine, bitsets, reductions, specialization,
    // switches, layouts) only needs a PhysicalPredicate* and its formula.
    size_t compound = 0;
    if (granularity != SplitGranularity::Atoms) {
      compound = split_units(granularity,
                             predicate_formulas,
                             selected_atoms,
                             selected_formulas);
    }

    // Step 2b: optionally reorder the atoms before refining. The final leaf
    // count never depends on this order (see atom_ordering.hpp), but which
    // leaves end up siblings does, and reduce() (step 5b below) only merges
    // siblings - so a better order can leave it with more to collapse.
    // A given order (backlog items 20/57, atom_order.hpp) takes precedence:
    // it was chosen for this type from data, outside the engine.
    // (A test-only shuffle seed gives every unlisted type a random order.)
    std::optional<std::vector<size_t>> given;
    // A given order is a permutation of atoms: it applies only to an atom tree
    // (the constructor refuses it with another granularity; a type retried
    // with whole predicates over the leaf cap, item 65, goes without it).
    if (atom_order_ != nullptr && granularity == SplitGranularity::Atoms) {
      if (const std::vector<size_t>* listed = atom_order_->find(event_type)) {
        given = *listed;
      } else if (atom_order_->shuffle_seed.has_value()) {
        given = shuffled_atom_order(*atom_order_->shuffle_seed,
                                    event_type,
                                    selected_atoms.size());
      }
    }
    if (given.has_value()) {
      check_atom_permutation(*given, selected_atoms.size(), event_type);
      selected_atoms = apply_atom_order(selected_atoms, *given);
      selected_formulas = apply_atom_order(selected_formulas, *given);
    } else if (atom_ordering_ == AtomOrderingStrategy::MostSharedAttributesFirst) {
      std::vector<std::set<std::pair<Types::UniqueEventTypeId, size_t>>> keys;
      keys.reserve(selected_formulas.size());
      for (const z3::expr& formula : selected_formulas) {
        keys.push_back(translator_.attribute_keys_of(formula));
      }
      std::vector<size_t> order = order_by_shared_keys(keys);

      std::vector<CEA::PhysicalPredicate*> reordered_atoms;
      std::vector<z3::expr> reordered_formulas;
      reordered_atoms.reserve(order.size());
      reordered_formulas.reserve(order.size());
      for (size_t index : order) {
        reordered_atoms.push_back(selected_atoms[index]);
        reordered_formulas.push_back(selected_formulas[index]);
      }
      selected_atoms = std::move(reordered_atoms);
      selected_formulas = std::move(reordered_formulas);
    }

    // Record the order atoms are actually refined in, whatever the strategy,
    // for debug_atom_order() (tests only; never read at runtime).
    std::vector<std::string> atom_order;
    atom_order.reserve(selected_atoms.size());
    for (CEA::PhysicalPredicate* atom : selected_atoms)
      atom_order.push_back(atom->to_string());
    atom_order_per_type_[event_type] = std::move(atom_order);

    // Step 3: refine a tree with the atoms. With SkipDecidedAtoms (backlog
    // item 36) each atom also comes with the formulas of the predicates that
    // contain it, and is not split on where all of those are already decided.
    std::unique_ptr<MintermTreeNode<z3::expr>> tree;
    {
      ZoneScopedN("MintermTree::refine");
      std::optional<std::vector<std::vector<z3::expr>>> owners;
      if (skips_decided_atoms(short_circuit_)) {
        owners = owner_formulas(selected_atoms, predicate_formulas);
      }
      tree = buildMintermTree<z3::expr>(selected_atoms,
                                        selected_formulas,
                                        algebra_,
                                        max_leaves_per_tree_,
                                        owners.has_value() ? &*owners : nullptr);
    }

    // Step 4: per-leaf bitmask. A leaf sets bit i when its region implies
    // predicate i's formula, i.e. when (leaf AND NOT formula) is unsatisfiable.
    std::vector<MintermTreeNode<z3::expr>*> leaves;
    {
      ZoneScopedN("MintermTree::leaf_bitmasks");
      tree->collectLeaves(leaves);
      for (MintermTreeNode<z3::expr>* leaf : leaves) {
        Bitset bits(predicates_.size());
        for (const auto& [index, formula] : predicate_formulas) {
          if (!algebra_.isSat(algebra_.And(leaf->phi, algebra_.Not(formula)))) {
            bits.set(index);
          }
        }
        // Item 18: the type-only predicates' values for this type, the same
        // in every leaf (so reduce() below is unaffected).
        if (const Bitset* base = folded_base_for(event_type); base != nullptr) {
          bits |= *base;
        }
        leaf->satisfied_predicates = std::move(bits);
      }
    }

    // Step 5b: some leaves agree on every bit after all (e.g. "a AND b" with
    // a, b independent: every leaf where a is false answers "none" regardless
    // of b) - collapse those sibling pairs. Must run after the bitmasks above
    // are real (see MintermTreeNode::reduce), and strictly before the counts
    // below, which must reflect the tree as it will actually be walked.
    {
      ZoneScopedN("MintermTree::reduce");
      reduced_nodes_per_type_[event_type] = tree->reduce();
    }
    reduced_nodes_ += reduced_nodes_per_type_[event_type];

    // Step 5c (DontCareReduction, backlog item 38): remove the tests whose
    // other child gives the right answer anyway (MintermTreeNode::
    // reduce_dont_cares), then make every node's region exact again. Before the
    // atoms are numbered, specialized and flattened, so every layout and the
    // walk benchmark see the reduced tree.
    //
    // Item 68 (TreeReduction): equal subtrees are collapsed too, before the
    // don't-care reduction (whose solver checks then see a smaller tree) and
    // again after it (its removals can make two siblings equal).
    const bool equal_subtrees = reduces_equal_subtrees(tree_reduction_);
    size_t equal_removed = 0;
    if (equal_subtrees) {
      ZoneScopedN("MintermTree::reduce_equal_subtrees");
      equal_removed += tree->reduce_equal_subtrees();
    }
    if (reduces_dont_cares(short_circuit_)) {
      ZoneScopedN("MintermTree::reduce_dont_cares");
      size_t budget = kMaxDontCareChecks;
      const size_t removed = tree->reduce_dont_cares(algebra_,
                                                     predicate_formulas,
                                                     algebra_.truePredicate(),
                                                     budget);
      if (equal_subtrees) equal_removed += tree->reduce_equal_subtrees();
      tree->recompute_regions(algebra_, algebra_.truePredicate());
      dont_care_removed_per_type_[event_type] = removed;
      dont_care_removed_ += removed;
    } else if (equal_removed > 0) {
      // The leaves below a removed test have their old, narrower regions.
      tree->recompute_regions(algebra_, algebra_.truePredicate());
    }
    if (equal_subtrees) {
      equal_subtrees_removed_per_type_[event_type] = equal_removed;
      equal_subtrees_removed_ += equal_removed;
    }

    // Some of the leaves collected above may no longer exist after the
    // collapse (reduce() frees a collapsed node's children), and the vector's
    // size would undercount the reduction even where nothing was freed.
    // Recompute rather than reuse it.
    leaves.clear();
    tree->collectLeaves(leaves);

    total_leaves_ += leaves.size();
    if (leaves.size() > max_leaves_) max_leaves_ = leaves.size();

    // Walk benchmark bookkeeping (never read by the engine): number the atoms
    // in refine order and label each internal node with its atom's number.
    {
      std::unordered_map<const CEA::PhysicalPredicate*, uint32_t> ids;
      for (size_t k = 0; k < selected_atoms.size(); k++) {
        ids.emplace(selected_atoms[k], static_cast<uint32_t>(k));
      }
      assign_atom_ids(*tree, ids);
      // Item 8: from here on this type's tree calls the specialized atoms (the
      // arrays below are copied from it, so they get them too).
      if (context_.switches.specialize_weak_attributes) {
        selected_atoms = specialize_atoms(selected_atoms, event_type);
        replace_atoms(*tree, selected_atoms);
      }
      atoms_per_type_[event_type] = selected_atoms;
    }

    // Step 5c (backlog item 37, optional): give each chain of equality tests
    // on one attribute a switch. Last on the pointer tree, after the atoms
    // are the ones the walk calls: the switch reads the attribute the way
    // they do (a specialized CompareWithConstant with +weak+lit, or a strongly
    // typed one), and an atom without an equality test never joins a chain.
    if (uses_equality_switches()) {
      std::vector<size_t> lengths = attach_equality_switches(*tree,
                                                             equality_switch_min_chain_,
                                                             equality_switch_keys_);
      if (!lengths.empty()) equality_switches_per_type_[event_type] = std::move(lengths);
    }

    // Item 68: the size of the finished tree once equal subtrees are shared,
    // and with TreeReduction::Shared (branch walk) the shared copy the walk
    // uses. After the switches, which it copies too.
    if (equal_subtrees) {
      tree_internal_ += tree->internal_node_count();
      if (uses_shared_walk()) {
        auto shared = std::make_unique<SharedTree>(*tree);
        shared_internal_per_type_[event_type] = shared->internal_count();
        shared_internal_ += shared->internal_count();
        put(shared_trees_, event_type, std::move(shared));
      } else {
        const size_t shared = tree->shared_internal_count();
        shared_internal_per_type_[event_type] = shared;
        shared_internal_ += shared;
      }
    }

    // Step 6 (array layouts only): copy the finished tree into the array the
    // walk will use. Done last, so the copy is of the tree exactly as reduced.
    if (tree_layout_ == TreeLayoutStrategy::ArrayCompact) {
      put(flat_trees_, event_type, std::optional<FlatTree>(flatten_compact(*tree)));
    } else if (tree_layout_ == TreeLayoutStrategy::ArrayImplicit) {
      size_t depth = tree_depth(*tree);
      if (depth <= kMaxImplicitTreeDepth) {
        put(flat_trees_,
            event_type,
            std::optional<FlatTree>(flatten_implicit(*tree, depth)));
      } else {
        implicit_fallbacks_[event_type] = depth;
        put(flat_trees_, event_type, std::optional<FlatTree>(flatten_compact(*tree)));
      }
    }
    if (const FlatTree* flat = flat_for(event_type); flat != nullptr) {
      tagged_flat_trees_.emplace(event_type, tag_atoms(*flat, selected_atoms));
    }
    put(trees_, event_type, std::move(tree));
    return compound;
  }
};

}  // namespace CORE::Internal::Optimizations::MintermTree
