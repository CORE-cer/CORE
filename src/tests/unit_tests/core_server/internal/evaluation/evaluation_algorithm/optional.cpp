#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "core_server/internal/evaluation/physical_predicate/compare_math_exprs.hpp"
#include "core_server/internal/evaluation/physical_predicate/compare_with_attribute.hpp"
#include "core_server/internal/evaluation/physical_predicate/comparison_type.hpp"
#include "core_server/internal/evaluation/physical_predicate/in_range_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/addition.hpp"
#include "core_server/internal/evaluation/physical_predicate/math_expr/attribute.hpp"
#include "core_server/internal/evaluation/physical_predicate/not_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/truth_value.hpp"
#include "shared/datatypes/event.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "shared/datatypes/value.hpp"

namespace CORE::Internal::Evaluation::UnitTests {

Types::EventWrapper create_event(std::vector<std::shared_ptr<Types::Value>> attributes) {
  auto event = std::make_shared<Types::Event>(0, attributes);
  return {event};
}

TEST_CASE("Addition with optional value") {
  auto attr0 = std::make_unique<CEA::Attribute<int64_t, int64_t>>(0);
  auto attr1 = std::make_unique<CEA::Attribute<int64_t, int64_t>>(1);
  auto addition = std::make_unique<CEA::Addition<int64_t>>(std::move(attr0),
                                                           std::move(attr1));

  Types::EventWrapper event = create_event({
    std::make_shared<Types::IntValue>(10),
    std::make_shared<Types::OptionalValue>(),
  });
  std::optional<int64_t> res = addition->eval(event);
  REQUIRE_FALSE(res.has_value());

  event = create_event({
    std::make_shared<Types::IntValue>(10),
    std::make_shared<Types::OptionalValue>(std::make_unique<Types::IntValue>(20)),
  });
  res = addition->eval(event);
  REQUIRE(res.has_value());
}

TEST_CASE("Attribute with optional value") {
  auto attr0 = std::make_unique<CEA::Attribute<int64_t, int64_t>>(0);
  auto attr1 = std::make_unique<CEA::Attribute<int64_t, int64_t>>(1);
  auto addition = CEA::Addition<int64_t>(std::move(attr0), std::move(attr1));

  Types::EventWrapper event = create_event({
    std::make_shared<Types::IntValue>(10),
    std::make_shared<Types::OptionalValue>(),
  });
  std::optional<int64_t> res = addition.eval(event);
  REQUIRE_FALSE(res.has_value());

  event = create_event({
    std::make_shared<Types::IntValue>(10),
    std::make_shared<Types::OptionalValue>(std::make_unique<Types::IntValue>(20)),
  });
  res = addition.eval(event);
  REQUIRE(res.has_value());
}

TEST_CASE("CompareMathExprs with optional value") {
  auto attr0 = std::make_unique<CEA::Attribute<int64_t, int64_t>>(0);
  auto attr1 = std::make_unique<CEA::Attribute<int64_t, int64_t>>(1);
  auto compare = CEA::CompareMathExprs<CEA::EQUALS, int64_t>(0,
                                                             std::move(attr0),
                                                             std::move(attr1));
  Types::EventWrapper event = create_event({
    std::make_shared<Types::IntValue>(10),
    std::make_shared<Types::OptionalValue>(),
  });
  CEA::TruthValue res = compare.eval(event);
  REQUIRE(res == CEA::UNKNOWN);
}

TEST_CASE("Not CompareWithAttribute with optional value") {
  auto compare = std::make_unique<CEA::CompareWithAttribute<CEA::EQUALS, int64_t, int64_t>>(
    0, 0, 1);

  Types::EventWrapper event = create_event({
    std::make_shared<Types::IntValue>(10),
    std::make_shared<Types::OptionalValue>(std::make_unique<Types::IntValue>(10)),
  });
  CEA::TruthValue res = compare->eval(event);
  REQUIRE(res == CEA::TRUE);

  event = create_event({
    std::make_shared<Types::IntValue>(10),
    std::make_shared<Types::OptionalValue>(),
  });
  res = compare->eval(event);
  REQUIRE(res == CEA::UNKNOWN);

  auto not_compare = std::make_unique<CEA::NotPredicate>(std::move(compare));
  res = not_compare->eval(event);
  REQUIRE(res == CEA::UNKNOWN);
}

TEST_CASE("InRange with optional value") {
  auto attr0 = std::make_unique<CEA::Attribute<int64_t, int64_t>>(0);
  auto attr1 = std::make_unique<CEA::Attribute<int64_t, int64_t>>(1);
  auto attr2 = std::make_unique<CEA::Attribute<int64_t, int64_t>>(2);
  auto in_range = std::make_unique<CEA::InRangePredicate<int64_t>>(0,
                                                                   std::move(attr0),
                                                                   std::move(attr1),
                                                                   std::move(attr2));

  Types::EventWrapper event = create_event({
    std::make_shared<Types::OptionalValue>(),
    std::make_shared<Types::IntValue>(10),
    std::make_shared<Types::IntValue>(20),
  });
  CEA::TruthValue res = in_range->eval(event);
  REQUIRE(res == CEA::UNKNOWN);

  event = create_event({
    std::make_shared<Types::IntValue>(15),
    std::make_shared<Types::OptionalValue>(),
    std::make_shared<Types::IntValue>(20),
  });
  res = in_range->eval(event);
  REQUIRE(res == CEA::UNKNOWN);

  event = create_event({
    std::make_shared<Types::IntValue>(15),
    std::make_shared<Types::IntValue>(10),
    std::make_shared<Types::OptionalValue>(),
  });
  res = in_range->eval(event);
  REQUIRE(res == CEA::UNKNOWN);
}

}  // namespace CORE::Internal::Evaluation::UnitTests
