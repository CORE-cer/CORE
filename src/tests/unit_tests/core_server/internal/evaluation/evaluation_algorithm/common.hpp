#pragma once

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "core_server/internal/coordination/query_catalog.hpp"
#include "core_server/internal/evaluation/enumeration/tecs/enumerator.hpp"
#include "core_server/internal/interface/backend.hpp"
#include "core_server/library/components/result_handler/result_handler.hpp"
#include "core_server/library/components/result_handler/result_handler_types.hpp"
#include "shared/datatypes/catalog/stream_info.hpp"
#include "shared/datatypes/enumerator.hpp"
#include "shared/datatypes/event.hpp"

namespace CORE::Internal::Evaluation::UnitTests {
class DirectOutputTestResultHandler : public Library::Components::ResultHandler {
  bool ready = false;

  std::condition_variable cv;
  std::mutex output_mutex;
  Types::Enumerator output;

 public:
  DirectOutputTestResultHandler(const QueryCatalog& query_catalog)
      : CORE::Library::Components::ResultHandler(
          Library::Components::ResultHandlerType::CUSTOM) {}

  void handle_complex_event(
    std::optional<Internal::tECS::Enumerator>&& internal_enumerator) override {
    Types::Enumerator enumerator;
    if (internal_enumerator.has_value()) {
      enumerator = get_query_catalog().convert_enumerator(
        std::move(internal_enumerator.value()));
    }
    std::unique_lock lk(output_mutex);

    cv.wait(lk, [this] { return !ready; });

    output = enumerator;
    ready = true;

    lk.unlock();
    cv.notify_one();
  }

  Types::Enumerator get_enumerator() {
    return wait_for_output(std::chrono::milliseconds(500)).value_or(Types::Enumerator{});
  }

  // The output of the next event the query processed, which may hold no
  // complex events, or nothing if the query processed none before the timeout.
  std::optional<Types::Enumerator> wait_for_output(std::chrono::milliseconds timeout) {
    std::unique_lock lk(output_mutex);

    std::optional<Types::Enumerator> enumerator;
    cv.wait_for(lk, timeout, [this] { return ready; });

    if (ready) {
      enumerator = output;
    }
    ready = false;

    lk.unlock();
    cv.notify_one();

    return enumerator;
  }

  void start() override {}

  std::string get_identifier() const override { return "DirectOutputTestResultHandler"; }
};

class IndirectOutputTestResultHandler : public Library::Components::ResultHandler {
  bool ready = false;

  std::condition_variable cv;
  std::mutex output_mutex;
  Types::Enumerator output;

 public:
  IndirectOutputTestResultHandler(const QueryCatalog& query_catalog)
      : CORE::Library::Components::ResultHandler(
          Library::Components::ResultHandlerType::CUSTOM) {}

  void handle_complex_event(
    std::optional<Internal::tECS::Enumerator>&& internal_enumerator) override {
    Types::Enumerator enumerator;
    if (internal_enumerator.has_value()) {
      enumerator = get_query_catalog().convert_enumerator(
        std::move(internal_enumerator.value()));
    }
    std::unique_lock lk(output_mutex);

    cv.wait(lk, [this] { return !ready; });

    output = enumerator;
    ready = true;

    lk.unlock();
    cv.notify_one();
  }

  Types::Enumerator get_enumerator() {
    std::unique_lock lk(output_mutex);

    Types::Enumerator enumerator;
    cv.wait_for(lk, std::chrono::milliseconds(500), [this] { return ready; });

    if (ready) {
      enumerator = output;
    }
    ready = false;

    lk.unlock();
    cv.notify_one();

    return enumerator;
  }

  void start() override {}

  std::string get_identifier() const override {
    return "IndirectOutputTestResultHandler";
  }
};

bool is_the_same_as(Types::Event event, uint64_t event_type_id, std::string name);

bool is_the_same_as(Types::Event event,
                    uint64_t event_type_id,
                    std::string name,
                    int64_t value);

bool is_the_same_as(Types::Event event,
                    uint64_t event_type_id,
                    std::string name,
                    int64_t value1,
                    int64_t value2);

Types::StreamInfo basic_stock_declaration(Interface::Backend<>& backend);

Types::StreamInfo primary_time_stock_declaration(Interface::Backend<>& backend);

inline constexpr uint64_t SELL = 0;
inline constexpr uint64_t BUY = 1;
inline constexpr uint64_t POST = 2;

// A complex event as its start, its end and the times of its events, sorted.
using ComplexEventSummary = std::tuple<uint64_t, uint64_t, std::vector<int64_t>>;

// Runs a query over the stream Stock (SELL and BUY) and the stream News
// (POST), both with the attributes name, price and time.
struct QueryRunner {
  Internal::Interface::Backend<> backend;
  DirectOutputTestResultHandler* result_handler = nullptr;
  Types::StreamInfo stock_info;
  Types::StreamInfo news_info;
  bool reads_stock;
  bool reads_news;
  Types::Enumerator last_output;

  explicit QueryRunner(const std::string& where_clause,
                       const std::string& select_list = "*",
                       const std::string& from_streams = "Stock");

  // Sends an event of Stock (or of News, for POST) and returns the amount of
  // complex events it outputs. Fails if the event's stream is in FROM and the
  // query doesn't process it.
  std::size_t send(uint64_t event_type, std::string name, int64_t price, int64_t time);

  // Whether the last event sent output exactly one complex event with the
  // given interval and amount of captured events.
  bool last_output_is(uint64_t start, uint64_t end, std::size_t amount_of_events) const;

  // The complex events the last event sent output, sorted.
  std::vector<ComplexEventSummary> last_complex_events() const;

  // The formula of the query's text as the catalog lists it.
  std::string listed_formula();
};
}  // namespace CORE::Internal::Evaluation::UnitTests
