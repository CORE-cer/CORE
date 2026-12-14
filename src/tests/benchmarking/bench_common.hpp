#pragma once

// Helpers for core_bench (core_bench.cpp): the stream declaration, a type-driven
// CSV reader and BenchEvaluator, which runs one query through the engine's real
// evaluation path. Errors throw. This replaced the hidden [.] harnesses that
// lived in the unit-test binary (pure_cpp_throughput.cpp, throughput_engine.cpp),
// retired in the cleanup round (guides/backlog.md item 21); git history has them.
//
// Every Tracy zone below is a plain ZoneScopedN: it is a real zone only in a
// --profiling build and compiles to nothing otherwise (see
// guides/benchmarking/08-tracy-profiling.md).
//
// Includers must include "quill/Backend.h" before this header: ANTLR's
// Recognizer.h #undefs EOF, which quill's bundled fmt needs, so quill must see
// it first.

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tracy/Tracy.hpp>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core_server/internal/ceql/cel_formula/formula/visitors/formula_to_logical_cea.hpp"
#include "core_server/internal/ceql/query/query.hpp"
#include "core_server/internal/ceql/query_transformer/annotate_predicates_with_new_physical_predicates.hpp"
#include "core_server/internal/coordination/catalog.hpp"
#include "core_server/internal/coordination/query_catalog.hpp"
#include "core_server/internal/evaluation/cea/cea.hpp"
#include "core_server/internal/evaluation/det_cea/det_cea.hpp"
#include "core_server/internal/evaluation/enumeration/tecs/enumerator.hpp"
#include "core_server/internal/evaluation/predicate_evaluator.hpp"
#include "core_server/internal/interface/modules/query/evaluators/single_evaluator.hpp"
#include "core_server/internal/optimizations/atom_order.hpp"
#include "core_server/internal/optimizations/atom_ordering_strategy.hpp"
#include "core_server/internal/optimizations/equality_switch_keys.hpp"
#include "core_server/internal/optimizations/leaf_cap_fallback_strategy.hpp"
#include "core_server/internal/optimizations/opaque_atom_merging_strategy.hpp"
#include "core_server/internal/optimizations/predicate_evaluation_strategy.hpp"
#include "core_server/internal/optimizations/short_circuit_strategy.hpp"
#include "core_server/internal/optimizations/split_granularity_strategy.hpp"
#include "core_server/internal/optimizations/string_equality_strategy.hpp"
#include "core_server/internal/optimizations/tree_layout_strategy.hpp"
#include "core_server/internal/parsing/ceql_query/parser.hpp"
#include "core_server/internal/parsing/stream_declaration/parser.hpp"
#include "core_server/library/components/result_handler/result_handler.hpp"
#include "core_server/library/components/result_handler/result_handler_types.hpp"
#include "shared/datatypes/bitset.hpp"
#include "shared/datatypes/catalog/attribute_info.hpp"
#include "shared/datatypes/catalog/stream_info.hpp"
#include "shared/datatypes/enumerator.hpp"
#include "shared/datatypes/event.hpp"
#include "shared/datatypes/eventWrapper.hpp"
#include "shared/datatypes/value.hpp"

namespace CORE::Internal::Benchmarking {

// Counts matches without formatting any output. Called synchronously by
// BenchEvaluator, on the calling thread.
class CountingResultHandler : public Library::Components::ResultHandler {
  size_t matches_ = 0;

 public:
  explicit CountingResultHandler(const QueryCatalog&)
      : Library::Components::ResultHandler(
          Library::Components::ResultHandlerType::CUSTOM) {}

  void handle_complex_event(
    std::optional<Internal::tECS::Enumerator>&& internal_enumerator) override {
    if (!internal_enumerator.has_value()) return;
    Types::Enumerator enumerator = get_query_catalog().convert_enumerator(
      std::move(internal_enumerator.value()));
    matches_ += enumerator.complex_events.size();
  }

  void start() override {}

  std::string get_identifier() const override { return "CountingResultHandler"; }

  size_t matches() const { return matches_; }
};

// Thrown for queries BenchEvaluator cannot run yet (PARTITION BY needs the
// routing in PartitionByQuery, see guides/backlog.md item 28).
struct UnsupportedQuery : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// Builds the same SingleEvaluator SimpleQuery::create_query builds (simple_query.hpp),
// then calls process_event() itself, synchronously, once per event: no Backend,
// no QuarantineManager, no worker threads. The predicate/automaton split comes
// from Tracy zones inside the real call; only --method split keeps a second copy
// of the predicate evaluator (the old copy-and-subtract method).
class BenchEvaluator {
 public:
  Types::StreamInfo add_stream_type(Types::StreamInfoParsed&& parsed) {
    return catalog_.add_stream_type(std::move(parsed));
  }

