#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <string>
#include <vector>

#include "shared/exceptions/parsing/parsing_syntax_exception.hpp"
#include "tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/common.hpp"

// NOLINTBEGIN(bugprone-chained-comparison)
namespace CORE::Internal::Evaluation::UnitTests {

// Each event's time is its position in the stream, so the bound events of a
// complex event are written as positions.
using Matches = std::vector<ComplexEventSummary>;

TEST_CASE("NEXT pairs each BUY with the first SELL after it") {
  QueryRunner runner("BUY : NEXT(SELL)");

  REQUIRE(runner.send(BUY, "MSFT", 100, 0) == 0);
  REQUIRE(runner.send(BUY, "INTL", 50, 1) == 0);
  REQUIRE(runner.send(SELL, "INTL", 60, 2) == 2);
  REQUIRE(runner.last_complex_events() == Matches{{0, 2, {0, 2}}, {1, 2, {1, 2}}});
  REQUIRE(runner.send(SELL, "MSFT", 70, 3) == 0);
}

TEST_CASE("NEXT finds the first event that passes a filter inside it") {
  QueryRunner runner("BUY : NEXT(SELL FILTER SELL[price > 65])");

  REQUIRE(runner.send(BUY, "MSFT", 100, 0) == 0);
  REQUIRE(runner.send(SELL, "INTL", 60, 1) == 0);
  REQUIRE(runner.send(SELL, "MSFT", 70, 2) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{0, 2, {0, 2}}});
}

TEST_CASE("NEXT after non-contiguous sequencing captures what its formula does") {
  for (const std::string where_clause : {"BUY ; NEXT(SELL)", "BUY ; SELL"}) {
    INFO(where_clause);
    QueryRunner runner(where_clause);

    REQUIRE(runner.send(BUY, "MSFT", 100, 0) == 0);
    REQUIRE(runner.send(BUY, "INTL", 50, 1) == 0);
    REQUIRE(runner.send(SELL, "INTL", 60, 2) == 2);
    REQUIRE(runner.last_complex_events() == Matches{{0, 2, {0, 2}}, {1, 2, {1, 2}}});
  }
}

TEST_CASE("NEXT on its own reports each possible start of its run") {
  QueryRunner runner("NEXT(SELL)");

  REQUIRE(runner.send(BUY, "MSFT", 100, 0) == 0);
  REQUIRE(runner.send(SELL, "INTL", 60, 1) == 2);
  REQUIRE(runner.last_complex_events() == Matches{{0, 1, {1}}, {1, 1, {1}}});
  REQUIRE(runner.send(SELL, "MSFT", 70, 2) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{2, 2, {2}}});
}

TEST_CASE("A variable bound inside NEXT can be selected") {
  QueryRunner runner("BUY : NEXT(SELL AS s)", "s");

  REQUIRE(runner.send(BUY, "MSFT", 100, 0) == 0);
  REQUIRE(runner.send(SELL, "INTL", 60, 1) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{0, 1, {1}}});
  REQUIRE(runner.last_output.complex_events[0].events[0].variable_name == "s");
}

TEST_CASE("The NEXT selection strategy and the NEXT operator go in one query") {
  QueryRunner runner("BUY : NEXT(SELL)", "NEXT *");

  REQUIRE(runner.send(BUY, "MSFT", 100, 0) == 0);
  REQUIRE(runner.send(SELL, "INTL", 60, 1) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{0, 1, {0, 1}}});
}

TEST_CASE("A variable bound to NEXT holds only the event it found") {
  QueryRunner runner("BUY : NEXT(SELL) AS x", "x");

  REQUIRE(runner.send(BUY, "MSFT", 100, 0) == 0);
  REQUIRE(runner.send(SELL, "INTL", 60, 1) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{0, 1, {1}}});
  REQUIRE(runner.last_output.complex_events[0].events[0].variable_name == "x");
}

TEST_CASE("A filter after NEXT applies to the event NEXT found") {
  QueryRunner runner("BUY : NEXT(SELL) FILTER SELL[price > 65]");

  REQUIRE(runner.send(BUY, "MSFT", 100, 0) == 0);
  REQUIRE(runner.send(SELL, "INTL", 60, 1) == 0);
  REQUIRE(runner.send(SELL, "MSFT", 70, 2) == 0);
}

