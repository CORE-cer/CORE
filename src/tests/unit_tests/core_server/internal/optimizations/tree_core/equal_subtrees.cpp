// Tests for the full OBDD reduction of a minterm tree (backlog item 68):
// MintermTreeNode::reduce_equal_subtrees (OBDD rule R2 at every level: a test
// whose two children are equal subtrees goes) and SharedTree (rule R1: equal
// subtrees stored once, the walk's copy with TreeReduction::Shared). Both run
// on the toy WorldAlgebra (no Z3), so every answer and every path is
// brute-forced over the 64 worlds. The same properties on real CEQL trees are
// checked in minterm_tree/minterm_tree_structure.cpp and the fuzz test.

#include <algorithm>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <random>
#include <type_traits>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/physical_predicate/compare_with_constant.hpp"
#include "core_server/internal/evaluation/physical_predicate/comparison_type.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/optimizations/minterm_tree/minterm_generator.hpp"
#include "core_server/internal/optimizations/minterm_tree/shared_tree.hpp"
#include "core_server/internal/optimizations/minterm_tree/tree.hpp"
#include "shared/datatypes/bitset.hpp"
#include "toy_algebra.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore {

namespace {

using Node = MintermTreeNode<uint64_t>;

constexpr size_t kNoCap = size_t{1} << 30;

// Distinct PhysicalPredicate objects used only as labels: atom i of the tree
// stands for formulas[i] of the toy algebra (index_of maps it back).
class Labels {
 public:
  std::vector<std::unique_ptr<CEA::PhysicalPredicate>> owned;
  std::vector<CEA::PhysicalPredicate*> atoms;
  std::map<const CEA::PhysicalPredicate*, size_t> index_of;

  explicit Labels(size_t count) {
    for (size_t i = 0; i < count; i++) {
      owned.push_back(
        std::make_unique<CEA::CompareWithConstant<CEA::ComparisonType::GREATER, int64_t>>(
          0, 0, static_cast<int64_t>(i)));
      atoms.push_back(owned.back().get());
      index_of[atoms.back()] = i;
    }
  }
};

// Builds the tree for `atom_formulas` (refined in that order), gives each leaf
// its bitset (bit i iff the leaf's region implies predicate i) and runs
// reduce(), as MintermTreeEvaluator does before any other pass.
std::unique_ptr<Node> built_and_reduced(const Labels& labels,
                                        const std::vector<uint64_t>& atom_formulas,
                                        const std::vector<uint64_t>& predicates) {
  WorldAlgebra algebra;
  auto tree = buildMintermTree<uint64_t>(labels.atoms, atom_formulas, algebra, kNoCap);
  std::vector<Node*> leaves;
  tree->collectLeaves(leaves);
  for (Node* leaf : leaves) {
    Bitset bits(predicates.size());
    for (size_t i = 0; i < predicates.size(); i++) {
      if (!algebra.isSat(algebra.And(leaf->phi, algebra.Not(predicates[i])))) bits.set(i);
    }
    leaf->satisfied_predicates = std::move(bits);
  }
  tree->reduce();
  return tree;
}

// The leaf a world reaches and how many tests it took, on the tree or on a
// shared diagram (both have split_atom, left, right; children differ in type).
struct Walk {
  Bitset answer;
  size_t tests = 0;
};

template <typename NodeT>
Walk walk(const NodeT* node,
          uint64_t world,
          const Labels& labels,
          const std::vector<uint64_t>& atom_formulas) {
  Walk out;
  while (!node->isLeaf()) {
    out.tests++;
    const bool outcome = WorldAlgebra::contains(
      atom_formulas[labels.index_of.at(node->split_atom)], world);
    if constexpr (std::is_same_v<NodeT, SharedNode>) {
      node = outcome ? node->left : node->right;
    } else {
      node = outcome ? node->left.get() : node->right.get();
    }
  }
  out.answer = node->satisfied_predicates;
  return out;
}

// No internal node of the tree has two equal children (SubtreeTable numbers).
bool has_equal_children(const Node& node, SubtreeTable& table) {
  if (node.isLeaf()) return false;
  if (node.left->number_subtrees(table) == node.right->number_subtrees(table))
    return true;
  return has_equal_children(*node.left, table) || has_equal_children(*node.right, table);
}

// Every leaf's phi is exactly the set of worlds whose walk reaches it.
void require_exact_regions(const Node& root,
                           const Labels& labels,
                           const std::vector<uint64_t>& atom_formulas) {
  std::map<const Node*, uint64_t> reached;
  for (uint64_t world = 0; world < WorldAlgebra::kWorlds; world++) {
    const Node* node = &root;
    while (!node->isLeaf()) {
      node = WorldAlgebra::contains(atom_formulas[labels.index_of.at(node->split_atom)],
                                    world)
               ? node->left.get()
               : node->right.get();
    }
    reached[node] |= uint64_t{1} << world;
  }
  std::vector<const Node*> leaves;
  root.collectLeaves(leaves);
  for (const Node* leaf : leaves) {
    const auto found = reached.find(leaf);
    REQUIRE((found == reached.end() ? 0 : found->second) == leaf->phi);
  }
}

}  // namespace

