#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/optimizations/minterm_tree/equality_switch.hpp"
#include "core_server/internal/optimizations/minterm_tree/tree.hpp"
#include "shared/datatypes/bitset.hpp"

namespace CORE::Internal::Optimizations::MintermTree {

// One node of a SharedTree. Only what the walk reads: the atom, the two
// children and the optional equality switch, then the leaf's answer. Children
// are plain pointers into the SharedTree's own vector, so two parents can
// point to one child.
struct SharedNode {
  CEA::PhysicalPredicate* split_atom = nullptr;           // internal nodes only
  SharedNode* left = nullptr;                             // atom true
  SharedNode* right = nullptr;                            // atom false
  std::unique_ptr<EqualitySwitch<SharedNode>> eq_switch;  // as on the tree
  Bitset satisfied_predicates;                            // leaves only
  // The walk benchmark's atom number (MintermTreeNode::atom_id).
  uint32_t atom_id = 0;

  bool isLeaf() const { return left == nullptr; }
};

// A finished minterm tree with its equal subtrees stored once (backlog item 68
// step 3, TreeReduction::Shared): OBDD rule R1, the tree turned into a
// directed acyclic graph. Built from the tree after every pass (reductions,
// specialized atoms, equality switches), it has one node per distinct subtree
// (SubtreeTable), so after reduce_equal_subtrees it is the reduced diagram of
// the tree's function for its atom order. Every event takes exactly the
// tree's path (same tests, same order, same leaf answer): sharing changes
// only how many nodes are stored, never a walk. The tree is kept; this is a
// copy for the walk, as the array layouts are.
//
// Not copyable (the nodes point to each other inside the vector); movable,
// since moving a vector keeps its elements where they are.
class SharedTree {
 public:
  template <typename Predicate>
  explicit SharedTree(const MintermTreeNode<Predicate>& root) {
    SubtreeTable table;
    // Each tree node's number, and the first tree node seen with each number
    // (numbers are handed out in order, so first[k] is number k's).
    std::unordered_map<const MintermTreeNode<Predicate>*, uint32_t> ids;
    std::vector<const MintermTreeNode<Predicate>*> first;
    number(root, table, ids, first);

    // One node per number. The vector is sized once and never grows, so the
    // pointers taken into it below stay valid.
    nodes_ = std::vector<SharedNode>(first.size());
    for (size_t k = 0; k < first.size(); k++) {
      const MintermTreeNode<Predicate>& source = *first[k];
      SharedNode& node = nodes_[k];
      if (source.isLeaf()) {
        node.satisfied_predicates = source.satisfied_predicates;
        continue;
      }
      node.split_atom = source.split_atom;
      node.atom_id = source.atom_id;
      node.left = &nodes_[ids.at(source.left.get())];
      node.right = &nodes_[ids.at(source.right.get())];
      internal_++;
    }
    // Switches last, once every node they can point to exists. A switch's
    // targets are nodes of the tree under its own node, so each has a number.
    for (size_t k = 0; k < first.size(); k++) {
      if (first[k]->eq_switch == nullptr) continue;
      nodes_[k].eq_switch = first[k]->eq_switch->template remapped<SharedNode>(
        [&](const MintermTreeNode<Predicate>* target) { return &nodes_[ids.at(target)]; });
    }
    root_ = &nodes_[ids.at(&root)];
  }

  SharedTree(const SharedTree&) = delete;
  SharedTree& operator=(const SharedTree&) = delete;
  SharedTree(SharedTree&&) = default;
  SharedTree& operator=(SharedTree&&) = default;
  ~SharedTree() = default;

  const SharedNode* root() const { return root_; }

  // Stored nodes: internal ones (tests) and leaves.
  size_t internal_count() const { return internal_; }

  size_t leaf_count() const { return nodes_.size() - internal_; }

 private:
  template <typename Predicate>
  static uint32_t
  number(const MintermTreeNode<Predicate>& node,
         SubtreeTable& table,
         std::unordered_map<const MintermTreeNode<Predicate>*, uint32_t>& ids,
         std::vector<const MintermTreeNode<Predicate>*>& first) {
    uint32_t id = 0;
    if (node.isLeaf()) {
      id = table.leaf(node.satisfied_predicates);
    } else {
      const uint32_t on_true = number(*node.left, table, ids, first);
      const uint32_t on_false = number(*node.right, table, ids, first);
      id = table.node(node.split_atom, on_true, on_false, node.eq_switch != nullptr);
    }
    ids.emplace(&node, id);
    if (id == first.size()) first.push_back(&node);  // a new number
    return id;
  }

  std::vector<SharedNode> nodes_;
  SharedNode* root_ = nullptr;
  size_t internal_ = 0;
};

}  // namespace CORE::Internal::Optimizations::MintermTree
