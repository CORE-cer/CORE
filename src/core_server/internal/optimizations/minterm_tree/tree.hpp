#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/optimizations/minterm_tree/boolean_algebra.hpp"
#include "core_server/internal/optimizations/minterm_tree/equality_switch.hpp"
#include "shared/datatypes/bitset.hpp"

namespace CORE::Internal::Optimizations::MintermTree {

// Unique table of the equal-subtree reduction and the shared walk (backlog
// item 68, TreeReduction). Numbers every distinct subtree: a leaf by its
// bitset, an internal node by its atom, its two children's numbers and
// whether it carries an equality switch. Two subtrees get the same number
// exactly when they test the same atoms in the same shape and end in the same
// answers, so they send every event to the same answer. This is the "unique
// table" of a reduced OBDD (Bryant 1986), for a diagram whose terminals are
// bitsets. Atoms are compared by pointer: within one event type's tree an
// atom is one object (specialized copies too), so this is exact.
class SubtreeTable {
 public:
  uint32_t leaf(const Bitset& bits) { return intern(leaves_, bits); }

  uint32_t node(const CEA::PhysicalPredicate* atom,
                uint32_t on_true,
                uint32_t on_false,
                bool has_switch = false) {
    return intern(nodes_, std::make_tuple(atom, on_true, on_false, has_switch));
  }

  // Distinct subtrees seen: all of them, internal ones, leaves.
  size_t size() const { return next_; }

  size_t internal_count() const { return nodes_.size(); }

  size_t leaf_count() const { return leaves_.size(); }

 private:
  // The key's number, a new one (numbers are handed out 0, 1, 2, ... in the
  // order subtrees are first seen) if the key is new.
  template <typename Map, typename Key>
  uint32_t intern(Map& map, Key&& key) {
    auto [entry, inserted] = map.try_emplace(std::forward<Key>(key), next_);
    if (inserted) next_++;
    return entry->second;
  }

  std::map<Bitset, uint32_t> leaves_;
  std::map<std::tuple<const CEA::PhysicalPredicate*, uint32_t, uint32_t, bool>, uint32_t>
    nodes_;
  uint32_t next_ = 0;
};

// One node of a minterm tree.
//
// A minterm is one satisfiable "region" of the event space that is defined by
// deciding, for every atom seen so far, whether it is true or false. The root
// is the whole space (`true`); every time an atom splits a region in two
// (atom true / atom false) the node gets two children. Regions that no event
// can be in (e.g. `x > 100` together with `NOT x > 50`) are never created, so
// correlated atoms produce far fewer leaves than the naive 2^n combinations.
//
// Ported from the standalone SFA prototype, extended with what is needed to
// use the tree while evaluating events:
//   - split_atom:           the real PhysicalPredicate to evaluate at this node
//                           to pick the left (true) or right (false) child.
//   - satisfied_predicates: at a leaf, the precomputed bitmask of which of the
//                           query's original predicates hold in that region.
template <typename Predicate>
class MintermTreeNode {
 public:
  Predicate phi;                                 // Formula describing this node's region.
  CEA::PhysicalPredicate* split_atom = nullptr;  // Set on internal nodes only.
  Bitset satisfied_predicates;                   // Meaningful on leaves only.
  std::unique_ptr<MintermTreeNode<Predicate>> left;   // Region where the atom is true.
  std::unique_ptr<MintermTreeNode<Predicate>> right;  // Region where it is false.
  // Internal nodes, optional (backlog item 37): set on the first node of a
  // chain of equality tests on one attribute, the table that replaces the
  // whole chain in the branch walk (see equality_switch.hpp). The node keeps
  // its atom and children; nothing but that walk reads this. Placed after
  // the walked fields so their offsets do not change.
  std::unique_ptr<EqualitySwitch<MintermTreeNode<Predicate>>> eq_switch;
  // Internal nodes: a small number for split_atom, set after the tree is
  // built. Only the walk benchmark reads it (MintermTreeEvaluator's
  // debug_walk_with_masks); kept last so the walked fields keep their offsets.
  uint32_t atom_id = 0;
  // Internal nodes: the formula of split_atom (what refine() split on). Only
  // the optional don't-care reduction (reduce_dont_cares, backlog item 38)
  // reads it, to rebuild regions after nodes are removed; never read while
  // events are evaluated. Last, for the same reason as atom_id.
  std::optional<Predicate> split_formula;

