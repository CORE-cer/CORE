#include "common.hpp"

#include <algorithm>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core_server/internal/ceql/query/query.hpp"
#include "core_server/internal/coordination/query_catalog.hpp"
#include "core_server/internal/interface/backend.hpp"
#include "shared/datatypes/catalog/datatypes.hpp"
#include "shared/datatypes/catalog/stream_info.hpp"
#include "shared/datatypes/event.hpp"
#include "shared/datatypes/value.hpp"

namespace CORE::Internal::Evaluation::UnitTests {
bool is_the_same_as(Types::Event event, uint64_t event_type_id, std::string name) {
  if (event.get_event_type_id() != event_type_id) {
    return false;
  }
  return event.attributes[0]->to_string() == name;
}

bool is_the_same_as(Types::Event event,
                    uint64_t event_type_id,
                    std::string name,
                    int64_t value) {
  if (event.get_event_type_id() != event_type_id) {
    return false;
  }
  return (event.attributes[0]->to_string() == name
          && std::stoll(event.attributes[1]->to_string()) == value);
}

bool is_the_same_as(Types::Event event,
                    uint64_t event_type_id,
                    std::string name,
                    int64_t value1,
                    int64_t value2) {
  if (event.get_event_type_id() != event_type_id) {
    return false;
  }
  return (event.attributes[0]->to_string() == name
          && std::stoll(event.attributes[1]->to_string()) == value1
          && std::stoll(event.attributes[2]->to_string()) == value2);
}

Types::StreamInfo basic_stock_declaration(Interface::Backend<>& backend) {
  Types::StreamInfo stream_info = backend.add_stream_type(
    {"Stock",
     {{"SELL",
       {{"name", Types::ValueTypes::STRING_VIEW}, {"price", Types::ValueTypes::INT64}}},
      {"BUY",
       {{"name", Types::ValueTypes::STRING_VIEW}, {"price", Types::ValueTypes::INT64}}}}});

  return stream_info;
}

Types::StreamInfo primary_time_stock_declaration(Interface::Backend<>& backend) {
  Types::StreamInfo stream_info = backend.add_stream_type(
    {"Stock",
     {{"SELL",
       {{"name", Types::ValueTypes::STRING_VIEW},
        {"price", Types::ValueTypes::INT64},
        {"time", Types::ValueTypes::PRIMARY_TIME}}},
      {"BUY",
       {{"name", Types::ValueTypes::STRING_VIEW},
        {"price", Types::ValueTypes::INT64},
        {"time", Types::ValueTypes::PRIMARY_TIME}}}}});

  return stream_info;
}

QueryRunner::QueryRunner(const std::string& where_clause,
                         const std::string& select_list,
                         const std::string& from_streams)
    : reads_stock(from_streams.find("Stock") != std::string::npos),
      reads_news(from_streams.find("News") != std::string::npos) {
  stock_info = primary_time_stock_declaration(backend);
  news_info = backend.add_stream_type({"News",
                                       {{"POST",
                                         {{"name", Types::ValueTypes::STRING_VIEW},
                                          {"price", Types::ValueTypes::INT64},
                                          {"time", Types::ValueTypes::PRIMARY_TIME}}}}});
  CEQL::Query parsed_query = backend.parse_sent_query(
    "SELECT " + select_list + " FROM " + from_streams + "\nWHERE " + where_clause
    + "\nCONSUME BY NONE");
  auto result_handler_ptr = std::make_unique<DirectOutputTestResultHandler>(
    QueryCatalog(backend.get_catalog_reference(), parsed_query));
  result_handler = result_handler_ptr.get();
  backend.declare_query(std::move(parsed_query), std::move(result_handler_ptr));
}

std::size_t
QueryRunner::send(uint64_t event_type, std::string name, int64_t price, int64_t time) {
  Types::Event event = {event_type,
                        {std::make_shared<Types::StringValue>(std::move(name)),
                         std::make_shared<Types::IntValue>(price)},
                        Types::IntValue(time)};
  backend.send_event_to_queries(event_type == POST ? news_info.id : stock_info.id, event);
  if (event_type == POST ? reads_news : reads_stock) {
    auto output = result_handler->wait_for_output(std::chrono::seconds(10));
    if (!output.has_value()) {
      FAIL("The query processed no event within the timeout");
    }
    last_output = std::move(output).value_or(Types::Enumerator{});
  } else {
    last_output = result_handler->get_enumerator();
  }
  return last_output.complex_events.size();
}

bool QueryRunner::last_output_is(uint64_t start,
                                 uint64_t end,
                                 std::size_t amount_of_events) const {
  return last_output.complex_events.size() == 1
         && last_output.complex_events[0].start == start
         && last_output.complex_events[0].end == end
         && last_output.complex_events[0].events.size() == amount_of_events;
}

std::vector<ComplexEventSummary> QueryRunner::last_complex_events() const {
  std::vector<ComplexEventSummary> out;
  for (const auto& complex_event : last_output.complex_events) {
    std::vector<int64_t> times;
    for (const Types::Event& event : complex_event.events) {
      // Every event is sent with a time: -1 is no position, so it can't match.
      times.push_back(event.primary_time.value_or(Types::IntValue(-1)).val);
    }
    std::sort(times.begin(), times.end());
    out.emplace_back(complex_event.start, complex_event.end, std::move(times));
  }
  std::sort(out.begin(), out.end());
  return out;
}

std::string QueryRunner::listed_formula() {
  const std::string query = backend.get_all_query_infos(std::nullopt).at(0).query_string;
  const std::string keyword = "\nWhere ";
  const std::size_t begin = query.find(keyword) + keyword.size();
  return query.substr(begin, query.find('\n', begin) - begin);
}
}  // namespace CORE::Internal::Evaluation::UnitTests
