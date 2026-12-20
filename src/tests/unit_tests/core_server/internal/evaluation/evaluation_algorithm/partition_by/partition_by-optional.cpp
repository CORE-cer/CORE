#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <memory>
#include <string>
#include <utility>

#include "core_server/internal/ceql/query/query.hpp"
#include "core_server/internal/coordination/query_catalog.hpp"
#include "core_server/internal/interface/backend.hpp"
#include "shared/datatypes/enumerator.hpp"
#include "shared/datatypes/event.hpp"
#include "shared/datatypes/parsing/stream_info_parsed.hpp"
#include "shared/datatypes/value.hpp"
#include "tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/common.hpp"

namespace CORE::Internal::Evaluation::UnitTests {
TEST_CASE("Evaluation with partition-by and optional values", "[tmp]") {
  Internal::Interface::Backend<> backend;

  std::string stream =
    "CREATE STREAM Stock {\n"
    "Event SELL { name: string OPTIONAL, price: int },\n"
    "Event BUY { name: string OPTIONAL, price: int }"
    "}";

  Types::StreamInfoParsed parsed_stream = backend.parse_stream(stream);
  backend.add_stream_type(std::move(parsed_stream));

  std::string string_query =
    "SELECT * FROM Stock\n"
    "WHERE SELL+\n"
    "PARTITION BY [name]\n"
    "WITHIN 10 EVENTS";

  CEQL::Query parsed_query = backend.parse_sent_query(string_query);

  std::unique_ptr<DirectOutputTestResultHandler>
    result_handler_ptr = std::make_unique<DirectOutputTestResultHandler>(
      QueryCatalog(backend.get_catalog_reference(), parsed_query));
  DirectOutputTestResultHandler& result_handler = *result_handler_ptr;

  backend.declare_query(std::move(parsed_query), std::move(result_handler_ptr));

  Types::Event event;
  Types::Enumerator output;

  event = {0,
           {std::make_shared<Types::StringValue>("MSFT"),
            std::make_shared<Types::IntValue>(101)}};
  INFO("SELL MSFT 101");

  backend.send_event_to_queries(0, event);
  output = result_handler.get_enumerator();

  REQUIRE(output.complex_events.size() == 1);
  REQUIRE(output.complex_events[0].events.size() == 1);
  REQUIRE(is_the_same_as(output.complex_events[0].events[0], 0, "MSFT", 101));

  event = {0,
           {std::make_shared<Types::OptionalValue>(),
            std::make_shared<Types::IntValue>(80)}};
  INFO("SELL _ 80");

  backend.send_event_to_queries(0, event);
  output = result_handler.get_enumerator();

  REQUIRE(output.complex_events.size() == 1);
  REQUIRE(output.complex_events[0].events.size() == 1);
  REQUIRE(is_the_same_as(output.complex_events[0].events[0], 0, "empty", 80));

  event = {0,
           {std::make_shared<Types::OptionalValue>(
              std::make_unique<Types::StringValue>("MSFT")),
            std::make_shared<Types::IntValue>(90)}};
  INFO("SELL MSFT 90");

  backend.send_event_to_queries(0, event);
  output = result_handler.get_enumerator();

  REQUIRE(output.complex_events.size() == 2);
  REQUIRE(output.complex_events[0].events.size() == 1);
  REQUIRE(is_the_same_as(output.complex_events[0].events[0], 0, "MSFT", 90));
  REQUIRE(output.complex_events[1].events.size() == 2);
  REQUIRE(is_the_same_as(output.complex_events[1].events[0], 0, "MSFT", 101));
  REQUIRE(is_the_same_as(output.complex_events[1].events[1], 0, "MSFT", 90));

  event = {0,
           {std::make_shared<Types::OptionalValue>(),
            std::make_shared<Types::IntValue>(200)}};
  INFO("SELL _ 200");

  backend.send_event_to_queries(0, event);
  output = result_handler.get_enumerator();

  REQUIRE(output.complex_events.size() == 2);
  INFO(output.complex_events[0].to_string());
  INFO(output.complex_events[1].to_string());
  REQUIRE(output.complex_events[0].events.size() == 1);
  REQUIRE(is_the_same_as(output.complex_events[0].events[0], 0, "empty", 200));
  REQUIRE(output.complex_events[1].events.size() == 2);
  REQUIRE(is_the_same_as(output.complex_events[1].events[0], 0, "empty", 80));
  REQUIRE(is_the_same_as(output.complex_events[1].events[1], 0, "empty", 200));
}
}  // namespace CORE::Internal::Evaluation::UnitTests
