// Backlog item 41: a comparison written literal first (`5 < Integer1`) must
// mean the same as the attribute-first form with the operator MIRRORED
// (`Integer1 > 5`), not negated.
//
// The visitors that turn CEQL predicates into physical predicates swap the two
// operands when the literal comes first (a physical predicate is always
// `attribute op constant`). Swapping operands needs the mirror of the operator
// (< <-> >, <= <-> >=, = and != unchanged); the negation (< -> >=, = -> !=)
// gives the opposite answer for most values.
//
// Each case compiles real CEQL (CompiledFilter, the way the engine does it)
// and evaluates the one filter predicate on events whose attribute is below,
// equal to and above the literal, against the plain C++ comparison. Both
// typings are covered: `event1[...]` names an event type (strongly typed),
// `X[...]` an alias (weakly typed, attributes looked up by name). No Z3, so this
// runs in the default build.

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::CEQL::UnitTests::LiteralFirstComparison {

namespace {

using Optimizations::MintermTree::UnitTests::CompiledFilter;
using Optimizations::MintermTree::UnitTests::make_event_type_1;

struct Operator {
  std::string written;  // as written in CEQL, literal first
  std::string mirror;   // the same comparison written attribute first
  std::function<bool(double, double)> holds;  // `attribute mirror literal`
};

// For `literal OP attribute`: the C++ check is `attribute MIRROR literal`.
const std::vector<Operator>& operators() {
  static const std::vector<Operator> ops = {
    {"=", "=", [](double a, double l) { return a == l; }},
    {"!=", "!=", [](double a, double l) { return a != l; }},
    {"<", ">", [](double a, double l) { return a > l; }},
    {"<=", ">=", [](double a, double l) { return a >= l; }},
    {">", "<", [](double a, double l) { return a < l; }},
    {">=", "<=", [](double a, double l) { return a <= l; }},
  };
  return ops;
}

// Evaluates the single predicate of `filter` on an event1 whose Integer1 and
// Double1 are both `value`.
bool evaluate(const std::string& filter, int64_t value) {
  CompiledFilter compiled(filter);
  auto filter_predicates = compiled.filter_predicates();
  REQUIRE(filter_predicates.size() == 1);
  Types::EventWrapper event = make_event_type_1("s",
                                                value,
                                                0,
                                                static_cast<double>(value),
                                                0.0);
  return (*filter_predicates[0])(event);
}

// Checks `<variable>[<literal> OP <attribute>]` and
// `<variable>[<attribute> MIRROR <literal>]` against the C++ comparison, for
// values below, at and above the literal.
void check(const std::string& variable,
           const std::string& attribute,
           const std::string& literal) {
  const double literal_value = std::stod(literal);
  for (const Operator& op : operators()) {
    for (int64_t value : {4, 5, 6}) {
      const bool expected = op.holds(static_cast<double>(value), literal_value);
      const std::string literal_first = variable + "[" + literal + " " + op.written + " "
                                        + attribute + "]";
      const std::string attribute_first = variable + "[" + attribute + " " + op.mirror
                                          + " " + literal + "]";
      INFO(literal_first << " with " << attribute << " = " << value);
      CHECK(evaluate(attribute_first, value) == expected);
      CHECK(evaluate(literal_first, value) == expected);
    }
  }
}

}  // namespace

TEST_CASE("Literal-first comparisons mirror the operator, strongly typed",
          "[CEQLVisitors][LiteralFirst]") {
  SECTION("integer literal") { check("event1", "Integer1", "5"); }
  SECTION("double literal") { check("event1", "Double1", "5.0"); }
}

TEST_CASE("Literal-first comparisons mirror the operator, weakly typed",
          "[CEQLVisitors][LiteralFirst]") {
  SECTION("integer literal") { check("X", "Integer1", "5"); }
  SECTION("double literal") { check("X", "Double1", "5.0"); }
}

}  // namespace CORE::Internal::CEQL::UnitTests::LiteralFirstComparison
