#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::Optimizations::MintermTree {

// ---- The equality switch (backlog item 37) ---------------------------------
//
// A minterm tree often tests several constants against one attribute, one
// after the other: `household_id == 0 ? T0 : (household_id == 2 ? T2 :
// (household_id == 4 ? T4 : Rest))`. Each test is a node whose false child is
// the next test, so an event matching none of them (the usual case) walks the
// whole chain. The constants are all different and `==` on integers and
// strings is an equivalence, so an event's value equals at most one of them:
// the chain sends it to T_i if its value is c_i, and to Rest otherwise. A
// table from value to node gives the same answer in one step.
//
// The switch is attached to the chain's first node, which keeps its atom and
// children: the tree, its leaves and its bitsets are unchanged, and every
// other walk (printing, the array layouts, the walk benchmark) still sees the
// binary chain. Only the branch walk (MintermTreeEvaluator::walk_to_leaf,
// with the option on) takes the shortcut.

// Value -> node for one chain. Node is the tree's node type (only stored as
// pointers here, so this header does not depend on tree.hpp).
template <typename Node>
class EqualitySwitch {
 public:
  // Integer keys spanning fewer than this many values are kept in a dense
  // table indexed by `value - min` (one bounds check and one load); others in
  // a sorted array searched by bisection.
  static constexpr uint64_t kMaxDenseSpan = 256;

  // `entries`: the chain's tests in order, each with the node its true side
  // leads to; every test reads the same attribute the same way
  // (EqualityTest::same_attribute) and the constants are all different.
  // `fallback`: where an event matching none of them goes (the chain's last
  // false child). Throws std::invalid_argument when that does not hold, so a
  // broken chain is never turned into a wrong lookup.
  EqualitySwitch(const std::vector<std::pair<CEA::EqualityTest, Node*>>& entries,
                 Node* fallback)
      : fallback_(fallback) {
    if (entries.empty()) throw std::invalid_argument("an equality switch needs a test");
    const CEA::EqualityTest& head = entries.front().first;
    position_ = head.position;
    int_reader_ = head.int_reader;
    string_reader_ = head.string_reader;
    for (size_t i = 0; i < entries.size(); i++) {
      if (!entries[i].first.same_attribute(head)) {
        throw std::invalid_argument("an equality switch reads one attribute");
      }
      for (size_t j = 0; j < i; j++) {
        if (entries[i].first.same_constant(entries[j].first)) {
          throw std::invalid_argument("an equality switch needs different constants");
        }
      }
    }
    if (head.is_string()) {
      build_strings(entries);
    } else {
      build_ints(entries);
    }
  }

  // The node the chain would send `event` to.
  Node* child(Types::EventWrapper& event) const {
    if (string_reader_ != nullptr) {
      const std::string_view value = string_reader_(event, position_);
      auto found = std::lower_bound(string_keys_.begin(), string_keys_.end(), value);
      if (found != string_keys_.end() && *found == value) {
        return targets_[static_cast<size_t>(found - string_keys_.begin())];
      }
      return fallback_;
    }
    const int64_t value = int_reader_(event, position_);
    if (!dense_.empty()) {
      // Unsigned, so a value below min_ wraps to a large index and fails the
      // bounds check like one above the range.
      const uint64_t index = static_cast<uint64_t>(value) - static_cast<uint64_t>(min_);
      return index < dense_.size() ? dense_[index] : fallback_;
    }
    auto found = std::lower_bound(int_keys_.begin(), int_keys_.end(), value);
    if (found != int_keys_.end() && *found == value) {
      return targets_[static_cast<size_t>(found - int_keys_.begin())];
    }
    return fallback_;
  }

  // How many constants the switch decides (the chain's length).
  size_t size() const { return size_; }

  // For tests and describe(): whether integer keys use the dense table.
  bool is_dense() const { return !dense_.empty(); }

  // The same switch over another copy of the nodes: every target `t` becomes
  // `map(t)` (TreeReduction::Shared, backlog item 68, copies a finished tree
  // into a shared diagram whose nodes are of another type). Keys, readers and
  // the table's shape are unchanged, so it sends every event to the copy of
  // the node this switch sends it to.
  template <typename Other, typename Map>
  std::unique_ptr<EqualitySwitch<Other>> remapped(Map&& map) const {
    // NOLINTNEXTLINE(modernize-make-unique): the constructor is private
    std::unique_ptr<EqualitySwitch<Other>> out(new EqualitySwitch<Other>(map(fallback_)));
    out->position_ = position_;
    out->int_reader_ = int_reader_;
    out->string_reader_ = string_reader_;
    out->size_ = size_;
    out->min_ = min_;
    out->int_keys_ = int_keys_;
    out->string_keys_ = string_keys_;
    out->dense_.reserve(dense_.size());
    for (Node* target : dense_) out->dense_.push_back(map(target));
    out->targets_.reserve(targets_.size());
    for (Node* target : targets_) out->targets_.push_back(map(target));
    return out;
  }

 private:
  // remapped() fills in a switch of another node type.
  template <typename>
  friend class EqualitySwitch;

  explicit EqualitySwitch(Node* fallback) : fallback_(fallback) {}

  void build_ints(const std::vector<std::pair<CEA::EqualityTest, Node*>>& entries) {
    size_ = entries.size();
    std::vector<std::pair<int64_t, Node*>> sorted;
    sorted.reserve(entries.size());
    for (const auto& [test, target] : entries)
      sorted.emplace_back(test.int_constant, target);
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
      return a.first < b.first;
    });
    min_ = sorted.front().first;
    // max - min, computed in unsigned so the full int64_t range cannot overflow.
    const uint64_t span = static_cast<uint64_t>(sorted.back().first)
                          - static_cast<uint64_t>(min_);
    if (span < kMaxDenseSpan) {
      dense_.assign(span + 1, fallback_);
      for (const auto& [key, target] : sorted) {
        dense_[static_cast<uint64_t>(key) - static_cast<uint64_t>(min_)] = target;
      }
      return;
    }
    for (const auto& [key, target] : sorted) {
      int_keys_.push_back(key);
      targets_.push_back(target);
    }
  }

  void build_strings(const std::vector<std::pair<CEA::EqualityTest, Node*>>& entries) {
    size_ = entries.size();
    std::vector<std::pair<std::string, Node*>> sorted;
    sorted.reserve(entries.size());
    for (const auto& [test, target] : entries)
      sorted.emplace_back(test.string_constant, target);
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
      return a.first < b.first;
    });
    for (auto& [key, target] : sorted) {
      string_keys_.push_back(std::move(key));
      targets_.push_back(target);
    }
  }

  size_t position_ = 0;
  CEA::EqualityTest::IntReader int_reader_ = nullptr;
  CEA::EqualityTest::StringReader string_reader_ = nullptr;
  Node* fallback_;
  size_t size_ = 0;
  // Integers, dense: dense_[value - min_], the fallback in the gaps.
  int64_t min_ = 0;
  std::vector<Node*> dense_;
  // Integers, sparse, and strings: sorted keys, targets_[i] for the i-th key.
  std::vector<int64_t> int_keys_;
  std::vector<std::string> string_keys_;
  std::vector<Node*> targets_;
};

namespace EqualitySwitchDetail {

// The equality test of an internal node's atom, if it has one.
template <typename Node>
std::optional<CEA::EqualityTest> test_of(const Node& node) {
  if (node.isLeaf() || node.split_atom == nullptr) return std::nullopt;
  return node.split_atom->equality_test();
}

template <typename Node>
void attach(Node* node,
            size_t min_chain,
            EqualitySwitchKeys keys,
            std::vector<size_t>& lengths) {
  if (node == nullptr || node->isLeaf()) return;
  std::optional<CEA::EqualityTest> head = test_of(*node);
  // With IntegersOnly, a node testing a string is treated like one without an
  // equality test: no chain starts here, but the walk below still looks for
  // integer chains under it. Checking the head is enough, since every test in
  // a chain reads the same attribute (same_attribute), so has the same kind.
  if (head.has_value() && keys == EqualitySwitchKeys::IntegersOnly && head->is_string()) {
    head.reset();
  }
  if (head.has_value()) {
    // Follow the false children while they test the same attribute against a
    // constant not seen yet in this chain.
    std::vector<std::pair<CEA::EqualityTest, Node*>> entries;
    entries.emplace_back(*head, node->left.get());
    Node* last = node;
    while (true) {
      Node* next = last->right.get();
      std::optional<CEA::EqualityTest> test = test_of(*next);
      if (!test.has_value() || !test->same_attribute(*head)) break;
      const bool repeated = std::any_of(entries.begin(), entries.end(), [&](const auto& e) {
        return e.first.same_constant(*test);
      });
      if (repeated) break;
      entries.emplace_back(std::move(*test), next->left.get());
      last = next;
    }
    if (entries.size() >= min_chain) {
      Node* fallback = last->right.get();
      node->eq_switch = std::make_unique<EqualitySwitch<Node>>(entries, fallback);
      lengths.push_back(entries.size());
      // The nodes inside the chain are skipped by the walk, so none of them
      // gets a switch; what hangs off the chain can have its own.
      for (const auto& [test, target] : entries) attach(target, min_chain, keys, lengths);
      attach(fallback, min_chain, keys, lengths);
      return;
    }
  }
  attach(node->left.get(), min_chain, keys, lengths);
  attach(node->right.get(), min_chain, keys, lengths);
}

}  // namespace EqualitySwitchDetail

// Gives every chain of at least `min_chain` equality tests in the tree under
// `root` a switch on its first node (see EqualitySwitch). Run on a finished
// tree: after reduce() and any don't-care reduction, and after the atoms have
// been replaced by the ones the walk will call, since the switch reads the
// attribute the way those atoms do. Returns the length of each chain that got
// a switch, in pre-order. `min_chain` below 2 is treated as 2: a "chain" of one
// test gains nothing from a table. `keys` = IntegersOnly leaves chains on a
// string attribute as they are (see equality_switch_keys.hpp for why).
template <typename Node>
std::vector<size_t>
attach_equality_switches(Node& root,
                         size_t min_chain,
                         EqualitySwitchKeys keys = EqualitySwitchKeys::All) {
  std::vector<size_t> lengths;
  EqualitySwitchDetail::attach(&root, std::max<size_t>(min_chain, 2), keys, lengths);
  return lengths;
}

}  // namespace CORE::Internal::Optimizations::MintermTree
