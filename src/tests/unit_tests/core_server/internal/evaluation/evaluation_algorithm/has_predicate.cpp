#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <memory>
#include <string>
#include <utility>

#include "core_server/internal/ceql/query/query.hpp"
#include "core_server/internal/coordination/query_catalog.hpp"
#include "core_server/internal/interface/backend.hpp"
#include "shared/datatypes/catalog/stream_info.hpp"
#include "shared/datatypes/enumerator.hpp"
#include "shared/datatypes/event.hpp"
#include "shared/datatypes/parsing/stream_info_parsed.hpp"
#include "shared/datatypes/value.hpp"
#include "tests/unit_tests/core_server/internal/evaluation/evaluation_algorithm/common.hpp"

namespace CORE::Internal::Evaluation::UnitTests {

TEST_CASE("Has predicate of math expr") {
  SKIP();

  Internal::Interface::Backend<> backend;

  std::string stream =
    "CREATE STREAM S {\n"
    "    EVENT E {\n"
    "        a: int OPTIONAL,\n"
    "        b: double OPTIONAL\n"
    "    }\n"
    "}";

  CORE::Types::StreamInfoParsed parsed_stream = backend.parse_stream(stream);
  CORE::Types::StreamInfo stream_info = backend.add_stream_type(std::move(parsed_stream));

  std::string string_query =
    "SELECT * FROM S\n"
    "WHERE E\n"
    "FILTER E[has (10 + b)]";

  CEQL::Query parsed_query = backend.parse_sent_query(string_query);

  std::unique_ptr<DirectOutputTestResultHandler>
    result_handler_ptr = std::make_unique<DirectOutputTestResultHandler>(
      QueryCatalog(backend.get_catalog_reference(), parsed_query));
  DirectOutputTestResultHandler& result_handler = *result_handler_ptr;

  backend.declare_query(std::move(parsed_query), std::move(result_handler_ptr));

  Types::Event event;
  Types::Enumerator output;

  event = {0,
           {std::make_shared<Types::IntValue>(10),
            std::make_shared<Types::DoubleValue>(10)}};
  backend.send_event_to_queries(0, event);
  output = result_handler.get_enumerator();
  REQUIRE(output.complex_events.size() == 1);
}

TEST_CASE("Has predicate evaluation") {
  Internal::Interface::Backend<> backend;

  std::string stream =
    "CREATE STREAM Stock {\n"
    "    EVENT SELL {\n"
    "        name: string,\n"
    "        price: int OPTIONAL\n"
    "    }\n"
    "}";

  CORE::Types::StreamInfoParsed parsed_stream = backend.parse_stream(stream);
  CORE::Types::StreamInfo stream_info = backend.add_stream_type(std::move(parsed_stream));

  std::string string_query =
    "SELECT * FROM Stock\n"
    "WHERE SELL\n"
    "FILTER SELL[has price]";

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
            std::make_shared<Types::OptionalValue>()}};
  backend.send_event_to_queries(0, event);
  output = result_handler.get_enumerator();
  REQUIRE(output.complex_events.size() == 0);

  event = {0,
           {std::make_shared<Types::StringValue>("INTL"),
            std::make_shared<Types::OptionalValue>(std::make_unique<Types::IntValue>(80))}};
  backend.send_event_to_queries(0, event);
  output = result_handler.get_enumerator();
  REQUIRE(output.complex_events.size() == 1);

  REQUIRE(is_the_same_as(output.complex_events[0].events[0], 0, "INTL", 80));
}
}  // namespace CORE::Internal::Evaluation::UnitTests