TEST_CASE("A test whose two sides are the same subtree is removed",
          "[MintermTreeCore][Optimizations][FullReduction]") {
  // p0 = c AND a, p1 = b, refined in the order c, a, b. Under c = false, `a`
  // still splits (refine() does not know p0 is decided there) and both of its
  // sides test b with the same leaves: b ? {p1} : {}. reduce() sees two
  // internal children and keeps it; reduce_equal_subtrees removes `a` and one
  // copy of the b test.
  WorldAlgebra algebra;
  const uint64_t c = WorldAlgebra::variable(0);
  const uint64_t a = WorldAlgebra::variable(1);
  const uint64_t b = WorldAlgebra::variable(2);
  const std::vector<uint64_t> atoms{c, a, b};
  Labels labels(atoms.size());
  auto tree = built_and_reduced(labels, atoms, {algebra.And(c, a), b});
  REQUIRE(tree->internal_node_count() == 7);
  REQUIRE(tree->shared_internal_count() == 5);  // R1 alone: the two b tests under !c

  std::vector<Walk> before;
  for (uint64_t world = 0; world < WorldAlgebra::kWorlds; world++) {
    before.push_back(walk(tree.get(), world, labels, atoms));
  }

  REQUIRE(tree->reduce_equal_subtrees() == 2);
  REQUIRE(tree->internal_node_count() == 5);
  // R1 + R2: c, a (under c) and two different b tests: b ? {p0,p1} : {p0} and
  // b ? {p1} : {}, the latter shared by c & !a and by !c.
  REQUIRE(tree->shared_internal_count() == 4);

  for (uint64_t world = 0; world < WorldAlgebra::kWorlds; world++) {
    const Walk after = walk(tree.get(), world, labels, atoms);
    INFO("world " << world);
    REQUIRE(after.answer == before[world].answer);
    // c = false: 3 tests before (c, a, b), 2 after (c, b); unchanged otherwise.
    const bool c_false = !WorldAlgebra::contains(c, world);
    REQUIRE(after.tests == before[world].tests - (c_false ? 1 : 0));
  }

  // Idempotent: nothing is left to remove.
  REQUIRE(tree->reduce_equal_subtrees() == 0);

  // The leaves' regions are exact again once recomputed.
  tree->recompute_regions(algebra, algebra.truePredicate());
  require_exact_regions(*tree, labels, atoms);
}

TEST_CASE("Children testing different atoms are not equal subtrees",
          "[MintermTreeCore][Optimizations][FullReduction]") {
  // Hand-built: x0 ? (x1 ? {p0} : {}) : (x2 ? {p0} : {}). Same leaves, same
  // shape, different atoms: an event can answer differently on each side, so
  // nothing goes. With x1 on both sides it does.
  Labels labels(3);
  auto leaf = [](bool p0) {
    auto node = std::make_unique<Node>(~uint64_t{0});
    node->satisfied_predicates = Bitset(1);
    if (p0) node->satisfied_predicates.set(0);
    return node;
  };
  auto test = [&](size_t atom, std::unique_ptr<Node> yes, std::unique_ptr<Node> no) {
    auto node = std::make_unique<Node>(~uint64_t{0});
    node->split_atom = labels.atoms[atom];
    node->split_formula = WorldAlgebra::variable(static_cast<int>(atom));
    node->left = std::move(yes);
    node->right = std::move(no);
    return node;
  };

  auto different = test(0,
                        test(1, leaf(true), leaf(false)),
                        test(2, leaf(true), leaf(false)));
  REQUIRE(different->reduce_equal_subtrees() == 0);
  REQUIRE(different->internal_node_count() == 3);

  auto same = test(0, test(1, leaf(true), leaf(false)), test(1, leaf(true), leaf(false)));
  REQUIRE(same->reduce_equal_subtrees() == 2);
  REQUIRE(same->internal_node_count() == 1);
  REQUIRE(same->split_atom == labels.atoms[1]);

  // Same atoms, different leaves: not equal either.
  auto leaves_differ = test(0,
                            test(1, leaf(true), leaf(false)),
                            test(1, leaf(false), leaf(true)));
  REQUIRE(leaves_differ->reduce_equal_subtrees() == 0);
}

