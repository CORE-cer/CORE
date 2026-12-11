// Tests for the equality switch (backlog item 37, equality_switch.hpp): a
// chain of equality tests on one attribute, each against a different
// constant, walked as one table lookup. No Z3: the trees are built by hand
// from real CompareWithConstant atoms, and every check compares the node the
// switch walk reaches with the node the plain binary walk reaches, on a grid
// of events that hits every constant, their neighbours and the extremes. The
// same property on trees the evaluator builds from CEQL is in
// minterm_tree/minterm_tree_switch.cpp.

#include "core_server/internal/optimizations/minterm_tree/equality_switch.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/physical_predicate/compare_with_constant.hpp"
#include "core_server/internal/evaluation/physical_predicate/comparison_type.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/optimizations/minterm_tree/tree.hpp"
#include "shared/datatypes/event.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "shared/datatypes/value.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore {

namespace {

using Node = MintermTreeNode<uint64_t>;
using CEA::ComparisonType;

constexpr int64_t kMin = std::numeric_limits<int64_t>::min();
constexpr int64_t kMax = std::numeric_limits<int64_t>::max();

// The events: one type with an integer X (position 0), a string S (1), a
// double D (2) and a second integer Y (3).
Types::EventWrapper event(int64_t x, const std::string& s, double d, int64_t y) {
  return Types::EventWrapper(std::make_shared<Types::Event>(
    0,
    std::vector<std::shared_ptr<Types::Value>>{std::make_shared<Types::IntValue>(x),
                                               std::make_shared<Types::StringValue>(s),
                                               std::make_shared<Types::DoubleValue>(d),
                                               std::make_shared<Types::IntValue>(y)}));
}

// Owns the atoms of a hand-built tree.
class Atoms {
 public:
  CEA::PhysicalPredicate* x_eq(int64_t c) {
    return add(
      std::make_unique<CEA::CompareWithConstant<ComparisonType::EQUALS, int64_t>>(0, 0, c));
  }

  CEA::PhysicalPredicate* y_eq(int64_t c) {
    return add(
      std::make_unique<CEA::CompareWithConstant<ComparisonType::EQUALS, int64_t>>(0, 3, c));
  }

  CEA::PhysicalPredicate* s_eq(std::string_view c) {
    return add(
      std::make_unique<CEA::CompareWithConstant<ComparisonType::EQUALS, std::string_view>>(
        0, 1, c));
  }

  CEA::PhysicalPredicate* x_gt(int64_t c) {
    return add(
      std::make_unique<CEA::CompareWithConstant<ComparisonType::GREATER, int64_t>>(0,
                                                                                   0,
                                                                                   c));
  }

 private:
  CEA::PhysicalPredicate* add(std::unique_ptr<CEA::PhysicalPredicate> atom) {
    owned_.push_back(std::move(atom));
    return owned_.back().get();
  }