TEST_CASE("NEXT of a formula that captures no event returns nothing") {
  QueryRunner runner("NEXT((SELL AS s) AND SELL)");

  REQUIRE(runner.send(SELL, "MSFT", 50, 0) == 0);
  REQUIRE(runner.send(BUY, "MSFT", 60, 1) == 0);
}

TEST_CASE("NEXT of a formula that captures no event leaves the other side of OR") {
  QueryRunner runner("NEXT((SELL AS s) AND SELL) OR BUY");

  REQUIRE(runner.send(SELL, "MSFT", 50, 0) == 0);
  REQUIRE(runner.send(BUY, "MSFT", 60, 1) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{1, 1, {1}}});
}

TEST_CASE("The catalog lists NEXT as written, and the listed formula reads back") {
  QueryRunner original("BUY : NEXT(SELL)");
  const std::string listed = original.listed_formula();
  INFO("Listed formula: " + listed);
  REQUIRE(listed.find("NEXT(SELL)") != std::string::npos);

  QueryRunner rewritten(listed);

  REQUIRE(rewritten.send(BUY, "MSFT", 100, 0) == 0);
  REQUIRE(rewritten.send(BUY, "INTL", 50, 1) == 0);
  REQUIRE(rewritten.send(SELL, "INTL", 60, 2) == 2);
  REQUIRE(rewritten.last_complex_events() == Matches{{0, 2, {0, 2}}, {1, 2, {1, 2}}});
  REQUIRE(rewritten.send(SELL, "MSFT", 70, 3) == 0);
}

TEST_CASE("LAST pairs a BUY with the last SELL before it") {
  QueryRunner runner("LAST(SELL) : BUY");

  REQUIRE(runner.send(SELL, "MSFT", 50, 0) == 0);
  REQUIRE(runner.send(SELL, "INTL", 60, 1) == 0);
  REQUIRE(runner.send(BUY, "MSFT", 100, 2) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{1, 2, {1, 2}}});
}

TEST_CASE("LAST keeps its event while no other one comes") {
  QueryRunner runner("LAST(SELL) : BUY");

  REQUIRE(runner.send(SELL, "MSFT", 50, 0) == 0);
  REQUIRE(runner.send(BUY, "INTL", 60, 1) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{0, 1, {0, 1}}});
  REQUIRE(runner.send(BUY, "MSFT", 100, 2) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{0, 2, {0, 2}}});
}

TEST_CASE("LAST before non-contiguous sequencing captures what its formula does") {
  for (const std::string where_clause : {"LAST(SELL) ; BUY", "SELL ; BUY"}) {
    INFO(where_clause);
    QueryRunner runner(where_clause);

    REQUIRE(runner.send(SELL, "MSFT", 50, 0) == 0);
    REQUIRE(runner.send(SELL, "INTL", 60, 1) == 0);
    REQUIRE(runner.send(BUY, "MSFT", 100, 2) == 2);
    REQUIRE(runner.last_complex_events() == Matches{{0, 2, {0, 2}}, {1, 2, {1, 2}}});
  }
}

TEST_CASE("LAST on its own reports each event that ends its run") {
  QueryRunner runner("LAST(SELL)");

  REQUIRE(runner.send(SELL, "MSFT", 50, 0) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{0, 0, {0}}});
  REQUIRE(runner.send(SELL, "INTL", 60, 1) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{1, 1, {1}}});
  REQUIRE(runner.send(BUY, "MSFT", 100, 2) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{1, 2, {1}}});
}

TEST_CASE("The LAST selection strategy and the LAST operator go in one query") {
  QueryRunner runner("LAST(SELL) : BUY", "LAST *");

  REQUIRE(runner.send(SELL, "MSFT", 50, 0) == 0);
  REQUIRE(runner.send(BUY, "INTL", 60, 1) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{0, 1, {0, 1}}});
}

TEST_CASE("LAST of a formula that captures no event returns nothing") {
  QueryRunner runner("LAST((SELL AS s) AND SELL)");

  REQUIRE(runner.send(SELL, "MSFT", 50, 0) == 0);
  REQUIRE(runner.send(BUY, "MSFT", 60, 1) == 0);
}

TEST_CASE("LAST of a formula that captures no event leaves the other side of OR") {
  QueryRunner runner("LAST((SELL AS s) AND SELL) OR BUY");

  REQUIRE(runner.send(SELL, "MSFT", 50, 0) == 0);
  REQUIRE(runner.send(BUY, "MSFT", 60, 1) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{1, 1, {1}}});
}

TEST_CASE("The catalog lists LAST as written, and the listed formula reads back") {
  QueryRunner original("LAST(SELL) : BUY");
  const std::string listed = original.listed_formula();
  INFO("Listed formula: " + listed);
  REQUIRE(listed.find("LAST(SELL)") != std::string::npos);

  QueryRunner rewritten(listed);

  REQUIRE(rewritten.send(SELL, "MSFT", 50, 0) == 0);
  REQUIRE(rewritten.send(SELL, "INTL", 60, 1) == 0);
  REQUIRE(rewritten.send(BUY, "MSFT", 100, 2) == 1);
  REQUIRE(rewritten.last_complex_events() == Matches{{1, 2, {1, 2}}});
}

TEST_CASE("Sequencing inside NEXT or LAST is a syntax error") {
  REQUIRE_THROWS_AS(QueryRunner("NEXT(SELL ; BUY)"), ParsingSyntaxException);
  REQUIRE_THROWS_AS(QueryRunner("LAST(SELL : BUY)"), ParsingSyntaxException);
}

TEST_CASE("Iteration inside NEXT or LAST is a syntax error") {
  REQUIRE_THROWS_AS(QueryRunner("NEXT(SELL+)"), ParsingSyntaxException);
  REQUIRE_THROWS_AS(QueryRunner("LAST(SELL:+)"), ParsingSyntaxException);
}

TEST_CASE("NOT, NEXT and LAST inside NEXT or LAST are syntax errors") {
  REQUIRE_THROWS_AS(QueryRunner("NEXT(NOT(SELL))"), ParsingSyntaxException);
  REQUIRE_THROWS_AS(QueryRunner("NEXT(NEXT(SELL))"), ParsingSyntaxException);
  REQUIRE_THROWS_AS(QueryRunner("LAST(NEXT(SELL))"), ParsingSyntaxException);
}

TEST_CASE("NEXT or LAST inside NOT is a syntax error") {
  REQUIRE_THROWS_AS(QueryRunner("NOT(NEXT(SELL))"), ParsingSyntaxException);
  REQUIRE_THROWS_AS(QueryRunner("NOT(LAST(SELL))"), ParsingSyntaxException);
}

TEST_CASE("NEXT takes an OR with AS and a filter inside") {
  QueryRunner runner("NEXT((SELL AS s FILTER s[price > 65]) OR BUY)");

  REQUIRE(runner.send(SELL, "INTL", 60, 0) == 0);
  REQUIRE(runner.send(BUY, "MSFT", 70, 1) == 2);
  REQUIRE(runner.last_complex_events() == Matches{{0, 1, {1}}, {1, 1, {1}}});
}

TEST_CASE("LAST takes an AND of filtered events inside") {
  QueryRunner runner(
    "LAST((SELL FILTER SELL[price > 50]) AND (SELL FILTER SELL[name = 'MSFT']))");

  REQUIRE(runner.send(SELL, "MSFT", 60, 0) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{0, 0, {0}}});
  REQUIRE(runner.send(SELL, "INTL", 70, 1) == 1);
  REQUIRE(runner.last_complex_events() == Matches{{0, 1, {0}}});
}

// The paper counts how many times each variable binds the event, which would
// make these sides differ; CORE compares the variables only (decision 0002).
TEST_CASE("AND inside NEXT and LAST compares which variables bind, not how often") {
  for (const std::string where_clause :
       {"NEXT(((SELL AS x) AS y) AND ((SELL AS y) AS x))",
        "LAST(((SELL AS x) AS y) AND ((SELL AS y) AS x))"}) {
    INFO(where_clause);
    QueryRunner runner(where_clause);

    REQUIRE(runner.send(SELL, "MSFT", 50, 0) == 1);
    REQUIRE(runner.last_output_is(0, 0, 3));
  }
}
}  // namespace CORE::Internal::Evaluation::UnitTests

// NOLINTEND(bugprone-chained-comparison)