  // Declares a stream from its CEQL text (a dataset's declaration.core).
  Types::StreamInfo declare_stream(const std::string& declaration_text) {
    return add_stream_type(
      Parsing::StreamParser::parse_stream(declaration_text, catalog_));
  }

  // Compiles `query_text` into an evaluator, one Tracy zone per step (in the
  // order SimpleQuery::create_query runs them). Must run after add_stream_type.
  // `keep_predicate_copy` also keeps a copy of the predicate evaluator, for the
  // methods that evaluate predicates on their own: send_all_split (the old
  // copy-and-subtract method), and the replay decomposition below.
  void add_query(const std::string& query_text,
                 Optimizations::PredicateEvaluationStrategy strategy,
                 Optimizations::AtomOrderingStrategy atom_ordering,
                 Optimizations::StringEqualityStrategy string_equality,
                 Optimizations::TreeLayoutStrategy tree_layout,
                 Optimizations::OpaqueAtomMergingStrategy opaque_atom_merging,
                 bool keep_predicate_copy,
                 const Evaluation::EngineSwitches& switches = {},
                 Optimizations::ShortCircuitStrategy short_circuit =
                   Optimizations::ShortCircuitStrategy::Off,
                 size_t equality_switch_min_chain = 0,
                 Optimizations::EqualitySwitchKeys equality_switch_keys =
                   Optimizations::EqualitySwitchKeys::All,
                 std::shared_ptr<const Optimizations::AtomOrder> atom_order = nullptr,
                 Optimizations::SplitGranularity split_granularity =
                   Optimizations::SplitGranularity::Atoms,
                 Optimizations::LeafCapFallback leaf_cap_fallback =
                   Optimizations::LeafCapFallback::Direct) {
    ZoneScopedN("Bench::add_query");
    std::optional<CEQL::Query> parsed_query;
    {
      ZoneScopedN("Compile::parse");
      parsed_query.emplace(Parsing::QueryParser::parse_query(query_text, catalog_));
    }
    if (!parsed_query->partition_by.partition_attributes.empty()) {
      throw UnsupportedQuery("PARTITION BY is not supported by core_bench yet");
    }
    {
      ZoneScopedN("Compile::query_catalog");
      query_catalog_ = std::make_unique<QueryCatalog>(catalog_, *parsed_query);
    }

    std::vector<std::unique_ptr<CEA::PhysicalPredicate>> predicates;
    {
      ZoneScopedN("Compile::annotate_predicates");
      CEQL::AnnotatePredicatesWithNewPhysicalPredicates transformer(*query_catalog_);
      parsed_query.emplace(transformer(std::move(*parsed_query)));
      predicates = std::move(transformer.physical_predicates);
    }

    std::optional<Evaluation::PredicateEvaluator> tuple_evaluator;
    {
      // For minterm_tree this contains the whole tree build (MintermTree::* zones).
      ZoneScopedN("Compile::predicate_evaluator");
      tuple_evaluator.emplace(
        std::move(predicates),
        strategy,
        atom_ordering,
        string_equality,
        tree_layout,
        opaque_atom_merging,
        Evaluation::EvaluationContext{switches, query_catalog_->relevant_event_types()},
        short_circuit,
        equality_switch_min_chain,
        equality_switch_keys,
        std::move(atom_order),
        split_granularity,
        leaf_cap_fallback);
    }
    if (keep_predicate_copy) {
      // A cheap copy (shared_ptrs) that send_all_split evaluates on its own.
      predicate_copy_ = *tuple_evaluator;
    }

    // Two ZoneScopedN may never share a scope (each declares the same local),
    // hence one block per zone; Compile::cea nests inside the visitor's zone
    // only because it consumes the visitor's result while the visitor is alive.
    std::optional<CEA::CEA> nondet_cea;
    {
      ZoneScopedN("Compile::formula_to_logical_cea");
      CEQL::FormulaToLogicalCEA visitor(*query_catalog_);
      parsed_query->where.formula->accept_visitor(visitor);
      if (!parsed_query->select.is_star) {
        parsed_query->select.formula->accept_visitor(visitor);
      }
      {
        ZoneScopedN("Compile::cea");
        nondet_cea.emplace(std::move(visitor.current_cea));
      }
    }
    std::optional<CEA::DetCEA> cea;
    {
      ZoneScopedN("Compile::det_cea");
      cea.emplace(std::move(*nondet_cea));
    }

    {
      ZoneScopedN("Compile::evaluator");
      time_window_ = parsed_query->within.time_window;
      evaluator_ = std::make_unique<Interface::Module::Query::SingleEvaluator>(
        std::move(*cea),
        std::move(*tuple_evaluator),
        time_of_expiration_,
        parsed_query->consume_by.policy,
        parsed_query->limit,
        time_window_,
        *query_catalog_);
      handler_ = std::make_unique<CountingResultHandler>(*query_catalog_);
      // GenericQuery::start() does this on its worker thread; there is no such
      // thread here, so it must be done explicitly or the first match throws.
      handler_->set_query_catalog(*query_catalog_);
    }
  }

  // Feeds every event through the real evaluation path. Each iteration is one
  // Bench::event zone: wrapping the event, process_event (predicates, automaton,
  // enumeration) and handing the result to the counting handler.
  void send_all(const std::vector<std::shared_ptr<Types::Event>>& events) {
    for (const auto& event : events) {
      ZoneScopedN("Bench::event");
      Types::EventWrapper wrapper(event);
      std::optional<tECS::Enumerator> output = evaluator_->process_event(
        std::move(wrapper));
      handler_->handle_complex_event(std::move(output));
    }
  }

  struct SplitTiming {
    double predicate_s;
    double process_s;
  };

  // The old copy-and-subtract method (ported from the retired DirectEvaluator::
  // send_all_split), kept so it can be compared with the others in the same
  // binary (backlog item 23): per event, time a standalone call to
  // the predicate-evaluator copy (predicate_s), then time the real
  // process_event (process_s, which includes wrapping the event and the real
  // predicate evaluation again). "Automaton" is process_s - predicate_s.
  SplitTiming send_all_split(const std::vector<std::shared_ptr<Types::Event>>& events) {
    if (!predicate_copy_)
      throw std::logic_error("add_query was called without keep_predicate_copy");
    double predicate_s = 0.0;
    double process_s = 0.0;
    for (const auto& event : events) {
      Types::EventWrapper predicate_wrapper(event);
      auto t0 = std::chrono::steady_clock::now();
      (void)(*predicate_copy_)(predicate_wrapper);
      auto t1 = std::chrono::steady_clock::now();

      Types::EventWrapper wrapper(event);
      std::optional<tECS::Enumerator> output = evaluator_->process_event(
        std::move(wrapper));
      auto t2 = std::chrono::steady_clock::now();

      handler_->handle_complex_event(std::move(output));
      predicate_s += std::chrono::duration<double>(t1 - t0).count();
      process_s += std::chrono::duration<double>(t2 - t1).count();
    }
    return {predicate_s, process_s};
  }

  // ---- Replay decomposition (guides/backlog.md item 29) --------------------
  // Each method below is one whole-run loop, timed by core_bench as a single
  // plain-chrono interval (no timers inside). Every loop wraps each event, as
  // send_all does. With the recorded bitsets, the four numbers are
  //   predicate = P - H, automaton = A_no_out - H, output = A_out - A_no_out
  // (see guides/benchmarking/09-replay-decomposition.md for the derivation and
  // the correctness checks).

  // Untimed: each event's predicate bitset, computed with the predicate copy.
  std::vector<Bitset>
  record_bitsets(const std::vector<std::shared_ptr<Types::Event>>& events) {
    Evaluation::PredicateEvaluator& predicates = predicate_copy();
    std::vector<Bitset> bitsets;
    bitsets.reserve(events.size());
    for (const auto& event : events) {
      Types::EventWrapper wrapper(event);
      bitsets.push_back(predicates(wrapper));
    }
    return bitsets;
  }

  // P: wrap + evaluate predicates + sink. Returns the checksum of the bitsets.
  uint64_t send_predicates_only(const std::vector<std::shared_ptr<Types::Event>>& events) {
    Evaluation::PredicateEvaluator& predicates = predicate_copy();
    uint64_t checksum = kChecksumSeed;
    for (const auto& event : events) {
      Types::EventWrapper wrapper(event);
      // evaluate(): the path the engine takes, so P includes item 35's switch.
      checksum = fold_checksum(predicates.evaluate(wrapper), checksum);
    }
    return checksum;
  }

  // H: wrap + read the recorded bitset + sink. The harness cost the other
  // loops share; same checksum as send_predicates_only when replay is faithful.
  uint64_t send_calibration(const std::vector<std::shared_ptr<Types::Event>>& events,
                            const std::vector<Bitset>& bitsets) {
    uint64_t checksum = kChecksumSeed;
    for (size_t i = 0; i < events.size(); i++) {
      Types::EventWrapper wrapper(events[i]);
      checksum = fold_checksum(bitsets[i], checksum);
    }
    return checksum;
  }

  // A_out (convert_output = true): wrap + read the recorded bitset + the
  // automaton + the counting handler, which converts every output.
  // A_no_out (convert_output = false): the same, but the result is dropped
  // unconverted, so output conversion is left out.
  void send_all_replay(const std::vector<std::shared_ptr<Types::Event>>& events,
                       const std::vector<Bitset>& bitsets,
                       bool convert_output) {
    for (size_t i = 0; i < events.size(); i++) {
      Types::EventWrapper wrapper(events[i]);
      std::optional<tECS::Enumerator> output = evaluator_->process_event(std::move(wrapper),
                                                                         bitsets[i]);
      if (convert_output) {
        handler_->handle_complex_event(std::move(output));
      }
    }
  }

  // One event at a time, for the replay unit test: the event goes through the
  // real path (`recorded` null) or the replay path (`recorded` set), and its
  // output, if any, is converted into complex events (empty when none).
  Types::Enumerator process_and_convert(const std::shared_ptr<Types::Event>& event,
                                        const Bitset* recorded = nullptr) {
    Types::EventWrapper wrapper(event);
    std::optional<tECS::Enumerator> output = recorded != nullptr
                                               ? evaluator_->process_event(std::move(
                                                                             wrapper),
                                                                           *recorded)
                                               : evaluator_->process_event(
                                                   std::move(wrapper));
    if (!output.has_value()) return Types::Enumerator{};
    return query_catalog_->convert_enumerator(std::move(output.value()));
  }

  // An order- and position-sensitive checksum (FNV-1a style) over the set bits
  // of each bitset, plus a separator per event. Cheap, and it keeps the
  // compiler from dropping the predicate-only and calibration loops.
  static constexpr uint64_t kChecksumSeed = 0xcbf29ce484222325ULL;

  static uint64_t fold_checksum(const Bitset& bitset, uint64_t checksum) {
    constexpr uint64_t kPrime = 0x100000001b3ULL;
    for (size_t i = bitset.find_first(); i != Bitset::npos; i = bitset.find_next(i)) {
      checksum = (checksum ^ (i + 1)) * kPrime;
    }
    return (checksum ^ 0xffU) * kPrime;
  }

  // Whether the compiled query reads events of this type at all. The engine
  // only routes relevant event types to a query (base_policy.hpp), so the
  // benchmark filters the same way, before the measured loop.
  bool is_relevant(Types::UniqueEventTypeId event_type) const {
    return query_catalog_->is_unique_event_id_relevant_to_query(event_type);
  }

  size_t matches() const { return handler_->matches(); }

  // The query's optimized evaluator (null for the baseline), for the walk
  // benchmark (core_bench --method walk / walk_eval). Needs keep_predicate_copy.
  std::shared_ptr<Optimizations::OptimizedPredicateEvaluator> optimized_evaluator() {
    return predicate_copy().optimized_evaluator;
  }

  // The baseline's tests on one event (core_bench --path-diff baseline...,
  // backlog item 39; PredicateEvaluator::debug_tests). Needs
  // keep_predicate_copy and a baseline strategy.
  Evaluation::PredicateEvaluator::TestCount
  baseline_tests(Types::EventWrapper& event, CEA::TestCounter& counter) {
    return predicate_copy().debug_tests(event, counter);
  }

 private:
  Evaluation::PredicateEvaluator& predicate_copy() {
    if (!predicate_copy_.has_value())
      throw std::logic_error("add_query was called without keep_predicate_copy");
    return predicate_copy_.value();
  }