  std::vector<std::unique_ptr<CEA::PhysicalPredicate>> owned_;
};

// The equality test of an atom the test knows has one; throws (failing the
// test) if it has none.
CEA::EqualityTest test_of(const CEA::PhysicalPredicate& atom) {
  std::optional<CEA::EqualityTest> test = atom.equality_test();
  if (!test.has_value()) throw std::logic_error("expected an equality test");
  return *test;
}

std::unique_ptr<Node> leaf() { return std::make_unique<Node>(0); }

std::unique_ptr<Node>
test(CEA::PhysicalPredicate* atom, std::unique_ptr<Node> yes, std::unique_ptr<Node> no) {
  auto node = std::make_unique<Node>(0);
  node->split_atom = atom;
  node->left = std::move(yes);
  node->right = std::move(no);
  return node;
}

// A chain `atoms[0] ? leaf : (atoms[1] ? leaf : (... : rest))`.
std::unique_ptr<Node>
chain(const std::vector<CEA::PhysicalPredicate*>& atoms, std::unique_ptr<Node> rest) {
  std::unique_ptr<Node> node = std::move(rest);
  for (size_t i = atoms.size(); i-- > 0;) node = test(atoms[i], leaf(), std::move(node));
  return node;
}

// The plain walk: one test per node.
const Node* binary_walk(const Node* node, Types::EventWrapper& event) {
  while (!node->isLeaf()) {
    node = node->split_atom->eval(event) ? node->left.get() : node->right.get();
  }
  return node;
}

// The walk with the switches, as MintermTreeEvaluator::walk_to_leaf does it;
// `steps` counts the nodes it stops at (a switch is one).
const Node* switch_walk(const Node* node, Types::EventWrapper& event, size_t& steps) {
  while (!node->isLeaf()) {
    steps++;
    node = node->eq_switch != nullptr
             ? node->eq_switch->child(event)
             : (node->split_atom->eval(event) ? node->left.get() : node->right.get());
  }
  return node;
}

size_t binary_steps(const Node* node, Types::EventWrapper& event) {
  size_t steps = 0;
  while (!node->isLeaf()) {
    steps++;
    node = node->split_atom->eval(event) ? node->left.get() : node->right.get();
  }
  return steps;
}

// Every event of the grid reaches the same leaf both ways. Returns the total
// steps of the switch walk and of the binary walk over the grid.
std::pair<size_t, size_t> require_same_leaves(const Node& tree,
                                              const std::vector<int64_t>& xs,
                                              const std::vector<std::string>& ss,
                                              const std::vector<int64_t>& ys) {
  size_t with_switch = 0;
  size_t without = 0;
  for (int64_t x : xs) {
    for (const std::string& s : ss) {
      for (int64_t y : ys) {
        Types::EventWrapper e = event(x, s, 0.5, y);
        INFO("x = " << x << ", s = '" << s << "', y = " << y);
        REQUIRE(switch_walk(&tree, e, with_switch) == binary_walk(&tree, e));
        without += binary_steps(&tree, e);
      }
    }
  }
  return {with_switch, without};
}

// The integers a test grid should cover for the constants `cs`: each, its
// neighbours, and the extremes.
std::vector<int64_t> around(const std::vector<int64_t>& cs) {
  std::vector<int64_t> xs = {kMin, kMin + 1, -1, 0, 1, 255, 256, 257, kMax - 1, kMax};
  for (int64_t c : cs) {
    xs.push_back(c);
    if (c != kMin) xs.push_back(c - 1);
    if (c != kMax) xs.push_back(c + 1);
  }
  return xs;
}

}  // namespace

TEST_CASE("Only integer and string equalities have an equality test",
          "[MintermTreeCore][Optimizations][Switch]") {
  using CEA::CompareWithConstant;
  const CompareWithConstant<ComparisonType::EQUALS, int64_t> x_is_3(0, 0, 3);
  const CompareWithConstant<ComparisonType::EQUALS, int64_t> x_is_4(0, 0, 4);
  const CompareWithConstant<ComparisonType::EQUALS, int64_t> y_is_3(0, 3, 3);
  const CompareWithConstant<ComparisonType::EQUALS, std::string_view> s_is_a(0, 1, "a");
  // The stored double converted to an integer (an int attribute compared with
  // an int literal, stored as a double; item 55's mixed copies).
  // (Not const: eval() is not a const method.)
  CompareWithConstant<ComparisonType::EQUALS, int64_t, double> d_as_int_is_3(0, 2, 3);
  const CompareWithConstant<ComparisonType::EQUALS, int64_t, double> d_as_int_at_0(0, 0, 3);

  const CEA::EqualityTest x3 = test_of(x_is_3);
  CHECK(x3.position == 0);
  CHECK(!x3.is_string());
  CHECK(x3.int_constant == 3);
  CHECK(x3.same_attribute(test_of(x_is_4)));
  CHECK(!x3.same_constant(test_of(x_is_4)));
  CHECK(!x3.same_attribute(test_of(y_is_3)));  // another position
  // The same position read another way is another attribute for the switch.
  CHECK(!x3.same_attribute(test_of(d_as_int_at_0)));

  const CEA::EqualityTest sa = test_of(s_is_a);
  CHECK(sa.is_string());
  CHECK(sa.string_constant == "a");
  CHECK(!sa.same_attribute(x3));

  // The readers return what eval() compares.
  for (double d : {2.0, 3.0, 3.7, -3.2}) {
    Types::EventWrapper e = event(7, "a", d, 0);
    const CEA::EqualityTest t = test_of(d_as_int_is_3);
    CHECK((t.int_reader(e, t.position) == t.int_constant) == d_as_int_is_3.eval(e));
  }
  Types::EventWrapper e = event(7, "abc", 0.0, 0);
  CHECK(x3.int_reader(e, 0) == 7);
  CHECK(sa.string_reader(e, 1) == "abc");

  // Everything else: no test.
  CHECK(!CompareWithConstant<ComparisonType::GREATER, int64_t>(0, 0, 3).equality_test());
  CHECK(
    !CompareWithConstant<ComparisonType::NOT_EQUALS, int64_t>(0, 0, 3).equality_test());
  CHECK(!CompareWithConstant<ComparisonType::NOT_EQUALS, std::string_view>(0, 1, "a")
           .equality_test());
  CHECK(!CompareWithConstant<ComparisonType::EQUALS, double>(0, 2, 1.5).equality_test());
  CHECK(!CompareWithConstant<ComparisonType::EQUALS, double, int64_t>(0, 0, 3.0)
           .equality_test());
}

TEST_CASE("An integer switch sends every value where the chain would",
          "[MintermTreeCore][Optimizations][Switch]") {
  // Dense constants (a table indexed by value - min), sparse ones, and the
  // two extremes of int64_t (whose span does not fit in an int64_t).
  const std::vector<std::vector<int64_t>> constant_sets = {
    {0, 2, 4},
    {11, 1, 7, 16, 13, 14, 5, 9},
    {-5, 1000, 3},
    {kMin, kMax},
    {kMax, kMax - 1, 0},
    {255, 0},
    {256, 0},
  };
  for (const std::vector<int64_t>& constants : constant_sets) {
    Atoms atoms;
    std::vector<CEA::PhysicalPredicate*> tests;
    for (int64_t c : constants) tests.push_back(atoms.x_eq(c));
    std::unique_ptr<Node> tree = chain(tests, leaf());
    std::vector<size_t> lengths = attach_equality_switches(*tree, 2);
    REQUIRE(lengths == std::vector<size_t>{constants.size()});
    REQUIRE(tree->eq_switch != nullptr);
    CHECK(tree->eq_switch->size() == constants.size());
    auto [with_switch,
          without] = require_same_leaves(*tree, around(constants), {"a"}, {0});
    CHECK(with_switch < without);
  }
}

TEST_CASE("Dense tables are used exactly for constants spanning fewer than 256 values",
          "[MintermTreeCore][Optimizations][Switch]") {
  auto dense = [](const std::vector<int64_t>& constants) {
    Atoms atoms;
    std::vector<CEA::PhysicalPredicate*> tests;
    for (int64_t c : constants) tests.push_back(atoms.x_eq(c));
    std::unique_ptr<Node> tree = chain(tests, leaf());
    attach_equality_switches(*tree, 2);
    return tree->eq_switch->is_dense();
  };
  CHECK(dense({0, 2, 4}));
  CHECK(dense({0, 255}));
  CHECK(!dense({0, 256}));
  CHECK(dense({-100, 100}));
  CHECK(!dense({kMin, kMax}));
  CHECK(dense({kMax, kMax - 3}));
}

TEST_CASE("A string switch sends every value where the chain would",
          "[MintermTreeCore][Optimizations][Switch]") {
  const std::vector<std::string> constants = {"East Harlem North",
                                              "East Harlem South",
                                              "Midwood",
                                              "",
                                              "JFK Airport"};
  Atoms atoms;
  std::vector<CEA::PhysicalPredicate*> tests;
  for (const std::string& c : constants) tests.push_back(atoms.s_eq(c));
  std::unique_ptr<Node> tree = chain(tests, leaf());
  REQUIRE(attach_equality_switches(*tree, 2) == std::vector<size_t>{constants.size()});
  std::vector<std::string> values = constants;
  for (const char* other : {"East Harlem",
                            "East Harlem North ",
                            "Midwoo",
                            "midwood",
                            "a",
                            "Zz",
                            " ",
                            "JFK Airport\n"}) {
    values.emplace_back(other);
  }
  auto [with_switch, without] = require_same_leaves(*tree, {0}, values, {0});
  CHECK(with_switch < without);
}

TEST_CASE("A chain ends at another attribute, a repeated constant or another comparison",
          "[MintermTreeCore][Optimizations][Switch]") {
  Atoms atoms;
  SECTION("another attribute in the middle") {
    // x==1, x==2, y==5, x==3: the switch covers x==1 and x==2, and its
    // fallback is the y test; y==5 then x==3 is no chain of one attribute.
    std::unique_ptr<Node>
      tree = chain({atoms.x_eq(1), atoms.x_eq(2), atoms.y_eq(5), atoms.x_eq(3)}, leaf());
    CHECK(attach_equality_switches(*tree, 2) == std::vector<size_t>{2});
    require_same_leaves(*tree, around({1, 2, 3}), {"a"}, {4, 5, 6});
  }
  SECTION("a repeated constant") {
    // x==1, x==2, x==1, x==3: the first chain stops before the repeated 1 (its
    // true side is unreachable, but the switch must not map 1 twice); the
    // rest, x==1, x==3, is a chain of its own.
    std::unique_ptr<Node>
      tree = chain({atoms.x_eq(1), atoms.x_eq(2), atoms.x_eq(1), atoms.x_eq(3)}, leaf());
    CHECK(attach_equality_switches(*tree, 2) == std::vector<size_t>{2, 2});
    require_same_leaves(*tree, around({1, 2, 3}), {"a"}, {0});
  }
  SECTION("an ordering comparison") {
    std::unique_ptr<Node> tree = chain(
      {atoms.x_eq(1), atoms.x_eq(2), atoms.x_gt(0), atoms.x_eq(3), atoms.x_eq(4)}, leaf());
    CHECK(attach_equality_switches(*tree, 2) == std::vector<size_t>{2, 2});
    require_same_leaves(*tree, around({0, 1, 2, 3, 4}), {"a"}, {0});
  }
  SECTION("integers and strings do not mix") {
    std::unique_ptr<Node> tree = chain({atoms.x_eq(1), atoms.s_eq("a"), atoms.s_eq("b")},
                                       leaf());
    CHECK(attach_equality_switches(*tree, 2) == std::vector<size_t>{2});
    require_same_leaves(*tree, around({1}), {"a", "b", "c"}, {0});
  }
}

TEST_CASE("Chains shorter than the minimum keep their tests",
          "[MintermTreeCore][Optimizations][Switch]") {
  Atoms atoms;
  auto three = [&atoms] {
    return chain({atoms.x_eq(1), atoms.x_eq(2), atoms.x_eq(3)}, leaf());
  };
  std::unique_ptr<Node> tree = three();
  CHECK(attach_equality_switches(*tree, 4).empty());
  CHECK(tree->eq_switch == nullptr);
  tree = three();
  CHECK(attach_equality_switches(*tree, 3) == std::vector<size_t>{3});
  // 0 and 1 mean 2: a single test gains nothing from a table.
  for (size_t min_chain : {size_t{0}, size_t{1}}) {
    tree = chain({atoms.x_eq(1)}, chain({atoms.y_eq(1)}, leaf()));
    CHECK(attach_equality_switches(*tree, min_chain).empty());
  }
}

TEST_CASE("Chains under a switch's targets and fallback get their own switches",
          "[MintermTreeCore][Optimizations][Switch]") {
  Atoms atoms;
  // x==1 ? (y==1 ? . : y==2 ? . : .) : x==2 ? . : (y==7 ? . : y==8 ? . : .)
  std::unique_ptr<Node> under_x1 = chain({atoms.y_eq(1), atoms.y_eq(2)}, leaf());
  std::unique_ptr<Node> rest = chain({atoms.y_eq(7), atoms.y_eq(8)}, leaf());
  std::unique_ptr<Node> tree = test(atoms.x_eq(1),
                                    std::move(under_x1),
                                    test(atoms.x_eq(2), leaf(), std::move(rest)));
  // Pre-order: the x chain, then under its targets, then its fallback.
  CHECK(attach_equality_switches(*tree, 2) == std::vector<size_t>{2, 2, 2});
  // The second node of the x chain is skipped by the walk: no switch there.
  CHECK(tree->right->eq_switch == nullptr);
  require_same_leaves(*tree, around({1, 2}), {"a"}, {0, 1, 2, 3, 6, 7, 8, 9});
}

// Item 37's follow-up (S15): string chains bisect, mispredict and lose, so
// EqualitySwitchKeys::IntegersOnly leaves them as tests while integer chains,
// including those hanging off a string chain, still get a switch.
TEST_CASE("IntegersOnly switches integer chains and leaves string chains as tests",
          "[MintermTreeCore][Optimizations][Switch]") {
  Atoms atoms;
  // S=="a" ? (x==1 ? . : x==2 ? . : .) : S=="b" ? . : (y==7 ? . : y==8 ? . : .)
  auto build = [&atoms]() {
    std::unique_ptr<Node> under_a = chain({atoms.x_eq(1), atoms.x_eq(2)}, leaf());
    std::unique_ptr<Node> rest = chain({atoms.y_eq(7), atoms.y_eq(8)}, leaf());
    return test(atoms.s_eq("a"),
                std::move(under_a),
                test(atoms.s_eq("b"), leaf(), std::move(rest)));
  };
  const std::vector<std::string> ss = {"", "a", "b", "c"};
  const std::vector<int64_t> ys = {0, 6, 7, 8, 9};

  SECTION("All: the string chain and both integer chains") {
    std::unique_ptr<Node> tree = build();
    CHECK(attach_equality_switches(*tree, 2, EqualitySwitchKeys::All)
          == std::vector<size_t>{2, 2, 2});
    CHECK(tree->eq_switch != nullptr);
    require_same_leaves(*tree, around({1, 2}), ss, ys);
  }

  SECTION("IntegersOnly: only the integer chains, under and after the string tests") {
    std::unique_ptr<Node> tree = build();
    CHECK(attach_equality_switches(*tree, 2, EqualitySwitchKeys::IntegersOnly)
          == std::vector<size_t>{2, 2});
    // Both string tests stay plain nodes, walked one test at a time.
    CHECK(tree->eq_switch == nullptr);
    CHECK(tree->right->eq_switch == nullptr);
    CHECK(tree->left->eq_switch != nullptr);
    CHECK(tree->right->right->eq_switch != nullptr);
    require_same_leaves(*tree, around({1, 2}), ss, ys);
  }

  SECTION("IntegersOnly on a tree of integer chains changes nothing") {
    std::unique_ptr<Node> tree = chain({atoms.x_eq(1), atoms.x_eq(5), atoms.x_eq(9)},
                                       leaf());
    CHECK(attach_equality_switches(*tree, 2, EqualitySwitchKeys::IntegersOnly)
          == std::vector<size_t>{3});
  }

  SECTION("The default is All") {
    std::unique_ptr<Node> tree = chain({atoms.s_eq("a"), atoms.s_eq("b")}, leaf());
    CHECK(attach_equality_switches(*tree, 2) == std::vector<size_t>{2});
  }
}

TEST_CASE("An equality switch refuses a chain it would answer wrongly",
          "[MintermTreeCore][Optimizations][Switch]") {
  Atoms atoms;
  Node target(0);
  Node fallback(0);
  auto entry = [&target](CEA::PhysicalPredicate* atom) {
    return std::make_pair(test_of(*atom), &target);
  };
  using Switch = EqualitySwitch<Node>;
  CHECK_THROWS_AS(Switch({}, &fallback), std::invalid_argument);
  CHECK_THROWS_AS(Switch({entry(atoms.x_eq(1)), entry(atoms.y_eq(2))}, &fallback),
                  std::invalid_argument);
  CHECK_THROWS_AS(Switch({entry(atoms.x_eq(1)), entry(atoms.x_eq(1))}, &fallback),
                  std::invalid_argument);
  CHECK_THROWS_AS(Switch({entry(atoms.s_eq("a")), entry(atoms.s_eq("a"))}, &fallback),
                  std::invalid_argument);
  CHECK_NOTHROW(Switch({entry(atoms.x_eq(1)), entry(atoms.x_eq(2))}, &fallback));
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore
