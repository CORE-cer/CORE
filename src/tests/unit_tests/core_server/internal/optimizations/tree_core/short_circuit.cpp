// Tests for the minterm tree's short-circuit options (ShortCircuitStrategy,
// backlog items 36 and 38), on the toy WorldAlgebra (no Z3): every formula is a
// set of the 64 worlds, so each property is checked by brute force, world by
// world.
//   SkipDecidedAtoms (36):  refine() does not split a region on an atom once
//                           every predicate containing it is decided there.
//   DontCareReduction (38): reduce_dont_cares() removes a test whose other
//                           child already gives every reaching world the right
//                           answer.
// The properties: every world still gets exactly the right bits; the leaves
// still partition the worlds; the tree never has more tests than without the
// option; and with 36, a world never tests an atom that the short-circuiting
// baseline (And stops at its first false atom, Or at its first true one) would
// have skipped. The same options on real CEQL and Z3 are tested in
// minterm_tree/minterm_tree_short_circuit.cpp.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/physical_predicate/compare_with_constant.hpp"
#include "core_server/internal/evaluation/physical_predicate/comparison_type.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/optimizations/minterm_tree/minterm_generator.hpp"
#include "core_server/internal/optimizations/minterm_tree/tree.hpp"
#include "shared/datatypes/bitset.hpp"
#include "toy_algebra.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore {

namespace {

using Node = MintermTreeNode<uint64_t>;

constexpr size_t kNoCap = size_t{1} << 30;

// A predicate made of atoms: all of them (And) or any of them (Or), evaluated
// left to right like the baseline's AndPredicate/OrPredicate.
struct ToyPredicate {
  bool is_and = true;
  std::vector<size_t> atoms;  // indices into the atom formulas
};

// What is being tested: atoms (formulas over the worlds) and predicates over
// them. The tree's atoms are numbered by their position in `atom_formulas`.
struct ToyQuery {
  std::vector<uint64_t> atom_formulas;
  std::vector<ToyPredicate> predicates;

  uint64_t
  predicate_formula(const ToyPredicate& predicate, const WorldAlgebra& algebra) const {
    uint64_t formula = predicate.is_and ? algebra.truePredicate()
                                        : algebra.falsePredicate();
    for (size_t atom : predicate.atoms) {
      formula = predicate.is_and ? algebra.And(formula, atom_formulas[atom])
                                 : algebra.Or(formula, atom_formulas[atom]);
    }
    return formula;
  }

  std::vector<std::pair<size_t, uint64_t>> formulas(const WorldAlgebra& algebra) const {
    std::vector<std::pair<size_t, uint64_t>> out;
    for (size_t i = 0; i < predicates.size(); i++) {
      out.emplace_back(i, predicate_formula(predicates[i], algebra));
    }
    return out;
  }

  // For refine's skip rule: the formulas of the predicates containing each atom.
  std::vector<std::vector<uint64_t>> owners(const WorldAlgebra& algebra) const {
    std::vector<std::vector<uint64_t>> out(atom_formulas.size());
    for (const ToyPredicate& predicate : predicates) {
      std::set<size_t> seen;
      for (size_t atom : predicate.atoms) {
        if (seen.insert(atom).second) {
          out[atom].push_back(predicate_formula(predicate, algebra));
        }
      }
    }
    return out;
  }

  // The bits a world must get: predicate i is set iff it holds in the world.
  Bitset truth(uint64_t world, const WorldAlgebra& algebra) const {
    Bitset bits(predicates.size());
    for (size_t i = 0; i < predicates.size(); i++) {
      if (WorldAlgebra::contains(predicate_formula(predicates[i], algebra), world)) {
        bits.set(i);
      }
    }
    return bits;
  }

  // The atoms the short-circuiting baseline evaluates for `world`: every
  // predicate, left to right, stopping at the first atom that decides it.
  std::set<size_t> baseline_atoms(uint64_t world) const {
    std::set<size_t> evaluated;
    for (const ToyPredicate& predicate : predicates) {
      for (size_t atom : predicate.atoms) {
        evaluated.insert(atom);
        const bool value = WorldAlgebra::contains(atom_formulas[atom], world);
        if (predicate.is_and != value) break;  // And: a false atom; Or: a true one
      }
    }
    return evaluated;
  }
};

// The tree only stores atom pointers, so any distinct PhysicalPredicate
// objects work as labels; index_of maps them back.
class AtomLabels {
 public:
  std::vector<std::unique_ptr<CEA::PhysicalPredicate>> owned;
  std::vector<CEA::PhysicalPredicate*> atoms;
  std::map<const CEA::PhysicalPredicate*, size_t> index_of;

  explicit AtomLabels(size_t count) {
    for (size_t i = 0; i < count; i++) {
      owned.push_back(
        std::make_unique<CEA::CompareWithConstant<CEA::ComparisonType::GREATER, int64_t>>(
          0, 0, static_cast<int64_t>(i)));
      atoms.push_back(owned.back().get());
      index_of[atoms.back()] = i;
    }
  }
};

enum class Option { Off, Skip, DontCares, Both };

// Builds the tree the way MintermTreeEvaluator::build_tree_for_event_type
// does: refine (with the skip rule if asked), per-leaf bitsets, reduce(), and
// then the don't-care reduction if asked. `budget` bounds the latter.
// `reduce_first = false` skips reduce(): the evaluator always runs it first,
// and then a kept child is never a leaf (a leaf right for the whole other side
// means that side's leaves all have its bits, so reduce() collapsed it), but
// reduce_dont_cares must be exact on any tree.
std::unique_ptr<Node> build(const ToyQuery& query,
                            const AtomLabels& labels,
                            const WorldAlgebra& algebra,
                            Option option,
                            size_t budget = 1'000'000,
                            bool reduce_first = true) {
  const bool skip = option == Option::Skip || option == Option::Both;
  const bool dont_cares = option == Option::DontCares || option == Option::Both;
  const std::vector<std::vector<uint64_t>> owners = query.owners(algebra);
  auto tree = buildMintermTree<uint64_t>(labels.atoms,
                                         query.atom_formulas,
                                         algebra,
                                         kNoCap,
                                         skip ? &owners : nullptr);
  const auto formulas = query.formulas(algebra);
  std::vector<Node*> leaves;
  tree->collectLeaves(leaves);
  for (Node* leaf : leaves) {
    Bitset bits(query.predicates.size());
    for (const auto& [index, formula] : formulas) {
      if (!algebra.isSat(algebra.And(leaf->phi, algebra.Not(formula)))) bits.set(index);
    }
    leaf->satisfied_predicates = std::move(bits);
  }
  if (reduce_first) tree->reduce();
  if (dont_cares) {
    tree->reduce_dont_cares(algebra, formulas, algebra.truePredicate(), budget);
    tree->recompute_regions(algebra, algebra.truePredicate());
  }
  return tree;
}

struct Walk {
  Bitset bits;
  std::set<size_t> atoms;  // the atoms tested on the way
  size_t decisions = 0;
};

Walk walk(const Node& tree,
          const ToyQuery& query,
          const AtomLabels& labels,
          uint64_t world) {
  Walk result;
  const Node* node = &tree;
  while (!node->isLeaf()) {
    const size_t atom = labels.index_of.at(node->split_atom);
    result.atoms.insert(atom);
    result.decisions++;
    node = WorldAlgebra::contains(query.atom_formulas[atom], world) ? node->left.get()
                                                                    : node->right.get();
  }
  result.bits = node->satisfied_predicates;
  return result;
}

// Every world gets the right bits, and the leaves' regions are an exact
// partition of the worlds (each world in exactly one leaf, the one it reaches).
void require_exact(const Node& tree,
                   const ToyQuery& query,
                   const AtomLabels& labels,
                   const WorldAlgebra& algebra) {
  std::vector<const Node*> leaves;
  tree.collectLeaves(leaves);
  for (uint64_t world = 0; world < WorldAlgebra::kWorlds; world++) {
    INFO("world " << world);
    const Walk result = walk(tree, query, labels, world);
    REQUIRE(result.bits == query.truth(world, algebra));
    size_t containing = 0;
    for (const Node* leaf : leaves) {
      if (WorldAlgebra::contains(leaf->phi, world)) containing++;
    }
    REQUIRE(containing == 1);
  }
}

// A random query: up to 6 atoms (random world sets, or plain variables so that
// atoms are independent), 2-4 predicates of 1-3 atoms each, Ands and Ors, atoms
// sometimes shared between predicates.
ToyQuery random_query(uint64_t seed) {
  std::mt19937_64 rng(seed);
  auto uniform = [&rng](size_t low, size_t high) {
    return std::uniform_int_distribution<size_t>(low, high)(rng);
  };
  ToyQuery query;
  const size_t atom_count = uniform(2, 6);
  const bool variables = uniform(0, 1) == 0;
  for (size_t i = 0; i < atom_count; i++) {
    query.atom_formulas.push_back(variables ? WorldAlgebra::variable(static_cast<int>(i))
                                            : rng());
  }
  const size_t predicate_count = uniform(2, 4);
  for (size_t p = 0; p < predicate_count; p++) {
    ToyPredicate predicate;
    predicate.is_and = uniform(0, 3) != 0;  // mostly Ands, like the real queries
    const size_t size = uniform(1, 3);
    for (size_t k = 0; k < size; k++)
      predicate.atoms.push_back(uniform(0, atom_count - 1));
    query.predicates.push_back(std::move(predicate));
  }
  return query;
}

// The same query as a compiled CEQL query presents it to the tree: every
// predicate owns its atoms (the same condition written twice is two atom
// objects, with the same formula), and the atoms come in the order
// MintermTreeEvaluator refines them by default, as discovered: predicate by
// predicate, left to right.
//
// Item 36's guarantee needs both. With an atom SHARED by two predicates it can
// fail: for q = c AND a, p = b AND a (order c, a, b), a world with c and b
// false makes the baseline skip a in both, but the tree reaches a while p is
// still undecided (b is not tested yet) and tests it.
ToyQuery owned_atoms_in_discovery_order(const ToyQuery& query) {
  ToyQuery ordered;
  for (const ToyPredicate& predicate : query.predicates) {
    ToyPredicate renamed{predicate.is_and, {}};
    for (size_t atom : predicate.atoms) {
      renamed.atoms.push_back(ordered.atom_formulas.size());
      ordered.atom_formulas.push_back(query.atom_formulas[atom]);
    }
    ordered.predicates.push_back(std::move(renamed));
  }
  return ordered;
}

// The taxis q1 shape, on the toy worlds: pickup is variables 0-1 (00 = any
// other zone, 01/10/11 = zones A/B/C), dropoff is variables 2-3 likewise
// (zones D/E/F). Three predicates `pickup = A AND dropoff = D`, `pickup = B
// AND dropoff = E`, `pickup = C AND dropoff = F`; atoms in discovery order.
ToyQuery taxis_shaped() {
  auto equals = [](int low_variable, uint64_t value) {
    uint64_t mask = 0;
    for (uint64_t world = 0; world < WorldAlgebra::kWorlds; world++) {
      if (((world >> low_variable) & 3) == value) mask |= uint64_t{1} << world;
    }
    return mask;
  };
  ToyQuery query;
  for (uint64_t zone = 1; zone <= 3; zone++) {
    query.atom_formulas.push_back(equals(0, zone));  // pickup
    query.atom_formulas.push_back(equals(2, zone));  // dropoff
  }
  query.predicates = {{true, {0, 1}}, {true, {2, 3}}, {true, {4, 5}}};
  return query;
}

// A world where neither the pickup nor the dropoff is one of the zones: the
// typical trip.
constexpr uint64_t kTypicalWorld = 0;

// An algebra that cannot decide anything through trySat (as Z3's "unknown").
class UndecidedAlgebra : public WorldAlgebra {
 public:
  std::optional<bool> trySat(const uint64_t& /*p*/) const override {
    return std::nullopt;
  }
};

// Undecided (trySat = nullopt) about every satisfiable formula except the
// conjunctions of atom literals ("cubes", e.g. a AND NOT b), which is what the
// regions the tree walks are made of. So the reductions can tell which parts
// of the tree are reachable, but every "does any world contradict this leaf?"
// check that is not trivially unsatisfiable comes back unknown: a reduction
// that took unknown for "no" would remove tests it could not justify.
class CubesOnlyAlgebra : public WorldAlgebra {
 public:
  explicit CubesOnlyAlgebra(const std::vector<uint64_t>& atoms) {
    std::vector<uint64_t> cubes = {truePredicate()};
    for (uint64_t atom : atoms) {
      std::vector<uint64_t> next;
      for (uint64_t cube : cubes) {
        next.push_back(cube);
        next.push_back(cube & atom);
        next.push_back(cube & ~atom);
      }
      cubes = std::move(next);
    }
    cubes_.insert(cubes.begin(), cubes.end());
  }

  std::optional<bool> trySat(const uint64_t& p) const override {
    if (!isSat(p)) return false;
    if (cubes_.contains(p)) return true;
    return std::nullopt;
  }

 private:
  std::set<uint64_t> cubes_;
};

}  // namespace

TEST_CASE("Short-circuit options never change an answer (brute force)",
          "[MintermTreeCore][Optimizations][ShortCircuit]") {
  WorldAlgebra algebra;
  for (uint64_t seed = 0; seed < 300; seed++) {
    const ToyQuery query = random_query(seed);
    const AtomLabels labels(query.atom_formulas.size());
    const size_t off_tests = build(query, labels, algebra, Option::Off)
                               ->internal_node_count();
    for (Option option : {Option::Skip, Option::DontCares, Option::Both}) {
      INFO("seed " << seed << ", option " << static_cast<int>(option));
      auto tree = build(query, labels, algebra, option);
      require_exact(*tree, query, labels, algebra);
      REQUIRE(tree->internal_node_count() <= off_tests);
    }
  }
}

TEST_CASE(
  "Skipping decided atoms never tests an atom the short-circuiting baseline skips",
  "[MintermTreeCore][Optimizations][ShortCircuit]") {
  // Item 36's guarantee, with every predicate owning its atoms and the atoms
  // in discovery order (as compiled queries have them): a world reaches a test
  // only while the atom's predicate is still undecided, so every earlier atom
  // of that predicate has the value that let the baseline go on to this one.
  WorldAlgebra algebra;
  for (uint64_t seed = 0; seed < 300; seed++) {
    const ToyQuery query = owned_atoms_in_discovery_order(random_query(seed));
    const AtomLabels labels(query.atom_formulas.size());
    auto tree = build(query, labels, algebra, Option::Skip);
    for (uint64_t world = 0; world < WorldAlgebra::kWorlds; world++) {
      INFO("seed " << seed << ", world " << world);
      const std::set<size_t> baseline = query.baseline_atoms(world);
      for (size_t atom : walk(*tree, query, labels, world).atoms) {
        REQUIRE(baseline.contains(atom));
      }
    }
  }
}

TEST_CASE("Taxis-shaped query: the typical trip tests 3 atoms instead of 5",
          "[MintermTreeCore][Optimizations][ShortCircuit]") {
  WorldAlgebra algebra;
  const ToyQuery query = taxis_shaped();
  const AtomLabels labels(query.atom_formulas.size());

  auto off = build(query, labels, algebra, Option::Off);
  REQUIRE(walk(*off, query, labels, kTypicalWorld).decisions == 5);

  for (Option option : {Option::Skip, Option::DontCares, Option::Both}) {
    INFO("option " << static_cast<int>(option));
    auto tree = build(query, labels, algebra, option);
    require_exact(*tree, query, labels, algebra);
    const Walk typical = walk(*tree, query, labels, kTypicalWorld);
    REQUIRE(typical.decisions == 3);
    // Only the three pickup tests, exactly what the baseline evaluates.
    REQUIRE(typical.atoms == std::set<size_t>{0, 2, 4});
    REQUIRE(typical.atoms == query.baseline_atoms(kTypicalWorld));
  }
}

TEST_CASE("Don't-care reduction can lengthen the path of an untypical world",
          "[MintermTreeCore][Optimizations][ShortCircuit]") {
  // The trade-off documented in tree.hpp: a trip whose pickup matches nothing
  // but whose dropoff is D used to stop at the "dropoff = D?" test (2 tests);
  // with that test removed it walks the remaining pickup tests (3), still
  // getting the right answer, and still no more than the baseline evaluates.
  WorldAlgebra algebra;
  const ToyQuery query = taxis_shaped();
  const AtomLabels labels(query.atom_formulas.size());
  const uint64_t dropoff_d_world = uint64_t{1} << 2;  // pickup 00, dropoff 01

  auto off = build(query, labels, algebra, Option::Off);
  auto reduced = build(query, labels, algebra, Option::DontCares);
  REQUIRE(walk(*off, query, labels, dropoff_d_world).decisions == 2);
  REQUIRE(walk(*reduced, query, labels, dropoff_d_world).decisions == 3);
  REQUIRE(walk(*reduced, query, labels, dropoff_d_world).atoms.size()
          <= query.baseline_atoms(dropoff_d_world).size());
}

TEST_CASE("Don't-care reduction with no budget removes nothing",
          "[MintermTreeCore][Optimizations][ShortCircuit]") {
  WorldAlgebra algebra;
  const ToyQuery query = taxis_shaped();
  const AtomLabels labels(query.atom_formulas.size());
  const size_t off_tests = build(query, labels, algebra, Option::Off)->internal_node_count();
  auto tree = build(query, labels, algebra, Option::DontCares, /*budget=*/0);
  REQUIRE(tree->internal_node_count() == off_tests);
  require_exact(*tree, query, labels, algebra);
}

TEST_CASE("Undecidable checks keep the tree as it is",
          "[MintermTreeCore][Optimizations][ShortCircuit]") {
  // Z3 may answer "unknown"; the options must then change nothing rather than
  // guess (an unknown treated as "unsatisfiable" would remove needed tests).
  UndecidedAlgebra undecided;
  WorldAlgebra algebra;
  const ToyQuery query = taxis_shaped();
  const AtomLabels labels(query.atom_formulas.size());
  const size_t off_tests = build(query, labels, algebra, Option::Off)->internal_node_count();
  for (Option option : {Option::Skip, Option::DontCares, Option::Both}) {
    INFO("option " << static_cast<int>(option));
    auto tree = build(query, labels, undecided, option);
    REQUIRE(tree->internal_node_count() == off_tests);
    require_exact(*tree, query, labels, algebra);
  }
}

TEST_CASE("Don't-care reduction is exact on a tree that was not reduced first",
          "[MintermTreeCore][Optimizations][ShortCircuit]") {
  // Without reduce() first, a kept child can be a leaf, whose bits the removed
  // node must take over.
  WorldAlgebra algebra;
  for (uint64_t seed = 0; seed < 300; seed++) {
    const ToyQuery query = random_query(seed);
    const AtomLabels labels(query.atom_formulas.size());
    INFO("seed " << seed);
    auto tree = build(query,
                      labels,
                      algebra,
                      Option::DontCares,
                      /*budget=*/1'000'000,
                      /*reduce_first=*/false);
    require_exact(*tree, query, labels, algebra);
  }
}

TEST_CASE("An undecidable leaf check keeps the test (reachability decidable)",
          "[MintermTreeCore][Optimizations][ShortCircuit]") {
  // Unlike UndecidedAlgebra above, the reachability checks are answered here,
  // so the reduction does get to its per-leaf check, and must treat "unknown"
  // as "maybe contradicted".
  WorldAlgebra algebra;
  for (uint64_t seed = 0; seed < 300; seed++) {
    const ToyQuery query = random_query(seed);
    const AtomLabels labels(query.atom_formulas.size());
    const CubesOnlyAlgebra cubes_only(query.atom_formulas);
    for (Option option : {Option::DontCares, Option::Both}) {
      INFO("seed " << seed << ", option " << static_cast<int>(option));
      auto tree = build(query, labels, cubes_only, option);
      require_exact(*tree, query, labels, algebra);
    }
  }
  const ToyQuery query = taxis_shaped();
  const AtomLabels labels(query.atom_formulas.size());
  const CubesOnlyAlgebra cubes_only(query.atom_formulas);
  auto tree = build(query, labels, cubes_only, Option::DontCares);
  require_exact(*tree, query, labels, algebra);
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests::TreeCore