  explicit MintermTreeNode(Predicate p) : phi(std::move(p)) {}

  bool isLeaf() const { return left == nullptr && right == nullptr; }

  // The formula an internal node splits on. Every internal node has one
  // (refine() sets it with split_atom, reduce() clears both together), so the
  // checked access only turns a broken invariant into an exception instead of
  // undefined behaviour; it is read only by the don't-care reduction, never
  // while events are evaluated.
  // (clang-tidy's unchecked-optional-access also flags .value(), so the check
  // is spelled out.)
  const Predicate& split() const {
    if (!split_formula.has_value()) {
      throw std::logic_error("internal node without a split formula");
    }
    return *split_formula;
  }

  // Refines this subtree with one more atom (`atom`, whose formula is `psi`).
  // A region is split only if BOTH "psi holds" and "psi does not hold" are
  // satisfiable inside it; otherwise psi is already decided there and nothing
  // changes (this is the pruning that makes correlated atoms cheap).
  // Returns how many leaves were split, so callers can track the tree size.
  //
  // `owners` (optional; ShortCircuitStrategy::SkipDecidedAtoms, backlog item
  // 36): the formulas of the predicates that contain `atom`. A leaf whose
  // region already decides every one of them (each is true everywhere in it,
  // or false everywhere) is not split: whatever the atom says there, no
  // predicate's answer changes, so testing it would be wasted. Checked at leaves
  // only, since a region deep in the tree is more decided than its ancestors.
  // Every predicate still has one value on every leaf (the predicates of a
  // skipped atom are decided there already, the others do not contain it), so
  // the leaves' bitsets are computed exactly as before.
  size_t refine(CEA::PhysicalPredicate* atom,
                const Predicate& psi,
                const BooleanAlgebra<Predicate>& algebra,
                const std::vector<Predicate>* owners = nullptr) {
    Predicate phi_and_psi = algebra.And(phi, psi);
    Predicate phi_and_not_psi = algebra.And(phi, algebra.Not(psi));

    // If psi does not split this region it cannot split any sub-region either.
    if (!(algebra.isSat(phi_and_psi) && algebra.isSat(phi_and_not_psi))) {
      return 0;
    }

    if (isLeaf()) {
      if (owners != nullptr && all_decided(*owners, algebra)) return 0;
      split_atom = atom;
      split_formula = psi;
      left = std::make_unique<MintermTreeNode<Predicate>>(std::move(phi_and_psi));
      right = std::make_unique<MintermTreeNode<Predicate>>(std::move(phi_and_not_psi));
      return 1;
    }
    return left->refine(atom, psi, algebra, owners)
           + right->refine(atom, psi, algebra, owners);
  }

  // Collapses this subtree wherever a split turned out to teach nothing: after
  // recursing into both children (so each is already reduced as far as it can
  // go), if both are leaves with the SAME satisfied_predicates, every event in
  // this region gets the same answer whichever way split_atom would have sent
  // it, so this node becomes that leaf instead. phi is left untouched (it
  // already describes this wider region correctly; refine() never rewrites a
  // node's own phi when it splits, only its new children's).
  //
  // One post-order pass is enough for cascades: if left/right are themselves
  // internal nodes that fully collapse down to equal-bitset leaves, this call
  // already sees the reduced result when it compares them, so this node
  // collapses too, in the same call.
  //
  // Must run only after every leaf's satisfied_predicates has been computed
  // (see MintermTreeEvaluator::build_tree_for_event_type) - on a freshly built
  // tree every leaf's bitset is still the same default-constructed one, and
  // reduce() would collapse everything meaninglessly. Needs no
  // BooleanAlgebra<Predicate>: only Bitset equality, so it does not depend on
  // which algebra built the tree, or on the order atoms were refined in (a
  // future atom-reordering pass changes buildMintermTree's input; reduce()
  // runs after, on whatever tree results, unaffected).
  //
  // This only merges a node's two immediate children into itself (a "sibling"
  // collapse), not any two same-bitset leaves anywhere in the tree: two leaves
  // that agree on every bit but are not siblings are left alone, since sharing
  // those would mean turning the tree into a DAG (see the guide's backlog).
  //
  // Returns how many internal nodes were collapsed, mirroring what refine()
  // reports about growing the tree.
  size_t reduce() {
    if (isLeaf()) return 0;
    size_t collapsed = left->reduce() + right->reduce();
    if (left->isLeaf() && right->isLeaf()
        && left->satisfied_predicates == right->satisfied_predicates) {
      satisfied_predicates = left->satisfied_predicates;
      left.reset();
      right.reset();
      split_atom = nullptr;
      split_formula.reset();
      eq_switch.reset();  // a leaf has no chain (switches are attached later anyway)
      collapsed++;
    }
    return collapsed;
  }

  // ---- Don't-care reduction (ShortCircuitStrategy::DontCareReduction) -----
  //
  // reduce() removes a test whose two children are the same leaf. This removes
  // a test whose children DIFFER, when one of them still gives the right answer
  // for every event that reaches the test: OBDD reduction "with don't-cares"
  // (backlog item 38). Z3 has pruned the regions no event can be in, so a
  // child can be right for the other child's events too.
  //
  // Example (taxis q1, predicates `pickup = A AND dropoff = B`): under
  // "pickup != East Harlem North", the test "dropoff = Midwood?" has a leaf
  // (none) on its true side and the rest of the tree on its false side. A trip
  // with dropoff Midwood that walks the false side instead also ends in a leaf
  // that says (none), since it cannot have the other predicates' dropoffs. So
  // the test goes, and the typical trip tests one atom fewer.
  //
  // Unlike reduce(), this can make SOME paths longer: the events that went to
  // the removed child now walk the kept one (the Midwood trips above walk the
  // remaining pickup tests). The typical path gets shorter when those events
  // are rare.
  //
  // Must run after every leaf's satisfied_predicates is final (after reduce()).
  // `formulas` are the predicates the leaves' bits stand for, as (bit index,
  // formula); `region` is the region reaching this node (the root's: true).
  // Post-order: a node is examined after its children are reduced, while its
  // own region is still exact (its ancestors are untouched). Each candidate is
  // checked with the solver (one check per reachable leaf, plus one per node to
  // skip unreachable branches); `budget` is how many checks may still be spent.
  // Once it runs out nothing more is removed, and every removal already made
  // was checked, so the tree stays exact. An undecidable check (trySat) keeps
  // the node. Returns how many tests were removed. Leaves the phi of nodes
  // below a removal stale: call recompute_regions afterwards.
  size_t reduce_dont_cares(const BooleanAlgebra<Predicate>& algebra,
                           const std::vector<std::pair<size_t, Predicate>>& formulas,
                           const Predicate& region,
                           size_t& budget) {
    if (isLeaf()) return 0;
    const Predicate true_side = algebra.And(region, split());
    const Predicate false_side = algebra.And(region, algebra.Not(split()));
    size_t removed = left->reduce_dont_cares(algebra, formulas, true_side, budget)
                     + right->reduce_dont_cares(algebra, formulas, false_side, budget);

    // Keep the false child if it is right for the events of the true side,
    // or the true child if it is right for those of the false side.
    const bool keep_right = right->exact_for(algebra, formulas, true_side, budget);
    const bool keep_left = left->exact_for(algebra, formulas, false_side, budget);
    if (!keep_right && !keep_left) return removed;
    // Both work: keep the smaller one (fewer tests below it).
    const bool use_right = keep_right
                           && (!keep_left
                               || right->internal_node_count()
                                    <= left->internal_node_count());
    take_place_of(use_right ? std::move(right) : std::move(left));
    return removed + 1;
  }

  // ---- Equal-subtree reduction (TreeReduction::EqualSubtrees, item 68) ----
  //
  // reduce() collapses a node whose two children are the same LEAF. This
  // collapses a node whose two children are the same SUBTREE (same atoms in
  // the same shape, same leaves, see SubtreeTable): whichever way the atom
  // sends an event, the walk below makes the same tests and reaches the same
  // answer, so the test can go. This is OBDD rule R2 at every level, and with
  // the unique table it is applied bottom-up to a fixpoint in one pass: a
  // node's children are reduced, and numbered, before the node is compared.
  //
  // Example: predicates p0 = c AND a, p1 = b, refined in the order c, a, b.
  // Under c = false, `a` still splits (refine() does not know p0 is decided
  // there), and both of its sides then test `b` with the same leaves; reduce()
  // sees two internal children and stops, this pass removes the `a` test.
  //
  // Exact and solver-free: no bitset changes and no path gets longer (an
  // event skips the removed test and walks the same tests below it). Needs the
  // final leaf bitsets (after reduce()). Must run before equality switches are
  // attached (a switch on an ancestor can point into a subtree removed here);
  // throws std::logic_error if one is found. Leaves the phi of nodes below a
  // removal stale: call recompute_regions afterwards. Returns how many
  // internal nodes the tree lost.
  size_t reduce_equal_subtrees() {
    const size_t before = internal_node_count();
    SubtreeTable table;
    collapse_equal_subtrees(table);
    return before - internal_node_count();
  }

  // Internal nodes left if equal subtrees were also shared (OBDD rule R1):
  // the number of distinct internal subtrees of this tree, switches counted
  // as part of a node's identity. With reduce_equal_subtrees() run first, this
  // is the size of the reduced diagram for this tree's function and atom
  // order, the unique smallest one (Bryant 1986). The tree is not changed.
  size_t shared_internal_count() const {
    SubtreeTable table;
    number_subtrees(table);
    return table.internal_count();
  }

  // This subtree's number in `table` (registering it and everything below
  // it), without changing anything.
  uint32_t number_subtrees(SubtreeTable& table) const {
    if (isLeaf()) return table.leaf(satisfied_predicates);
    const uint32_t on_true = left->number_subtrees(table);
    const uint32_t on_false = right->number_subtrees(table);
    return table.node(split_atom, on_true, on_false, eq_switch != nullptr);
  }

  // Post-order step of reduce_equal_subtrees: reduces both children, then
  // takes the true child's place if both got the same number. Returns this
  // subtree's number after the reduction.
  uint32_t collapse_equal_subtrees(SubtreeTable& table) {
    if (isLeaf()) return table.leaf(satisfied_predicates);
    if (eq_switch != nullptr) {
      throw std::logic_error(
        "reduce_equal_subtrees runs before equality switches are attached");
    }
    const uint32_t on_true = left->collapse_equal_subtrees(table);
    const uint32_t on_false = right->collapse_equal_subtrees(table);
    if (on_true == on_false) {
      take_place_of(std::move(left));
      return on_true;
    }
    return table.node(split_atom, on_true, on_false);
  }

  // Sets every node's phi to the region that actually reaches it, from the
  // root (`region`, i.e. true) down. After reduce_dont_cares the leaves are
  // then an exact partition of the space again, as they are after refine().
  void
  recompute_regions(const BooleanAlgebra<Predicate>& algebra, const Predicate& region) {
    phi = region;
    if (isLeaf()) return;
    left->recompute_regions(algebra, algebra.And(region, split()));
    right->recompute_regions(algebra, algebra.And(region, algebra.Not(split())));
  }

  size_t internal_node_count() const {
    if (isLeaf()) return 0;
    return 1 + left->internal_node_count() + right->internal_node_count();
  }

  // Makes this node a copy of `kept` (one of its own children, already moved
  // out), dropping the other child: the node takes its child's place in the
  // tree while keeping its own region (phi), which is exact for it. Used by
  // the reductions that remove a test (reduce_dont_cares and
  // reduce_equal_subtrees).
  void take_place_of(std::unique_ptr<MintermTreeNode<Predicate>> kept) {
    left.reset();
    right.reset();
    split_atom = kept->split_atom;
    split_formula = std::move(kept->split_formula);
    satisfied_predicates = std::move(kept->satisfied_predicates);
    atom_id = kept->atom_id;
    // A switch on the kept child points into its own subtree, which moves
    // here unchanged (switches are attached after these passes anyway).
    eq_switch = std::move(kept->eq_switch);
    left = std::move(kept->left);
    right = std::move(kept->right);
  }

  void collectLeaves(std::vector<MintermTreeNode<Predicate>*>& leaves) {
    if (isLeaf()) {
      leaves.push_back(this);
    } else {
      if (left) left->collectLeaves(leaves);
      if (right) right->collectLeaves(leaves);
    }
  }

  // Same as above for a tree that is only read.
  void collectLeaves(std::vector<const MintermTreeNode<Predicate>*>& leaves) const {
    if (isLeaf()) {
      leaves.push_back(this);
    } else {
      if (left) left->collectLeaves(leaves);
      if (right) right->collectLeaves(leaves);
    }
  }

  // How to turn the parts of a tree into text. The tree itself only knows
  // formulas and atom pointers, so whoever prints it says what they look like.
  struct Printer {
    // The text of the condition tested at an internal node (required).
    std::function<std::string(const CEA::PhysicalPredicate*)> atom_label;
    // The text describing a leaf's region (optional: leave empty to omit it).
    std::function<std::string(const Predicate&)> region_label;
    // The text saying what a leaf means, e.g. which predicates it sets (required).
    std::function<std::string(const MintermTreeNode<Predicate>&)> leaf_label;
  };

  // Prints the tree in an orderly way, depth-first with the "atom true" branch
  // first (the same order as collectLeaves, so leaf numbers match it):
  //
  //   x > 100 ?
  //   +-- true:  leaf #0 -> p0 p1
  //   `-- false: x > 50 ?
  //       +-- true:  leaf #1 -> p1
  //       `-- false: leaf #2 -> (none)
  //
  // Every line starts with `indent`.
  void
  print(std::ostream& out, const Printer& printer, const std::string& indent = "") const {
    size_t next_leaf = 0;
    if (isLeaf()) {
      out << indent << leaf_text(printer, next_leaf) << "\n";
      return;
    }
    out << indent << printer.atom_label(split_atom) << " ?\n";
    print_branches(out, printer, indent, next_leaf);
  }

  // Level-by-level dump, for debugging.
  std::string
  to_string(std::function<std::string(const Predicate&)> predicate_to_string) const {
    std::ostringstream oss;
    std::queue<const MintermTreeNode<Predicate>*> q;
    q.push(this);

    int level = 0;
    while (!q.empty()) {
      size_t level_size = q.size();
      oss << "--- Level " << level++ << " ---\n";

      for (size_t i = 0; i < level_size; ++i) {
        const auto* current = q.front();
        q.pop();

        if (current->isLeaf()) {
          oss << "  [LEAF] " << predicate_to_string(current->phi) << "\n";
        } else {
          oss << "  [NODE] " << predicate_to_string(current->phi) << "\n";
          if (current->left) q.push(current->left.get());
          if (current->right) q.push(current->right.get());
        }
      }
    }
    return oss.str();
  }

 private:
  // True if every formula in `owners` has one value throughout this node's
  // region (refine's skip rule). An undecidable check counts as "not decided",
  // so the atom is split on as without the rule.
  bool all_decided(const std::vector<Predicate>& owners,
                   const BooleanAlgebra<Predicate>& algebra) const {
    if (owners.empty()) return false;
    for (const Predicate& owner : owners) {
      std::optional<bool> can_hold = algebra.trySat(algebra.And(phi, owner));
      if (!can_hold.has_value()) return false;
      if (!*can_hold) continue;  // false everywhere here
      std::optional<bool> can_fail = algebra.trySat(algebra.And(phi, algebra.Not(owner)));
      if (!can_fail.has_value() || *can_fail) return false;  // undecided (or unknown)
    }
    return true;
  }

  // True if every event of `region` that walks this subtree ends in a leaf
  // whose bits are right for it: for each leaf, the part of `region` that
  // reaches it must make each formula exactly what the leaf says (bit set:
  // the formula holds; bit clear: it does not). Spends `budget` per check;
  // false once it is spent or a check is undecidable (the caller then keeps
  // the node).
  bool exact_for(const BooleanAlgebra<Predicate>& algebra,
                 const std::vector<std::pair<size_t, Predicate>>& formulas,
                 const Predicate& region,
                 size_t& budget) const {
    if (budget == 0) return false;
    budget--;
    std::optional<bool> reachable = algebra.trySat(region);
    if (!reachable.has_value()) return false;
    if (!*reachable) return true;  // no event of `region` gets here
    if (!isLeaf()) {
      return left->exact_for(algebra, formulas, algebra.And(region, split()), budget)
             && right->exact_for(algebra,
                                 formulas,
                                 algebra.And(region, algebra.Not(split())),
                                 budget);
    }
    // What the leaf claims, as one formula: the conjunction over every
    // predicate of "it holds" (bit set) or "it does not" (bit clear).
    Predicate claim = algebra.truePredicate();
    for (const auto& [index, formula] : formulas) {
      const bool set = index < satisfied_predicates.size()
                       && satisfied_predicates.test(index);
      claim = algebra.And(claim, set ? formula : algebra.Not(formula));
    }
    if (budget == 0) return false;
    budget--;
    // Right iff no event of the region contradicts the claim.
    std::optional<bool> contradicted = algebra.trySat(
      algebra.And(region, algebra.Not(claim)));
    return contradicted.has_value() && !*contradicted;
  }

  std::string leaf_text(const Printer& printer, size_t& next_leaf) const {
    std::string text = "leaf #" + std::to_string(next_leaf++) + " -> "
                       + printer.leaf_label(*this);
    if (printer.region_label) {
      std::string region = printer.region_label(phi);
      if (!region.empty()) text += "   region: " + region;
    }
    return text;
  }

  // The two branches of an internal node, each starting a line under `prefix`.
  void print_branches(std::ostream& out,
                      const Printer& printer,
                      const std::string& prefix,
                      size_t& next_leaf) const {
    left->print_branch(out, printer, prefix, "+-- true:  ", "|   ", next_leaf);
    right->print_branch(out, printer, prefix, "`-- false: ", "    ", next_leaf);
  }

  // One branch: `connector` and then this node, whose own branches (if it is an
  // internal node) are indented by `continuation`.
  void print_branch(std::ostream& out,
                    const Printer& printer,
                    const std::string& prefix,
                    const std::string& connector,
                    const std::string& continuation,
                    size_t& next_leaf) const {
    out << prefix << connector;
    if (isLeaf()) {
      out << leaf_text(printer, next_leaf) << "\n";
      return;
    }
    out << printer.atom_label(split_atom) << " ?\n";
    print_branches(out, printer, prefix + continuation, next_leaf);
  }
};

}  // namespace CORE::Internal::Optimizations::MintermTree