  std::optional<Evaluation::PredicateEvaluator> predicate_copy_;
  Catalog catalog_;
  std::unique_ptr<QueryCatalog> query_catalog_;
  std::atomic<uint64_t> time_of_expiration_{0};
  CEQL::Within::TimeWindow time_window_;
  std::unique_ptr<Interface::Module::Query::SingleEvaluator> evaluator_;
  std::unique_ptr<CountingResultHandler> handler_;
};

inline std::string read_file(const std::string& path) {
  std::ifstream in(path);
  if (!in.is_open()) throw std::runtime_error("cannot open " + path);
  std::ostringstream buf;
  buf << in.rdbuf();
  return buf.str();
}

// An atom order file (backlog items 20/57), as core_bench --order-search
// writes it: one line per event type, `<event type id>\t<permutation>`, the
// permutation as space-separated discovery indices (see
// optimizations/atom_order.hpp); anything after a `#`, and blank lines, are
// ignored (the writer puts the atoms there for people to read).
inline std::shared_ptr<const Optimizations::AtomOrder>
read_atom_order(const std::string& path) {
  std::ifstream in(path);
  if (!in.is_open()) throw std::runtime_error("cannot open atom order file " + path);
  auto order = std::make_shared<Optimizations::AtomOrder>();
  std::string line;
  while (std::getline(in, line)) {
    if (const size_t hash = line.find('#'); hash != std::string::npos) line.resize(hash);
    std::istringstream fields(line);
    uint64_t event_type = 0;
    if (!(fields >> event_type)) continue;  // blank or comment-only line
    std::vector<size_t> permutation;
    size_t index = 0;
    while (fields >> index) permutation.push_back(index);
    if (permutation.empty()) {
      throw std::runtime_error("atom order file " + path + ": no order for event type "
                               + std::to_string(event_type));
    }
    order->per_event_type[static_cast<Types::UniqueEventTypeId>(event_type)] = std::move(
      permutation);
  }
  return order;
}

// Any dataset, typed by its declared stream (same rules as tests/e2e/csv_parser.py):
// the first line is a header and is skipped; a line without a comma is a replay
// delay (.corecsv) and is skipped - no sleeping, this measures evaluation only;
// otherwise field 0 is the event-type name and the rest are the attributes in
// declaration order. A PRIMARY_TIME attribute is also the event's primary time.
// No quoting: fields must not contain commas. Reads at most `max_events` (0 = all).
inline std::vector<std::shared_ptr<Types::Event>>
read_events_generic(const std::string& csv_path,
                    const Types::StreamInfo& stream_info,
                    size_t max_events) {
  std::unordered_map<std::string, const Types::EventInfo*> by_name;
  for (const Types::EventInfo& info : stream_info.events_info) by_name[info.name] = &info;

  std::vector<std::shared_ptr<Types::Event>> events;
  std::ifstream in(csv_path);
  if (!in.is_open()) throw std::runtime_error("cannot open " + csv_path);
  std::string line;
  std::getline(in, line);  // header
  while (std::getline(in, line)) {
    if (max_events != 0 && events.size() >= max_events) break;
    if (line.empty() || line.find(',') == std::string::npos) continue;
    std::vector<std::string> fields;
    std::stringstream ss(line);
    std::string field;
    while (std::getline(ss, field, ',')) fields.push_back(field);

    auto it = by_name.find(fields[0]);
    if (it == by_name.end()) throw std::runtime_error("unknown event type in: " + line);
    const Types::EventInfo& info = *it->second;
    if (fields.size() != info.attributes_info.size() + 1) {
      throw std::runtime_error("field count mismatch for " + info.name + ": " + line);
    }

    std::vector<std::unique_ptr<Types::Value>> attrs;
    std::optional<Types::IntValue> primary_time;
    for (size_t i = 0; i < info.attributes_info.size(); i++) {
      const std::string& text = fields[i + 1];
      switch (info.attributes_info[i].value_type) {
        case Types::ValueTypes::INT64:
          attrs.push_back(std::make_unique<Types::IntValue>(std::stoll(text)));
          break;
        case Types::ValueTypes::PRIMARY_TIME:
          attrs.push_back(std::make_unique<Types::IntValue>(std::stoll(text)));
          primary_time.emplace(std::stoll(text));
          break;
        case Types::ValueTypes::DOUBLE:
          attrs.push_back(std::make_unique<Types::DoubleValue>(std::stod(text)));
          break;
        case Types::ValueTypes::BOOL:
          attrs.push_back(
            std::make_unique<Types::BoolValue>(text == "true" || text == "True"));
          break;
        case Types::ValueTypes::STRING_VIEW:
          attrs.push_back(std::make_unique<Types::StringValue>(text));
          break;
        default:
          throw std::runtime_error("unsupported attribute type in " + info.name);
      }
    }
    events.push_back(
      std::make_shared<Types::Event>(info.id, std::move(attrs), primary_time));
  }
  return events;
}

}  // namespace CORE::Internal::Benchmarking