TEST_CASE("A removal can make the node above it removable (cascade)",
          "[MintermTreeCore][Optimizations][FullReduction]") {
  // p0 = b, atoms refined in the order a, c, b, with a and c irrelevant to p0:
  // the tree is a ? (c ? B : B) : (c ? B : B) with B = b ? {p0} : {}. The c
  // tests go first, which leaves a ? B : B, so a goes too: one test remains.
  WorldAlgebra algebra;
  const uint64_t a = WorldAlgebra::variable(0);
  const uint64_t c = WorldAlgebra::variable(1);
  const uint64_t b = WorldAlgebra::variable(2);
  const std::vector<uint64_t> atoms{a, c, b};
  Labels labels(atoms.size());
  auto tree = built_and_reduced(labels, atoms, {b});
  REQUIRE(tree->internal_node_count() == 7);
  REQUIRE(tree->reduce_equal_subtrees() == 6);
  REQUIRE(tree->internal_node_count() == 1);
  REQUIRE(tree->split_atom == labels.atoms[2]);
}

TEST_CASE(
  "Equal-subtree reduction and the shared diagram never change an answer "
  "(brute force)",
  "[MintermTreeCore][Optimizations][FullReduction]") {
  // Random predicates made of the six variables (ANDs and ORs of two or three
  // literals, so trees have repeated structure), atoms in a random order. For
  // every world: the answer is unchanged, the path never gets longer, the
  // reduced tree has no test with equal children, its regions are exact once
  // recomputed, and the shared diagram walks exactly like the reduced tree.
  WorldAlgebra algebra;
  size_t removed_in_all = 0;
  size_t shared_saved_in_all = 0;
  for (uint64_t seed = 0; seed < 200; seed++) {
    std::mt19937_64 rng(seed);
    auto literal = [&]() {
      const uint64_t variable = WorldAlgebra::variable(static_cast<int>(rng() % 6));
      return rng() % 2 == 0 ? variable : algebra.Not(variable);
    };
    std::vector<uint64_t> predicates;
    const size_t predicate_count = 1 + rng() % 4;
    for (size_t p = 0; p < predicate_count; p++) {
      uint64_t formula = literal();
      const size_t terms = 1 + rng() % 2;
      for (size_t t = 0; t < terms; t++) {
        formula = rng() % 2 == 0 ? algebra.And(formula, literal())
                                 : algebra.Or(formula, literal());
      }
      predicates.push_back(formula);
    }
    std::vector<uint64_t> atoms = WorldAlgebra::independent_variables(6);
    std::shuffle(atoms.begin(), atoms.end(), rng);
    Labels labels(atoms.size());
    auto tree = built_and_reduced(labels, atoms, predicates);

    std::vector<Walk> before;
    for (uint64_t world = 0; world < WorldAlgebra::kWorlds; world++) {
      before.push_back(walk(tree.get(), world, labels, atoms));
    }
    const size_t internal_before = tree->internal_node_count();
    const size_t removed = tree->reduce_equal_subtrees();
    REQUIRE(tree->internal_node_count() == internal_before - removed);
    removed_in_all += removed;

    const SharedTree shared(*tree);
    REQUIRE(shared.internal_count() == tree->shared_internal_count());
    REQUIRE(shared.internal_count() <= tree->internal_node_count());
    shared_saved_in_all += tree->internal_node_count() - shared.internal_count();

    INFO("seed " << seed);
    for (uint64_t world = 0; world < WorldAlgebra::kWorlds; world++) {
      INFO("world " << world);
      const Walk after = walk(tree.get(), world, labels, atoms);
      REQUIRE(after.answer == before[world].answer);
      REQUIRE(after.tests <= before[world].tests);
      const Walk on_shared = walk(shared.root(), world, labels, atoms);
      REQUIRE(on_shared.answer == after.answer);
      REQUIRE(on_shared.tests == after.tests);
    }
    SubtreeTable table;
    REQUIRE(!has_equal_children(*tree,
                                table));  // not REQUIRE_FALSE: see minterm_tree_layout.cpp
    REQUIRE(tree->reduce_equal_subtrees() == 0);
    tree->recompute_regions(algebra, algebra.truePredicate());
    require_exact_regions(*tree, labels, atoms);
  }
  // The random shapes do exercise both rules.
  REQUIRE(removed_in_all > 0);
  REQUIRE(shared_saved_in_all > 0);
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore
