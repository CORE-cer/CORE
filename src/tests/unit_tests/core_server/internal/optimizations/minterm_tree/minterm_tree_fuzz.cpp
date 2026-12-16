// Randomized differential test: random predicates and random events, with the
// baseline evaluator as the ground truth.
//
// The hand-written tests only cover the cases someone thought of. Here a seeded
// generator builds many predicate sets out of every atom family the translator
// handles (comparisons, attribute vs attribute, linear arithmetic, IN RANGE,
// mixed int/double), the atoms it must leave opaque (regex, string equality,
// double arithmetic, nonlinear products, `%` and `/` by a literal), and
// And/Or/Not around them, for one event type, the other, or both. Each set is then
// evaluated by the baseline and by the minterm tree on random events biased
// towards the values where evaluation is delicate (thresholds and their
// neighbours, zero and negative zero, NaN, infinities, 2^53).
//
// The seeds are fixed, so a failure always reproduces: the failing seed and the
// predicates are printed. Re-run just this test and read the seed from the log.
//
// Values are kept clear of int64_t overflow (signed overflow is undefined
// behaviour in the baseline itself): "narrow" seeds use small ints and may
// contain arithmetic, "wide" seeds use extreme ints (INT64_MIN/MAX, 2^53 and
// its neighbours) but no arithmetic on them.

#include <algorithm>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/evaluation_context.hpp"
#include "core_server/internal/evaluation/physical_predicate/and_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/compare_math_exprs.hpp"
#include "core_server/internal/evaluation/physical_predicate/compare_with_attribute.hpp"
#include "core_server/internal/evaluation/physical_predicate/compare_with_constant.hpp"
#include "core_server/internal/evaluation/physical_predicate/comparison_type.hpp"
#include "core_server/internal/evaluation/physical_predicate/in_range_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/like_predicate/compare_with_regex_strongly_typed.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/addition.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/division.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/modulo.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/multiplication.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/subtraction.hpp"
#include "core_server/internal/evaluation/physical_predicate/not_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/or_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/test_counter.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/leaf_cap_fallback_strategy.hpp"
#include "core_server/internal/optimizations/minterm_tree/minterm_tree_evaluator.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/split_granularity_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "core_server/internal/optimizations/tree_reduction_strategy.hpp"
#include "shared/datatypes/bitset.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "test_support.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/predicate_builders.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests {

namespace {

// Seeds run per test. The default keeps the suite quick; to hunt for bugs set the
// environment variable CORE_MINTERM_FUZZ_SEEDS to a larger number.
constexpr uint64_t kDefaultSeeds = 100;
constexpr int kEventsPerSeed = 150;
// Keeps the build cost of each seed bounded (the tree is built with Z3, which is
// slow in a Debug build); a seed that needs more leaves just exercises the
// direct-evaluation fallback instead.
constexpr size_t kLeafCap = 48;

// Where the attributes of an event type live (see test_support.hpp).
struct Layout {
  std::vector<size_t> ints;
  std::vector<size_t> doubles;
  std::optional<size_t> string;
};

const Layout kEventType0{{kInteger1, kInteger2}, {kDouble1, kDouble2}, kString};
const Layout kEventType1{{0, 1}, {}, std::nullopt};
// Attribute 1 is an int in BOTH event types: the only one an atom that admits
// both types can read.
const Layout kBothTypes{{1}, {}, std::nullopt};

template <typename Make>
Atom with_comparison(Comparison comparison, Make&& make) {
  switch (comparison) {
    case Comparison::EQUALS:
      return make(std::integral_constant<Comparison, Comparison::EQUALS>{});
    case Comparison::GREATER:
      return make(std::integral_constant<Comparison, Comparison::GREATER>{});
    case Comparison::GREATER_EQUALS:
      return make(std::integral_constant<Comparison, Comparison::GREATER_EQUALS>{});
    case Comparison::LESS_EQUALS:
      return make(std::integral_constant<Comparison, Comparison::LESS_EQUALS>{});
    case Comparison::LESS:
      return make(std::integral_constant<Comparison, Comparison::LESS>{});
    case Comparison::NOT_EQUALS:
      break;
  }
  return make(std::integral_constant<Comparison, Comparison::NOT_EQUALS>{});
}

class RandomWorkload {
 public:
  RandomWorkload(uint64_t seed, bool wide) : rng_(seed), wide_(wide) {
    if (wide_) {
      int_pool_ = {kInt64Min,
                   -k2p53 - 1,
                   -k2p53,
                   -2,
                   -1,
                   0,
                   1,
                   2,
                   5,
                   k2p53 - 1,
                   k2p53,
                   k2p53 + 1,
                   kInt64Max};
    } else {
      for (int64_t v = -12; v <= 12; v++) int_pool_.push_back(v);
    }
    double_pool_ = {-kInf,
                    -kDoubleMax,
                    -2.5,
                    -1.0,
                    -0.0,
                    0.0,
                    5e-324,
                    0.1,
                    0.3,
                    0.5,
                    1.0,
                    2.5,
                    3.0,
                    1e16,
                    9007199254740992.0,
                    9007199254740994.0,
                    std::nextafter(0.5, 1.0),
                    std::nextafter(0.5, 0.0),
                    kDoubleMax,
                    kInf,
                    kNaN};
    strings_ = {"", "a", "ab", "abc", "b", "ba"};
  }

  std::vector<Atom> predicates() {
    std::vector<Atom> out;
    int count = uniform(2, 5);
    for (int i = 0; i < count; i++) out.push_back(random_predicate());
    return out;
  }

  Types::EventWrapper event() {
    // Draws are made one by one: function arguments have no defined order.
    if (chance(60)) {
      std::string text = pick(strings_);
      int64_t integer1 = pick(int_pool_);
      int64_t integer2 = pick(int_pool_);
      double double1 = pick(double_pool_);
      double double2 = pick(double_pool_);
      return make_event_type_1(text, integer1, integer2, double1, double2);
    }
    int64_t integer1 = pick(int_pool_);
    int64_t integer2 = pick(int_pool_);
    return make_event_type_2(integer1, integer2);
  }

 private:
  std::mt19937_64 rng_;
  bool wide_;
  std::vector<int64_t> int_pool_;
  std::vector<double> double_pool_;
  std::vector<std::string> strings_;

  int uniform(int low, int high) {
    return std::uniform_int_distribution<int>(low, high)(rng_);
  }

  bool chance(int percent) { return uniform(0, 99) < percent; }

  template <typename T>
  const T& pick(const std::vector<T>& pool) {
    return pool[static_cast<size_t>(uniform(0, static_cast<int>(pool.size()) - 1))];
  }

  size_t pick_position(const std::vector<size_t>& positions) { return pick(positions); }

  Comparison random_comparison() {
    static const std::vector<Comparison> all = {Comparison::EQUALS,
                                                Comparison::GREATER,
                                                Comparison::GREATER_EQUALS,
                                                Comparison::LESS_EQUALS,
                                                Comparison::LESS,
                                                Comparison::NOT_EQUALS};
    return pick(all);
  }

  int64_t int_literal_value() { return pick(int_pool_); }

  double double_literal_value() {
    // Non-finite literals are rare: they make the atom opaque.
    double value = pick(double_pool_);
    if (!std::isfinite(value) && !chance(20)) return 0.5;
    return value;
  }

  // ---- expressions -----------------------------------------------------------

  // Small linear int expression: attribute/literal leaves, + and -, and * by a
  // literal. Only used in narrow seeds (values small, so nothing overflows).
  Expr<int64_t> int_expr(const Layout& layout, int depth) {
    if (depth == 0 || chance(40)) {
      if (chance(70)) return attribute<int64_t>(pick_position(layout.ints));
      return literal<int64_t>(uniform(-4, 6));
    }
    switch (uniform(0, 2)) {
      case 0: {
        Expr<int64_t> left = int_expr(layout, depth - 1);
        Expr<int64_t> right = int_expr(layout, depth - 1);
        return node<CEA::Addition, int64_t>(std::move(left), std::move(right));
      }
      case 1: {
        Expr<int64_t> left = int_expr(layout, depth - 1);
        Expr<int64_t> right = int_expr(layout, depth - 1);
        return node<CEA::Subtraction, int64_t>(std::move(left), std::move(right));
      }
      default: {
        Expr<int64_t> factor = literal<int64_t>(uniform(-3, 4));
        Expr<int64_t> other = int_expr(layout, depth - 1);
        return node<CEA::Multiplication, int64_t>(std::move(factor), std::move(other));
      }
    }
  }

  Expr<int64_t> int_leaf(const Layout& layout) {
    if (chance(60)) return attribute<int64_t>(pick_position(layout.ints));
    return literal<int64_t>(int_literal_value());
  }

  Expr<double> double_leaf(const Layout& layout) {
    if (chance(60)) return attribute<double>(pick_position(layout.doubles));
    return literal<double>(double_literal_value());
  }

  // ---- atoms -----------------------------------------------------------------

  Atom random_atom(const std::set<uint64_t>& types, const Layout& layout) {
    while (true) {
      switch (uniform(0, 12)) {
        case 0:  // int attribute vs literal
          return with_comparison(random_comparison(), [&](auto comparison) -> Atom {
            size_t position = pick_position(layout.ints);
            int64_t threshold = int_literal_value();
            return std::make_unique<
              CEA::CompareWithConstant<decltype(comparison)::value, int64_t>>(types,
                                                                              position,
                                                                              threshold);
          });
        case 1:  // double attribute vs literal
          if (layout.doubles.empty()) continue;
          return with_comparison(random_comparison(), [&](auto comparison) -> Atom {
            size_t position = pick_position(layout.doubles);
            double threshold = double_literal_value();
            return std::make_unique<
              CEA::CompareWithConstant<decltype(comparison)::value, double>>(types,
                                                                             position,
                                                                             threshold);
          });
        case 2:  // int attribute vs int attribute
          if (layout.ints.size() < 2) continue;
          return with_comparison(random_comparison(), [&](auto comparison) -> Atom {
            return std::make_unique<
              CEA::CompareWithAttribute<decltype(comparison)::value, int64_t, int64_t>>(
              types, layout.ints[0], layout.ints[1]);
          });
        case 3:  // double attribute vs double attribute
          if (layout.doubles.size() < 2) continue;
          return with_comparison(random_comparison(), [&](auto comparison) -> Atom {
            return std::make_unique<
              CEA::CompareWithAttribute<decltype(comparison)::value, double, double>>(
              types, layout.doubles[0], layout.doubles[1]);
          });
        case 4:  // int vs double attribute, either order (int converts to double)
          if (layout.doubles.empty()) continue;
          return with_comparison(random_comparison(), [&](auto comparison) -> Atom {
            constexpr Comparison C = decltype(comparison)::value;
            bool int_first = chance(50);
            size_t int_position = pick_position(layout.ints);
            size_t double_position = pick_position(layout.doubles);
            if (int_first) {
              return std::make_unique<CEA::CompareWithAttribute<C, int64_t, double>>(
                types, int_position, double_position);
            }
            return std::make_unique<CEA::CompareWithAttribute<C, double, int64_t>>(
              types, double_position, int_position);
          });
        case 5:  // linear int arithmetic (narrow seeds only)
          if (wide_) continue;
          return with_comparison(random_comparison(), [&](auto comparison) -> Atom {
            Expr<int64_t> left = int_expr(layout, 2);
            Expr<int64_t> right = int_expr(layout, 1);
            return std::make_unique<
              CEA::CompareMathExprs<decltype(comparison)::value, int64_t>>(types,
                                                                           std::move(left),
                                                                           std::move(
                                                                             right));
          });
        case 6:  // double attribute/literal math expression
          if (layout.doubles.empty()) continue;
          return with_comparison(random_comparison(), [&](auto comparison) -> Atom {
            Expr<double> left = double_leaf(layout);
            Expr<double> right = double_leaf(layout);
            return std::make_unique<
              CEA::CompareMathExprs<decltype(comparison)::value, double>>(types,
                                                                          std::move(left),
                                                                          std::move(right));
          });
        case 7:  // an int attribute used inside a double expression
          if (layout.doubles.empty()) continue;
          return with_comparison(random_comparison(), [&](auto comparison) -> Atom {
            Expr<double> left = attribute<double, int64_t>(pick_position(layout.ints));
            Expr<double> right = double_leaf(layout);
            return std::make_unique<
              CEA::CompareMathExprs<decltype(comparison)::value, double>>(types,
                                                                          std::move(left),
                                                                          std::move(right));
          });
        case 8: {  // IN RANGE over ints
          Expr<int64_t> value = int_leaf(layout);
          Expr<int64_t> lower = int_leaf(layout);
          Expr<int64_t> upper = int_leaf(layout);
          return std::make_unique<CEA::InRangePredicate<int64_t>>(types,
                                                                  std::move(value),
                                                                  std::move(lower),
                                                                  std::move(upper));
        }
        case 9:  // IN RANGE over doubles
          if (layout.doubles.empty()) continue;
          {
            Expr<double> value = double_leaf(layout);
            Expr<double> lower = double_leaf(layout);
            Expr<double> upper = double_leaf(layout);
            return std::make_unique<CEA::InRangePredicate<double>>(types,
                                                                   std::move(value),
                                                                   std::move(lower),
                                                                   std::move(upper));
          }
        case 10:  // opaque: regex or string equality
          if (!layout.string.has_value() || types.size() != 1) continue;
          if (chance(50)) {
            return std::make_unique<CEA::CompareWithRegexStronglyTyped>(
              *types.begin(), *layout.string, std::string(chance(50) ? "^a" : "b$"));
          }
          return string_equals(types, chance(50) ? "a" : "ab");
        case 11:  // opaque: arithmetic on doubles (IEEE rounding differs from reals)
          if (layout.doubles.empty()) continue;
          return with_comparison(random_comparison(), [&](auto comparison) -> Atom {
            size_t position = pick_position(layout.doubles);
            double compared_with = pick(double_pool_);
            return std::make_unique<
              CEA::CompareMathExprs<decltype(comparison)::value, double>>(
              types,
              node<CEA::Addition, double>(attribute<double>(position),
                                          literal<double>(0.1)),
              literal<double>(compared_with));
          });
        default:  // opaque but evaluable: nonlinear product, or % and / by a literal
          if (wide_) continue;
          return with_comparison(random_comparison(), [&](auto comparison) -> Atom {
            constexpr Comparison C = decltype(comparison)::value;
            int shape = uniform(0, 2);
            size_t position = pick_position(layout.ints);
            size_t other_position = pick_position(layout.ints);
            int divisor = uniform(2, 7);
            int64_t compared_with = uniform(-2, 9);
            switch (shape) {
              case 0:
                return std::make_unique<CEA::CompareMathExprs<C, int64_t>>(
                  types,
                  node<CEA::Multiplication, int64_t>(attribute<int64_t>(position),
                                                     attribute<int64_t>(other_position)),
                  literal<int64_t>(compared_with));
              case 1:
                return std::make_unique<CEA::CompareMathExprs<C, int64_t>>(
                  types,
                  node<CEA::Modulo, int64_t>(attribute<int64_t>(position),
                                             literal<int64_t>(divisor)),
                  literal<int64_t>(compared_with));
              default:
                return std::make_unique<CEA::CompareMathExprs<C, int64_t>>(
                  types,
                  node<CEA::Division, int64_t>(attribute<int64_t>(position),
                                               literal<int64_t>(divisor)),
                  literal<int64_t>(compared_with));
            }
          });
      }
    }
  }

  // ---- predicates ------------------------------------------------------------

  // An And/Or/Not tree in which every node admits the same event types (as the
  // CEQL visitors build them).
  Atom random_tree(const std::set<uint64_t>& types, const Layout& layout, int depth) {
    if (depth == 0 || chance(45)) return random_atom(types, layout);
    auto children = [&](int count) {
      std::vector<Atom> out;
      for (int i = 0; i < count; i++)
        out.push_back(random_tree(types, layout, depth - 1));
      return out;
    };
    switch (uniform(0, 2)) {
      case 0:
        return std::make_unique<CEA::AndPredicate>(types, children(uniform(2, 3)));
      case 1:
        return std::make_unique<CEA::OrPredicate>(types, children(uniform(2, 3)));
      default:
        return std::make_unique<CEA::NotPredicate>(types,
                                                   random_tree(types, layout, depth - 1));
    }
  }

  Atom random_predicate() {
    switch (uniform(0, 8)) {
      case 0:
      case 1:
      case 2:
      case 3:
        return random_tree({0}, kEventType0, 2);
      case 4:
      case 5:
        return random_tree({1}, kEventType1, 2);
      case 6:
        return random_tree({0, 1}, kBothTypes, 2);
      default: {
        // An Or across both event types: each child only admits one of them, so
        // the Or's per-child gating decides which side runs for an event.
        std::vector<Atom> sides;
        sides.push_back(random_tree({0}, kEventType0, 1));
        sides.push_back(random_tree({1}, kEventType1, 1));
        return std::make_unique<CEA::OrPredicate>(std::set<uint64_t>{0, 1},
                                                  std::move(sides));
      }
    }
  }
};

}  // namespace

static uint64_t seeds_to_run() {
  // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any thread starts
  const char* requested = std::getenv("CORE_MINTERM_FUZZ_SEEDS");
  if (requested == nullptr) return kDefaultSeeds;
  return std::strtoull(requested, nullptr, 10);
}

TEST_CASE("Random predicates and events give the baseline's bitsets",
          "[MintermTreeEvaluator][Optimizations][Fuzz]") {
  const uint64_t kSeeds = seeds_to_run();
  size_t seeds_with_a_split_tree = 0;
  size_t seeds_that_fell_back = 0;

  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    bool wide = seed % 4 == 3;
    RandomWorkload workload(seed, wide);
    ParityChecker parity(workload.predicates(), kLeafCap);

    INFO("seed " << seed << (wide ? " (wide ints)" : " (narrow ints)"));
    INFO("predicates:\n" << parity.baseline.to_string());

    for (int i = 0; i < kEventsPerSeed; i++) {
      auto event = workload.event();
      parity.check(event, "random event #" + std::to_string(i));
    }

    if (parity.minterm.debug_leaf_count(0) > 2 || parity.minterm.debug_leaf_count(1) > 2) {
      seeds_with_a_split_tree++;
    }
    if (parity.minterm.uses_direct_evaluation(0)
        || parity.minterm.uses_direct_evaluation(1)) {
      seeds_that_fell_back++;
    }
  }

  // The generator must exercise BOTH paths, or the test proves little: most
  // seeds build a tree that splits more than once, and some go over the leaf
  // cap and use the direct-evaluation fallback (which must also match).
  INFO("seeds with a tree of more than two leaves: "
       << seeds_with_a_split_tree
       << ", seeds with a direct-evaluation fallback: " << seeds_that_fell_back);
  if (kSeeds >= 50) {  // too few seeds say nothing about the mix
    REQUIRE(seeds_with_a_split_tree >= kSeeds / 2);
    REQUIRE(seeds_that_fell_back > 0);
    REQUIRE(seeds_that_fell_back < kSeeds);
  }
}

TEST_CASE("Random predicates and events give the baseline's bitsets in every tree layout",
          "[MintermTreeEvaluator][Optimizations][Fuzz][Layout]") {
  // The same random workloads as above, walked through each TreeLayoutStrategy
  // (backlog item 26). A layout may only change how the tree is walked: every
  // one must give the baseline's bitset and take the pointer tree's number of
  // decisions. A quarter of the seeds, so the four layouts together cost about
  // as much as the test above.
  const uint64_t kSeeds = std::max<uint64_t>(1, seeds_to_run() / 4);
  const TreeLayoutStrategy kLayouts[] = {TreeLayoutStrategy::PointerDirectEval,
                                         TreeLayoutStrategy::ArrayCompact,
                                         TreeLayoutStrategy::ArrayImplicit,
                                         TreeLayoutStrategy::PointerBranch};
  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    bool wide = seed % 4 == 3;
    RandomWorkload workload(seed, wide);
    ParityChecker parity(workload.predicates(), kLeafCap);
    std::vector<std::unique_ptr<MintermTreeEvaluator>> layouts;
    for (TreeLayoutStrategy layout : kLayouts) {
      layouts.push_back(
        std::make_unique<MintermTreeEvaluator>(parity.baseline.predicates,
                                               kLeafCap,
                                               AtomOrderingStrategy::AsDiscovered,
                                               StringEqualityStrategy::Opaque,
                                               layout));
    }

    INFO("seed " << seed << (wide ? " (wide ints)" : " (narrow ints)"));
    INFO("predicates:\n" << parity.baseline.to_string());
    for (int i = 0; i < kEventsPerSeed; i++) {
      auto event = workload.event();
      INFO("random event #" << i);
      Bitset expected = parity.baseline(event);
      size_t pointer_steps = parity.minterm.debug_path_length(event);
      REQUIRE(parity.minterm(event) == expected);
      for (size_t l = 0; l < layouts.size(); l++) {
        INFO("layout #" << l << ": " << layouts[l]->describe());
        REQUIRE((*layouts[l])(event) == expected);
        REQUIRE(layouts[l]->debug_path_length(event) == pointer_steps);
      }
    }
  }
}

TEST_CASE("Random predicates written twice give the baseline's bitsets with merging",
          "[MintermTreeEvaluator][Optimizations][Fuzz][Merge]") {
  // OpaqueAtomMergingStrategy::StructurallyIdentical (backlog item 33) on
  // queries that repeat every predicate: two workloads with the same seed build
  // the same predicates as separate objects, and the query lists both copies.
  // Merging must keep the baseline's bitsets, and - since every copy is then
  // already decided by the original - the tree must be exactly as large as the
  // tree of the original predicates alone. Unmerged, each repeated opaque atom
  // would double the tree instead.
  const uint64_t kSeeds = std::max<uint64_t>(1, seeds_to_run() / 2);
  constexpr auto kMerge = OpaqueAtomMergingStrategy::StructurallyIdentical;
  size_t seeds_with_merges = 0;
  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    bool wide = seed % 4 == 3;
    RandomWorkload workload(seed, wide);
    RandomWorkload twin(seed, wide);  // same draws, so the same predicates
    std::vector<Atom> once = workload.predicates();
    std::vector<Atom> twice = twin.predicates();

    // The originals alone, merged (they may repeat an atom themselves).
    MintermTreeEvaluator single(
      Evaluation::PredicateEvaluator(RandomWorkload(seed, wide).predicates()).predicates,
      kLeafCap,
      AtomOrderingStrategy::AsDiscovered,
      StringEqualityStrategy::Opaque,
      TreeLayoutStrategy::Pointer,
      kMerge);

    for (Atom& copy : twice) once.push_back(std::move(copy));
    ParityChecker parity(std::move(once),
                         kLeafCap,
                         AtomOrderingStrategy::AsDiscovered,
                         StringEqualityStrategy::Opaque,
                         TreeLayoutStrategy::Pointer,
                         kMerge);

    INFO("seed " << seed << (wide ? " (wide ints)" : " (narrow ints)"));
    INFO("predicates:\n" << parity.baseline.to_string());
    INFO("doubled: " << parity.minterm.describe());
    INFO("single:  " << single.describe());
    if (parity.minterm.describe().find("(0 merged)") == std::string::npos) {
      seeds_with_merges++;
    }
    for (Types::UniqueEventTypeId type : {0, 1}) {
      INFO("event type " << type);
      REQUIRE(parity.minterm.uses_direct_evaluation(type)
              == single.uses_direct_evaluation(type));
      REQUIRE(parity.minterm.debug_leaf_count(type) == single.debug_leaf_count(type));
    }
    for (int i = 0; i < kEventsPerSeed; i++) {
      auto event = workload.event();
      parity.check(event, "random event #" + std::to_string(i));
    }
  }
  INFO("seeds where an opaque atom was merged: " << seeds_with_merges);
  if (kSeeds >= 25) REQUIRE(seeds_with_merges >= kSeeds / 4);
}

// ---------------------------------------------------------------------------
// Random weakly typed CEQL
// ---------------------------------------------------------------------------

namespace {

// Random FILTER clauses written on aliases (`X[...]`, `Y[...]`): weakly typed
// predicates, whose attributes are found by name for each event type. They go
// through the real CEQL parser and visitors, so the physical predicates are the
// ones the engine builds. Literals are non-negative (CEQL has no unary minus);
// values that need a negative number come from events and from subtraction.
class RandomWeakFilter {
 public:
  explicit RandomWeakFilter(uint64_t seed) : rng_(seed) {}

  // One to three predicates joined by AND, e.g.  X[Integer1 + 2 > Integer2] AND Y[...]
  std::string filter() {
    std::string out;
    int count = uniform(1, 3);
    for (int i = 0; i < count; i++) {
      if (i > 0) out += " AND ";
      out += (chance(70) ? "X[" : "Y[") + condition() + "]";
    }
    return out;
  }

  Types::EventWrapper event() {
    if (chance(60)) {
      int64_t integer1 = uniform(-3, 14);
      int64_t integer2 = uniform(-3, 14);
      double double1 = pick(doubles_);
      double double2 = pick(doubles_);
      return make_event_type_1("s", integer1, integer2, double1, double2);
    }
    int64_t integer1 = uniform(-3, 14);
    int64_t integer2 = uniform(-3, 14);
    return make_event_type_2(integer1, integer2);
  }

 private:
  std::mt19937_64 rng_;
  const std::vector<double> doubles_ =
    {-kInf, -2.5, -0.0, 0.0, 0.1, 0.5, 1.5, 2.5, 3.0, kInf, kNaN};

  int uniform(int low, int high) {
    return std::uniform_int_distribution<int>(low, high)(rng_);
  }

  bool chance(int percent) { return uniform(0, 99) < percent; }

  template <typename T>
  const T& pick(const std::vector<T>& pool) {
    return pool[static_cast<size_t>(uniform(0, static_cast<int>(pool.size()) - 1))];
  }

  std::string comparison() {
    static const std::vector<std::string> all = {"=", "!=", "<", "<=", ">", ">="};
    return pick(all);
  }

  std::string int_attribute() { return chance(50) ? "Integer1" : "Integer2"; }

  std::string double_attribute() { return chance(50) ? "Double1" : "Double2"; }

  std::string double_literal() {
    static const std::vector<std::string> all = {"0.5", "1.5", "2.5", "3.0", "0.1"};
    return pick(all);
  }

  // Integer expressions the translator handles (+, - and * by a literal) mixed with
  // the plain attribute or number.
  std::string int_expression() {
    switch (uniform(0, 4)) {
      case 0:
        return int_attribute();
      case 1:
        return std::to_string(uniform(0, 12));
      case 2:
        return "(" + int_attribute() + " + " + std::to_string(uniform(0, 6)) + ")";
      case 3:
        return "(" + int_attribute() + " - " + int_attribute() + ")";
      default:
        return "(" + int_attribute() + " * " + std::to_string(uniform(2, 4)) + ")";
    }
  }

  std::string atom() {
    switch (uniform(0, 9)) {
      case 0:
        return int_attribute() + " " + comparison() + " " + std::to_string(uniform(0, 12));
      case 1: {  // the literal on the left (item 55 mirrors the operator)
        std::string literal = std::to_string(uniform(0, 12));
        std::string op = comparison();
        return literal + " " + op + " " + int_attribute();
      }
      case 2:
        return int_expression() + " " + comparison() + " " + int_expression();
      case 3:
        return double_attribute() + " " + comparison() + " " + double_literal();
      case 4:
        return double_attribute() + " " + comparison() + " " + double_attribute();
      case 5:  // an int against a double: the int is converted
        return int_attribute() + " " + comparison() + " " + double_attribute();
      case 6:
        return int_attribute() + " IN RANGE (" + std::to_string(uniform(0, 5)) + ", "
               + std::to_string(uniform(3, 12)) + ")";
      case 7:
        return double_attribute() + " IN RANGE (" + double_literal() + ", "
               + double_literal() + ")";
      case 8:  // not modeled: division and modulo by a literal
        return int_attribute() + (chance(50) ? " / " : " % ")
               + std::to_string(uniform(2, 5)) + " " + comparison() + " "
               + std::to_string(uniform(0, 4));
      default:  // not modeled: arithmetic on doubles
        return "(" + double_attribute() + " + " + double_literal() + ") " + comparison()
               + " " + double_literal();
    }
  }

  std::string condition() {
    switch (uniform(0, 4)) {
      case 0:
        return atom() + " OR " + atom();
      case 1:
        return atom() + " AND " + atom();
      case 2:
        return "NOT(" + atom() + ")";
      case 3:
        return "NOT(" + atom() + " OR " + atom() + ")";
      default:
        return atom();
    }
  }
};

}  // namespace

TEST_CASE("Random weakly typed CEQL filters give the baseline's bitsets",
          "[MintermTreeEvaluator][Optimizations][Fuzz][Weak]") {
  const uint64_t kSeeds = seeds_to_run();
  size_t seeds_fully_modeled = 0;
  size_t seeds_with_a_split_tree = 0;

  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    RandomWeakFilter generator(seed);
    std::string filter = generator.filter();
    INFO("seed " << seed << ", filter: " << filter);
    CeqlParityChecker parity(filter);

    for (int i = 0; i < 100; i++) {
      auto event = generator.event();
      parity.check(event, "random event #" + std::to_string(i));
    }

    if (parity.checker.minterm.describe().find("atoms (0 opaque)") != std::string::npos) {
      seeds_fully_modeled++;
    }
    if (parity.checker.minterm.debug_leaf_count(0) > 2
        || parity.checker.minterm.debug_leaf_count(1) > 2) {
      seeds_with_a_split_tree++;
    }
  }

  // The generator must exercise the new path: many filters are entirely modeled
  // (no opaque atom), and most build trees that split more than once.
  INFO("fully modeled: " << seeds_fully_modeled
                         << ", split trees: " << seeds_with_a_split_tree);
  if (kSeeds >= 50) {
    REQUIRE(seeds_fully_modeled >= kSeeds / 8);
    REQUIRE(seeds_with_a_split_tree >= kSeeds / 2);
  }
}

TEST_CASE(
  "Random weakly typed CEQL filters give the baseline's bitsets with every switch",
  "[MintermTreeEvaluator][Optimizations][Fuzz][Weak][Specialize][Lit]") {
  // The same filters with every engine switch on (items 18, 35, 8 and 55), cycling
  // through the layouts. check() compares the original baseline (no switch)
  // with the improved baseline and with the tree, through operator() and
  // evaluate().
  const uint64_t kSeeds = seeds_to_run();
  constexpr TreeLayoutStrategy kLayouts[] = {TreeLayoutStrategy::PointerDirectEval,
                                             TreeLayoutStrategy::Pointer,
                                             TreeLayoutStrategy::ArrayCompact,
                                             TreeLayoutStrategy::ArrayImplicit,
                                             TreeLayoutStrategy::PointerBranch};
  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    RandomWeakFilter generator(seed);
    std::string filter = generator.filter();
    INFO("seed " << seed << ", filter: " << filter);
    Evaluation::EngineSwitches switches;
    switches.specialize_weak_attributes = true;
    switches.bitset_by_reference = true;
    switches.fold_type_checks = seed % 3 != 0;  // also without folding
    // Item 55 on half of the seeds, independently of folding.
    switches.inline_literal_comparisons = (seed / 3) % 2 == 0;
    CeqlParityChecker parity(filter,
                             process_catalog,
                             StringEqualityStrategy::Opaque,
                             seed % 2 == 0
                               ? OpaqueAtomMergingStrategy::StructurallyIdentical
                               : OpaqueAtomMergingStrategy::Off,
                             kLayouts[seed % 4],
                             switches);
    for (int i = 0; i < 100; i++) {
      auto event = generator.event();
      parity.check(event, "random event #" + std::to_string(i));
    }
  }
}

TEST_CASE("Random predicates give the baseline's bitsets with every short-circuit option",
          "[MintermTreeEvaluator][Optimizations][Fuzz][ShortCircuit]") {
  // ShortCircuitStrategy (backlog items 36, 38) on the random workloads, which
  // nest And/Or/Not: each option, cycling through the layouts, must give the
  // baseline's bitset for every event. Neither option promises fewer decisions
  // than today's tree for EVERY event (a test either one removes can be the one
  // that let an untypical event stop early), so only "some events got shorter
  // paths" is required, to show the options are exercised.
  const uint64_t kSeeds = seeds_to_run();
  constexpr ShortCircuitStrategy kOptions[] = {ShortCircuitStrategy::SkipDecidedAtoms,
                                               ShortCircuitStrategy::DontCareReduction,
                                               ShortCircuitStrategy::Both};
  constexpr TreeLayoutStrategy kLayouts[] = {TreeLayoutStrategy::PointerDirectEval,
                                             TreeLayoutStrategy::Pointer,
                                             TreeLayoutStrategy::ArrayCompact,
                                             TreeLayoutStrategy::ArrayImplicit,
                                             TreeLayoutStrategy::PointerBranch};
  size_t seeds_where_a_test_went = 0;
  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    bool wide = seed % 4 == 3;
    RandomWorkload workload(seed, wide);
    ParityChecker parity(workload.predicates(), kLeafCap);
    std::vector<std::unique_ptr<MintermTreeEvaluator>> options;
    for (ShortCircuitStrategy option : kOptions) {
      options.push_back(
        std::make_unique<MintermTreeEvaluator>(parity.baseline.predicates,
                                               kLeafCap,
                                               AtomOrderingStrategy::AsDiscovered,
                                               StringEqualityStrategy::Opaque,
                                               kLayouts[seed % 4],
                                               OpaqueAtomMergingStrategy::Off,
                                               Evaluation::EvaluationContext{},
                                               option));
    }

    INFO("seed " << seed << (wide ? " (wide ints)" : " (narrow ints)"));
    INFO("predicates:\n" << parity.baseline.to_string());
    bool shorter = false;
    for (int i = 0; i < kEventsPerSeed; i++) {
      auto event = workload.event();
      INFO("random event #" << i);
      Bitset expected = parity.baseline(event);
      const size_t off_steps = parity.minterm.debug_path_length(event);
      for (size_t o = 0; o < options.size(); o++) {
        INFO("option #" << o << ": " << options[o]->describe());
        REQUIRE((*options[o])(event) == expected);
        if (options[o]->debug_path_length(event) < off_steps) shorter = true;
      }
    }
    if (shorter) seeds_where_a_test_went++;
  }
  // The options must actually do something on these workloads.
  INFO("seeds where some event took fewer decisions: " << seeds_where_a_test_went);
  if (kSeeds >= 50) REQUIRE(seeds_where_a_test_went >= kSeeds / 10);
}

TEST_CASE("Random predicates give the baseline's bitsets split on whole predicates",
          "[MintermTreeEvaluator][Optimizations][Fuzz][Split]") {
  // Backlog item 6 on the random workloads (nested And/Or/Not, Ors across event
  // types, guarded divisions): Predicates and Hybrid, with a short-circuit
  // option, a layout and an atom ordering drawn from the seed, must give the
  // baseline's bitset for every event. With Predicates, no event may evaluate
  // more atoms than the baseline (debug_path_tests against debug_tests): each
  // test is one predicate evaluated as the baseline does, and an event meets
  // only some of them. Some seeds must actually test a compound predicate
  // whole.
  const uint64_t kSeeds = seeds_to_run();
  constexpr ShortCircuitStrategy kOptions[] = {ShortCircuitStrategy::Off,
                                               ShortCircuitStrategy::SkipDecidedAtoms,
                                               ShortCircuitStrategy::DontCareReduction,
                                               ShortCircuitStrategy::Both};
  constexpr TreeLayoutStrategy kLayouts[] = {TreeLayoutStrategy::PointerBranch,
                                             TreeLayoutStrategy::PointerDirectEval,
                                             TreeLayoutStrategy::Pointer,
                                             TreeLayoutStrategy::ArrayCompact,
                                             TreeLayoutStrategy::ArrayImplicit};
  size_t seeds_with_compound_tests = 0;
  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    bool wide = seed % 4 == 3;
    RandomWorkload workload(seed, wide);
    ParityChecker parity(workload.predicates(), kLeafCap);
    const ShortCircuitStrategy option = kOptions[seed % 4];
    const TreeLayoutStrategy layout = kLayouts[(seed / 4) % 5];
    const AtomOrderingStrategy ordering = seed % 3 == 0
                                            ? AtomOrderingStrategy::MostSharedAttributesFirst
                                            : AtomOrderingStrategy::AsDiscovered;
    auto make = [&](SplitGranularity granularity) {
      return std::make_unique<MintermTreeEvaluator>(parity.baseline.predicates,
                                                    kLeafCap,
                                                    ordering,
                                                    StringEqualityStrategy::Opaque,
                                                    layout,
                                                    OpaqueAtomMergingStrategy::Off,
                                                    Evaluation::EvaluationContext{},
                                                    option,
                                                    0,
                                                    EqualitySwitchKeys::All,
                                                    nullptr,
                                                    granularity);
    };
    auto whole = make(SplitGranularity::Predicates);
    auto hybrid = make(SplitGranularity::Hybrid);

    INFO("seed " << seed << (wide ? " (wide ints)" : " (narrow ints)"));
    INFO("predicates:\n" << parity.baseline.to_string());
    INFO("predicates: " << whole->describe());
    INFO("hybrid: " << hybrid->describe());
    if (whole->describe().find("(0 compound") == std::string::npos) {
      seeds_with_compound_tests++;
    }
    CEA::TestCounter counter;
    for (int i = 0; i < kEventsPerSeed; i++) {
      auto event = workload.event();
      INFO("random event #" << i);
      Bitset expected = parity.baseline(event);
      REQUIRE((*whole)(event) == expected);
      REQUIRE((*hybrid)(event) == expected);
      const size_t tree = whole->debug_path_tests(event, counter).tests;
      const size_t baseline = parity.baseline.debug_tests(event, counter).tests;
      REQUIRE(tree <= baseline);
    }
  }
  INFO("seeds with a compound predicate tested whole: " << seeds_with_compound_tests);
  if (kSeeds >= 50) REQUIRE(seeds_with_compound_tests >= kSeeds / 4);
}

TEST_CASE("Random predicates give the baseline's bitsets when a capped type is retried",
          "[MintermTreeEvaluator][Optimizations][Fuzz][CapFallback]") {
  // Backlog item 65 on the random workloads: with a small leaf cap drawn from
  // the seed, LeafCapFallback::Predicates rebuilds a type over the cap with
  // whole-predicate tests. Both fallbacks (Direct, Predicates), with a
  // short-circuit option, a layout and a split granularity (Atoms or Hybrid)
  // drawn from the seed, must give the baseline's bitset for every event, and
  // a retried type must keep item 6's guarantee (no event evaluates more atoms
  // than the baseline). Some seeds must actually retry a type.
  const uint64_t kSeeds = seeds_to_run();
  constexpr size_t kCaps[] = {2, 4, 8, 16};
  constexpr ShortCircuitStrategy kOptions[] = {ShortCircuitStrategy::Off,
                                               ShortCircuitStrategy::SkipDecidedAtoms,
                                               ShortCircuitStrategy::DontCareReduction,
                                               ShortCircuitStrategy::Both};
  constexpr TreeLayoutStrategy kLayouts[] = {TreeLayoutStrategy::PointerBranch,
                                             TreeLayoutStrategy::PointerDirectEval,
                                             TreeLayoutStrategy::Pointer,
                                             TreeLayoutStrategy::ArrayCompact,
                                             TreeLayoutStrategy::ArrayImplicit};
  size_t seeds_retried = 0;
  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    bool wide = seed % 4 == 3;
    RandomWorkload workload(seed, wide);
    ParityChecker parity(workload.predicates(), kLeafCap);
    const size_t cap = kCaps[seed % 4];
    const ShortCircuitStrategy option = kOptions[(seed / 4) % 4];
    const TreeLayoutStrategy layout = kLayouts[seed % 5];
    const SplitGranularity granularity = seed % 3 == 0 ? SplitGranularity::Hybrid
                                                       : SplitGranularity::Atoms;
    auto make = [&](LeafCapFallback fallback) {
      return std::make_unique<MintermTreeEvaluator>(parity.baseline.predicates,
                                                    cap,
                                                    AtomOrderingStrategy::AsDiscovered,
                                                    StringEqualityStrategy::Opaque,
                                                    layout,
                                                    OpaqueAtomMergingStrategy::Off,
                                                    Evaluation::EvaluationContext{},
                                                    option,
                                                    0,
                                                    EqualitySwitchKeys::All,
                                                    nullptr,
                                                    granularity,
                                                    fallback);
    };
    auto direct = make(LeafCapFallback::Direct);
    auto retry = make(LeafCapFallback::Predicates);

    INFO("seed " << seed << (wide ? " (wide ints)" : " (narrow ints)") << ", cap " << cap);
    INFO("predicates:\n" << parity.baseline.to_string());
    INFO("direct: " << direct->describe());
    INFO("retry:  " << retry->describe());
    if (retry->describe().find("split on whole predicates") != std::string::npos) {
      seeds_retried++;
    }
    CEA::TestCounter counter;
    for (int i = 0; i < kEventsPerSeed; i++) {
      auto event = workload.event();
      INFO("random event #" << i);
      Bitset expected = parity.baseline(event);
      REQUIRE((*direct)(event) == expected);
      REQUIRE((*retry)(event) == expected);
      if (retry->debug_cap_fallback(event.get_unique_event_type_id())) {
        const size_t tree = retry->debug_path_tests(event, counter).tests;
        const size_t baseline = parity.baseline.debug_tests(event, counter).tests;
        REQUIRE(tree <= baseline);
      }
    }
  }
  INFO("seeds with a type retried with whole predicates: " << seeds_retried);
  // About a quarter of the seeds retry (249 of 1,000): many random workloads
  // fit under the larger caps, or have only one-atom predicates.
  if (kSeeds >= 50) REQUIRE(seeds_retried >= kSeeds / 5);
}

TEST_CASE(
  "Random weakly typed CEQL filters give the baseline's bitsets with short-circuit",
  "[MintermTreeEvaluator][Optimizations][Fuzz][Weak][ShortCircuit]") {
  // The same, on real CEQL (weakly typed aliases), with every engine switch on
  // for half of the seeds, so the options also meet items 18, 35, 8 and 55.
  const uint64_t kSeeds = seeds_to_run();
  constexpr ShortCircuitStrategy kOptions[] = {ShortCircuitStrategy::SkipDecidedAtoms,
                                               ShortCircuitStrategy::DontCareReduction,
                                               ShortCircuitStrategy::Both};
  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    RandomWeakFilter generator(seed);
    std::string filter = generator.filter();
    INFO("seed " << seed << ", filter: " << filter);
    Evaluation::EngineSwitches switches;
    if (seed % 2 == 0) {
      switches.fold_type_checks = true;
      switches.bitset_by_reference = true;
      switches.specialize_weak_attributes = true;
      switches.inline_literal_comparisons = true;
    }
    CeqlParityChecker parity(filter,
                             process_catalog,
                             StringEqualityStrategy::Opaque,
                             OpaqueAtomMergingStrategy::Off,
                             TreeLayoutStrategy::PointerDirectEval,
                             switches,
                             kOptions[seed % 3]);
    for (int i = 0; i < 100; i++) {
      auto event = generator.event();
      parity.check(event, "random event #" + std::to_string(i));
    }
  }
}

TEST_CASE("Random predicates give the baseline's bitsets in shuffled atom orders",
          "[MintermTreeEvaluator][Optimizations][Fuzz][AtomOrder]") {
  // Backlog items 20/57: an atom order (here a random one per event type,
  // AtomOrder::shuffle_seed) only changes the shape of each tree, never a
  // bitset. Cycles through the short-circuit options (whose passes depend on
  // the order) and the layouts, on the And/Or/Not workloads.
  const uint64_t kSeeds = seeds_to_run();
  constexpr ShortCircuitStrategy kOptions[] = {ShortCircuitStrategy::Off,
                                               ShortCircuitStrategy::SkipDecidedAtoms,
                                               ShortCircuitStrategy::DontCareReduction,
                                               ShortCircuitStrategy::Both};
  constexpr TreeLayoutStrategy kLayouts[] = {TreeLayoutStrategy::PointerBranch,
                                             TreeLayoutStrategy::PointerDirectEval,
                                             TreeLayoutStrategy::ArrayCompact};
  size_t seeds_with_another_order = 0;
  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    bool wide = seed % 4 == 3;
    RandomWorkload workload(seed, wide);
    auto order = std::make_shared<AtomOrder>();
    order->shuffle_seed = seed;
    ParityChecker parity(workload.predicates(),
                         kLeafCap,
                         AtomOrderingStrategy::AsDiscovered,
                         StringEqualityStrategy::Opaque,
                         kLayouts[seed % 3],
                         OpaqueAtomMergingStrategy::Off,
                         Evaluation::EvaluationContext{},
                         kOptions[(seed / 3) % 4],
                         /*equality_switch_min_chain=*/0,
                         EqualitySwitchKeys::All,
                         order);
    MintermTreeEvaluator written(parity.baseline.predicates, kLeafCap);
    INFO("seed " << seed << (wide ? " (wide ints)" : " (narrow ints)"));
    INFO("predicates:\n" << parity.baseline.to_string());
    for (int i = 0; i < kEventsPerSeed; i++) {
      auto event = workload.event();
      parity.check(event, "random event #" + std::to_string(i));
    }
    for (Types::UniqueEventTypeId type :
         {Types::UniqueEventTypeId{0}, Types::UniqueEventTypeId{1}}) {
      if (parity.minterm.debug_atom_order(type) != written.debug_atom_order(type)) {
        seeds_with_another_order++;
        break;
      }
    }
  }
  INFO("seeds whose order differs from discovery: " << seeds_with_another_order);
  if (kSeeds >= 50) REQUIRE(seeds_with_another_order >= kSeeds / 3);
}

TEST_CASE(
  "Random weakly typed CEQL filters give the baseline's bitsets in shuffled atom orders",
  "[MintermTreeEvaluator][Optimizations][Fuzz][Weak][AtomOrder]") {
  // The same on real CEQL with every engine switch on and the integer-only
  // equality switch (the configuration the order search is run with).
  const uint64_t kSeeds = seeds_to_run();
  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    RandomWeakFilter generator(seed);
    std::string filter = generator.filter();
    INFO("seed " << seed << ", filter: " << filter);
    Evaluation::EngineSwitches switches;
    switches.fold_type_checks = true;
    switches.bitset_by_reference = true;
    switches.specialize_weak_attributes = true;
    switches.inline_literal_comparisons = true;
    auto order = std::make_shared<AtomOrder>();
    order->shuffle_seed = seed;
    CeqlParityChecker parity(filter,
                             process_catalog,
                             StringEqualityStrategy::InternedEquality,
                             OpaqueAtomMergingStrategy::StructurallyIdentical,
                             TreeLayoutStrategy::PointerBranch,
                             switches,
                             seed % 2 == 0 ? ShortCircuitStrategy::Both
                                           : ShortCircuitStrategy::SkipDecidedAtoms,
                             /*equality_switch_min_chain=*/2,
                             EqualitySwitchKeys::IntegersOnly,
                             order);
    for (int i = 0; i < 100; i++) {
      auto event = generator.event();
      parity.check(event, "random event #" + std::to_string(i));
    }
  }
}

namespace {

// Filters shaped for the equality switch (backlog item 37): a few predicates
// that mostly test one attribute against constants (`X[Integer1 = 4] AND
// X[Integer1 = 9] AND ...`), the constants drawn from a small pool so some
// repeat, mixed with predicates on another attribute, thresholds, `!=`,
// an OR of two equalities in one bracket, literals on the left, and string
// equalities. Events draw their values from the same pools plus values none
// of the constants match.
class RandomLadderFilter {
 public:
  explicit RandomLadderFilter(uint64_t seed) : rng_(seed) {}

  std::string filter() {
    std::string out;
    const int count = uniform(2, 7);
    for (int i = 0; i < count; i++) {
      if (i > 0) out += " AND ";
      out += (chance(85) ? "X[" : "Y[") + condition() + "]";
    }
    return out;
  }

  Types::EventWrapper event() {
    if (chance(75)) {
      return make_event_type_1(pick(strings_), uniform(-2, 14), uniform(-2, 14), 0.5, 1.5);
    }
    return make_event_type_2(uniform(-2, 14), uniform(-2, 14));
  }

 private:
  std::mt19937_64 rng_;
  const std::vector<std::string> strings_ = {"a", "b", "c", "dd", "", "e"};

  int uniform(int low, int high) {
    return std::uniform_int_distribution<int>(low, high)(rng_);
  }

  bool chance(int percent) { return uniform(0, 99) < percent; }

  const std::string& pick(const std::vector<std::string>& pool) {
    return pool[static_cast<size_t>(uniform(0, static_cast<int>(pool.size()) - 1))];
  }

  // Mostly Integer1, so chains form; sometimes Integer2, which breaks them.
  std::string attribute() { return chance(80) ? "Integer1" : "Integer2"; }

  std::string constant() { return std::to_string(uniform(0, 12)); }

  std::string equality() {
    switch (uniform(0, 9)) {
      case 0:
        return constant() + " = " + attribute();  // literal on the left
      case 1:
        return "String = '" + pick(strings_) + "'";
      default:
        return attribute() + " = " + constant();
    }
  }

  std::string condition() {
    switch (uniform(0, 9)) {
      case 0:
        return equality() + " OR " + equality();
      case 1:
        return attribute() + " > " + constant();
      case 2:
        return attribute() + " != " + constant();
      case 3:
        return "Integer1 = " + constant() + ".0";  // a double comparison: no switch
      default:
        return equality();
    }
  }
};

}  // namespace

namespace {

std::shared_ptr<const AtomOrder> shuffled_order(uint64_t seed) {
  auto order = std::make_shared<AtomOrder>();
  order->shuffle_seed = seed;
  return order;
}

}  // namespace

TEST_CASE("Random equality ladders give the baseline's bitsets with the equality switch",
          "[MintermTreeEvaluator][Optimizations][Fuzz][Switch]") {
  // Backlog item 37 with +weak+lit (the comparisons become CompareWithConstant,
  // so ladders qualify), cycling through the short-circuit options, folding on
  // and off, minimum chain lengths 2 and 3, and every chain or integer chains
  // only (EqualitySwitchKeys). check() compares the tree with the original
  // baseline; the switch must never change a bitset.
  const uint64_t kSeeds = seeds_to_run();
  constexpr ShortCircuitStrategy kOptions[] = {ShortCircuitStrategy::Off,
                                               ShortCircuitStrategy::SkipDecidedAtoms,
                                               ShortCircuitStrategy::DontCareReduction,
                                               ShortCircuitStrategy::Both};
  size_t seeds_with_a_switch = 0;
  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    RandomLadderFilter generator(seed);
    std::string filter = generator.filter();
    INFO("seed " << seed << ", filter: " << filter);
    Evaluation::EngineSwitches switches;
    switches.specialize_weak_attributes = true;
    switches.inline_literal_comparisons = true;
    switches.fold_type_checks = seed % 2 == 0;
    switches.bitset_by_reference = seed % 2 == 0;
    CeqlParityChecker parity(filter,
                             process_catalog,
                             StringEqualityStrategy::InternedEquality,
                             OpaqueAtomMergingStrategy::StructurallyIdentical,
                             TreeLayoutStrategy::PointerBranch,
                             switches,
                             kOptions[seed % 4],
                             /*equality_switch_min_chain=*/2 + (seed / 4) % 2,
                             (seed / 8) % 2 == 0 ? EqualitySwitchKeys::All
                                                 : EqualitySwitchKeys::IntegersOnly,
                             // Items 20/57: a random atom order on half the seeds.
                             (seed / 16) % 2 == 0 ? nullptr : shuffled_order(seed));
    for (int i = 0; i < 100; i++) {
      auto event = generator.event();
      parity.check(event, "random event #" + std::to_string(i));
    }
    if (!parity.checker.minterm.debug_equality_switches(0).empty()) seeds_with_a_switch++;
  }
  // The generator must exercise the switch on most seeds.
  INFO("seeds with a switch: " << seeds_with_a_switch);
  if (kSeeds >= 50) REQUIRE(seeds_with_a_switch >= kSeeds / 3);
}

TEST_CASE("Random predicates give the baseline's bitsets with the full tree reduction",
          "[MintermTreeEvaluator][Optimizations][Fuzz][FullReduction]") {
  // TreeReduction (backlog item 68) on the random workloads, cycling through
  // the short-circuit options and the layouts: EqualSubtrees and Shared must
  // give the baseline's bitset for every event, through operator() and the
  // by-reference path. Without the don't-care reduction (which promises no
  // path), no event may take more decisions than with TreeReduction::Leaves.
  // Then random equality ladders with +weak+lit and the equality switch, so
  // the shared diagram's copied switches are exercised too.
  const uint64_t kSeeds = seeds_to_run();
  constexpr ShortCircuitStrategy kOptions[] = {ShortCircuitStrategy::Off,
                                               ShortCircuitStrategy::SkipDecidedAtoms,
                                               ShortCircuitStrategy::DontCareReduction,
                                               ShortCircuitStrategy::Both};
  constexpr TreeLayoutStrategy kLayouts[] = {TreeLayoutStrategy::PointerBranch,
                                             TreeLayoutStrategy::PointerDirectEval,
                                             TreeLayoutStrategy::ArrayCompact,
                                             TreeLayoutStrategy::PointerBranch,
                                             TreeLayoutStrategy::ArrayImplicit};
  Evaluation::EngineSwitches by_reference;
  by_reference.bitset_by_reference = true;
  size_t seeds_where_a_test_went = 0;
  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    bool wide = seed % 4 == 3;
    RandomWorkload workload(seed, wide);
    ParityChecker parity(workload.predicates(), kLeafCap);
    const ShortCircuitStrategy option = kOptions[seed % 4];
    const TreeLayoutStrategy layout = kLayouts[(seed / 4) % 5];
    auto make = [&](TreeReduction reduction) {
      return std::make_unique<MintermTreeEvaluator>(
        parity.baseline.predicates,
        kLeafCap,
        AtomOrderingStrategy::AsDiscovered,
        StringEqualityStrategy::Opaque,
        layout,
        OpaqueAtomMergingStrategy::Off,
        Evaluation::EvaluationContext{by_reference, {}},
        option,
        /*equality_switch_min_chain=*/0,
        EqualitySwitchKeys::All,
        /*atom_order=*/nullptr,
        SplitGranularity::Atoms,
        LeafCapFallback::Direct,
        reduction);
    };
    auto leaves = make(TreeReduction::Leaves);
    auto full = make(TreeReduction::EqualSubtrees);
    auto shared = make(TreeReduction::Shared);

    INFO("seed " << seed << (wide ? " (wide ints)" : " (narrow ints)"));
    INFO("predicates:\n" << parity.baseline.to_string());
    INFO(full->describe());
    INFO(shared->describe());
    bool shorter = false;
    Bitset scratch;
    for (int i = 0; i < kEventsPerSeed; i++) {
      auto event = workload.event();
      INFO("random event #" << i);
      Bitset expected = parity.baseline(event);
      REQUIRE((*full)(event) == expected);
      REQUIRE((*shared)(event) == expected);
      REQUIRE(full->evaluate(event, scratch) == expected);
      REQUIRE(shared->evaluate(event, scratch) == expected);
      const size_t before = leaves->debug_path_length(event);
      const size_t after = full->debug_path_length(event);
      REQUIRE(shared->debug_path_length(event) == after);
      if (!reduces_dont_cares(option)) REQUIRE(after <= before);
      if (after < before) shorter = true;
    }
    if (shorter) seeds_where_a_test_went++;
  }
  INFO("seeds where some event took fewer decisions: " << seeds_where_a_test_went);
  if (kSeeds >= 50) REQUIRE(seeds_where_a_test_went > 0);

  for (uint64_t seed = 0; seed < kSeeds; seed++) {
    RandomLadderFilter generator(seed);
    std::string filter = generator.filter();
    INFO("ladder seed " << seed << ", filter: " << filter);
    Evaluation::EngineSwitches switches;
    switches.specialize_weak_attributes = true;
    switches.inline_literal_comparisons = true;
    switches.fold_type_checks = seed % 2 == 0;
    switches.bitset_by_reference = seed % 2 == 0;
    CeqlParityChecker parity(filter,
                             process_catalog,
                             StringEqualityStrategy::InternedEquality,
                             OpaqueAtomMergingStrategy::StructurallyIdentical,
                             TreeLayoutStrategy::PointerBranch,
                             switches,
                             kOptions[seed % 4],
                             /*equality_switch_min_chain=*/2,
                             EqualitySwitchKeys::All,
                             /*atom_order=*/nullptr,
                             SplitGranularity::Atoms,
                             LeafCapFallback::Direct,
                             TreeReduction::Shared);
    for (int i = 0; i < 100; i++) {
      auto event = generator.event();
      parity.check(event, "random event #" + std::to_string(i));
    }
  }
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
