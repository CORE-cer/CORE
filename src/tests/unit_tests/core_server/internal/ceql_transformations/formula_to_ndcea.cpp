#include <algorithm>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/internal/catch_decomposer.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

#include "core_server/internal/ceql/cel_formula/formula/visitors/formula_to_logical_cea.hpp"
#include "core_server/internal/ceql/query/query.hpp"
#include "core_server/internal/ceql/query_transformer/annotate_predicates_with_new_physical_predicates.hpp"
#include "core_server/internal/coordination/catalog.hpp"
#include "core_server/internal/coordination/query_catalog.hpp"
#include "core_server/internal/evaluation/logical_cea/logical_cea.hpp"
#include "core_server/internal/evaluation/logical_cea/transformations/constructions/intersection.hpp"
#include "core_server/internal/evaluation/logical_cea/transformations/constructions/not_atomic.hpp"
#include "core_server/internal/evaluation/logical_cea/transformations/optimizations/add_unique_initial_state.hpp"
#include "core_server/internal/evaluation/predicate_set.hpp"
#include "core_server/internal/parsing/ceql_query/parser.hpp"
#include "shared/datatypes/bitset.hpp"
#include "shared/datatypes/catalog/attribute_info.hpp"
#include "shared/datatypes/catalog/datatypes.hpp"
#include "shared/datatypes/catalog/stream_info.hpp"
#include "tests/unit_tests/workaround.hpp"

namespace CORE::Internal::CEQL::UnitTests::FormulaToLogicalCEATests {

using CORE::Bitset;

std::string create_query(std::string clause) {
  // clang-format off
  return "SELECT ALL * \n"
         "FROM S\n"
         "WHERE " + clause + " WITHIN 4 EVENTS\n";
  // clang-format on
}

TEST_CASE("Basic Event Type", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S",
                                                           {
                                                             {"H", {}},
                                                           }});
  auto query = Parsing::QueryParser::parse_query(create_query("H"), catalog);
  QueryCatalog query_catalog(catalog, query);
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  REQUIRE(cea.amount_of_states == 2);
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 0);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b10),
                                               Bitset::from_ulong(0b10)),
                             0b10,
                             1));
  REQUIRE(cea.initial_states == 0b1);
  REQUIRE(cea.final_states == 0b10);
}

TEST_CASE("Basic Event Type Filtered", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::AttributeInfo Int("Int", Types::ValueTypes::INT64);
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {Int}}}});
  auto query = Parsing::QueryParser::parse_query(create_query("H FILTER H[Int > 2]"),
                                                 catalog);
  QueryCatalog query_catalog(catalog, query);
  AnnotatePredicatesWithNewPhysicalPredicates transformer(query_catalog);
  query = transformer(std::move(query));
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  REQUIRE(cea.amount_of_states == 2);
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 0);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b110),
                                               Bitset::from_ulong(0b110)),
                             0b10,
                             1));
  REQUIRE(cea.initial_states == 0b1);
  REQUIRE(cea.final_states == 0b10);
}

TEST_CASE("Or Formula", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {}}, {"S", {}}}});
  auto query = Parsing::QueryParser::parse_query(create_query("H OR S"), catalog);
  QueryCatalog query_catalog(catalog, query);
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  REQUIRE(cea.amount_of_states == 4);
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.transitions[2].size() == 1);
  REQUIRE(cea.transitions[3].size() == 0);
  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 0);
  REQUIRE(cea.epsilon_transitions[2].size() == 0);
  REQUIRE(cea.epsilon_transitions[3].size() == 0);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b10),
                                               Bitset::from_ulong(0b10)),
                             0b100,
                             1));
  REQUIRE(cea.transitions[2][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b100),
                                               Bitset::from_ulong(0b100)),
                             0b1000,
                             3));
  REQUIRE(cea.initial_states == 0b101);
  REQUIRE(cea.final_states == 0b1010);
}

TEST_CASE("Sequencing Formula", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {}}, {"S", {}}}});
  auto query = Parsing::QueryParser::parse_query(create_query("H ; S"), catalog);
  QueryCatalog query_catalog(catalog, query);
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  INFO(cea.to_string());
  REQUIRE(cea.amount_of_states == 4);
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.transitions[2].size() == 2);
  REQUIRE(cea.transitions[3].size() == 0);
  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 1);
  REQUIRE(cea.epsilon_transitions[2].size() == 0);
  REQUIRE(cea.epsilon_transitions[3].size() == 0);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b010),
                                               Bitset::from_ulong(0b010)),
                             0b100,
                             1));
  REQUIRE(cea.transitions[2][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b100),
                                               Bitset::from_ulong(0b100)),
                             0b1000,
                             3));
  REQUIRE(cea.transitions[2][1]
          == std::make_tuple(CEA::PredicateSet(CEA::PredicateSet::Type::Tautology), 0, 2));
  REQUIRE(cea.epsilon_transitions[1].contains(2));
  REQUIRE(cea.initial_states == 0b1);
  REQUIRE(cea.final_states == 0b1000);
}

TEST_CASE("Contiguous Iteration Formula", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S",
                                                           {
                                                             {"H", {}},
                                                           }});
  auto query = Parsing::QueryParser::parse_query(create_query("H:+"), catalog);
  QueryCatalog query_catalog(catalog, query);
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  REQUIRE(cea.amount_of_states == 2);
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 1);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b10),
                                               Bitset::from_ulong(0b10)),
                             0b10,
                             1));
  REQUIRE(cea.epsilon_transitions[1].contains(0));
  REQUIRE(cea.initial_states == 0b1);
  REQUIRE(cea.final_states == 0b10);
}

TEST_CASE("Non-Contiguous Iteration Formula", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S",
                                                           {
                                                             {"H", {}},
                                                           }});
  auto query = Parsing::QueryParser::parse_query(create_query("H+"), catalog);
  QueryCatalog query_catalog(catalog, query);
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;

  REQUIRE(cea.amount_of_states == 3);
  REQUIRE(cea.initial_states == 0b001);
  REQUIRE(cea.final_states == 0b010);

  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.transitions[2].size() == 1);

  REQUIRE(std::count(cea.transitions[0].begin(),
                     cea.transitions[0].end(),
                     std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b010),
                                                       Bitset::from_ulong(0b010)),
                                     0b10,
                                     1)));
  REQUIRE(std::count(cea.transitions[2].begin(),
                     cea.transitions[2].end(),
                     std::make_tuple(CEA::PredicateSet(CEA::PredicateSet::Type::Tautology),
                                     false,
                                     2)));

  REQUIRE(cea.epsilon_transitions[1].size() == 1);
  REQUIRE(cea.epsilon_transitions[2].size() == 1);
  REQUIRE(cea.epsilon_transitions[1].contains(2));
  REQUIRE(cea.epsilon_transitions[2].contains(0));
}

TEST_CASE("Projection Formula", "[CEQL To LogicalCEA]") {
  // No Projection currently in syntax.
}

TEST_CASE("As Formula", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S",
                                                           {
                                                             {"H", {}},
                                                           }});
  auto query = Parsing::QueryParser::parse_query(create_query("H AS X"), catalog);
  QueryCatalog query_catalog(catalog, query);
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  REQUIRE(cea.amount_of_states == 2);
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 0);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b10),
                                               Bitset::from_ulong(0b10)),
                             0b110,
                             1));
  REQUIRE(cea.initial_states == 0b1);
  REQUIRE(cea.final_states == 0b10);
}

TEST_CASE("Basic Not Formula", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S",
                                                           {
                                                             {"H", {}},
                                                           }});
  auto query = Parsing::QueryParser::parse_query(create_query("NOT (H)"), catalog);
  QueryCatalog query_catalog(catalog, query);
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  INFO(cea.to_string());
  REQUIRE(cea.amount_of_states == 2);
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 0);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b10),
                                               Bitset::from_ulong(0b00)),
                             0b00,
                             1));
  REQUIRE(cea.initial_states == 0b1);
  REQUIRE(cea.final_states == 0b10);
}

TEST_CASE("Basic Not Filtered", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::AttributeInfo Int("Int", Types::ValueTypes::INT64);
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {Int}}}});
  auto query = Parsing::QueryParser::parse_query(create_query("NOT (H FILTER H[Int > "
                                                              "2])"),
                                                 catalog);
  QueryCatalog query_catalog(catalog, query);
  AnnotatePredicatesWithNewPhysicalPredicates transformer(query_catalog);
  query = transformer(std::move(query));
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  INFO(cea.to_string());
  REQUIRE(cea.amount_of_states == 2);
  REQUIRE(cea.transitions[0].size() == 2);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 0);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b010),
                                               Bitset::from_ulong(0b00)),
                             0b00,
                             1));
  REQUIRE(cea.transitions[0][1]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b100),
                                               Bitset::from_ulong(0b00)),
                             0b00,
                             1));
  REQUIRE(cea.initial_states == 0b1);
  REQUIRE(cea.final_states == 0b10);
}

TEST_CASE("Basic Not Sequencing Formula", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S",
                                                           {
                                                             {"H", {}},
                                                           }});
  auto query = Parsing::QueryParser::parse_query(create_query("H; NOT (H)"), catalog);
  QueryCatalog query_catalog(catalog, query);
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  INFO(cea.to_string());
  REQUIRE(cea.amount_of_states == 4);
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.transitions[2].size() == 2);
  REQUIRE(cea.transitions[3].size() == 0);
  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 1);
  REQUIRE(cea.epsilon_transitions[2].size() == 0);
  REQUIRE(cea.epsilon_transitions[3].size() == 0);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b010),
                                               Bitset::from_ulong(0b010)),
                             0b010,
                             1));
  REQUIRE(cea.transitions[2][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b010),
                                               Bitset::from_ulong(0b000)),
                             0b00,
                             3));
  REQUIRE(cea.transitions[2][1]
          == std::make_tuple(CEA::PredicateSet(CEA::PredicateSet::Type::Tautology), 0, 2));
  REQUIRE(cea.epsilon_transitions[1].contains(2));
  REQUIRE(cea.initial_states == 0b1);
  REQUIRE(cea.final_states == 0b1000);
}

TEST_CASE("Not event with sequence", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {}}, {"S", {}}}});
  auto query = Parsing::QueryParser::parse_query(create_query("H; NOT(H); S"), catalog);
  QueryCatalog query_catalog(catalog, query);
  AnnotatePredicatesWithNewPhysicalPredicates transformer(query_catalog);
  query = transformer(std::move(query));
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  INFO(cea.to_string());
  REQUIRE(cea.amount_of_states == 6);
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.transitions[2].size() == 2);
  REQUIRE(cea.transitions[3].size() == 0);
  REQUIRE(cea.transitions[4].size() == 2);
  REQUIRE(cea.transitions[5].size() == 0);
  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 1);
  REQUIRE(cea.epsilon_transitions[2].size() == 0);
  REQUIRE(cea.epsilon_transitions[3].size() == 1);
  REQUIRE(cea.epsilon_transitions[4].size() == 0);
  REQUIRE(cea.epsilon_transitions[5].size() == 0);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b10),
                                               Bitset::from_ulong(0b10)),
                             0b100,
                             1));
  REQUIRE(cea.transitions[2][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b10),
                                               Bitset::from_ulong(0b00)),
                             0b00,
                             3));
  REQUIRE(cea.transitions[4][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b100),
                                               Bitset::from_ulong(0b100)),
                             0b1000,
                             5));
  REQUIRE(cea.transitions[2][1]
          == std::make_tuple(CEA::PredicateSet(CEA::PredicateSet::Type::Tautology), 0, 2));
  REQUIRE(cea.transitions[4][1]
          == std::make_tuple(CEA::PredicateSet(CEA::PredicateSet::Type::Tautology), 0, 4));
  REQUIRE(cea.epsilon_transitions[1].contains(2));
  REQUIRE(cea.epsilon_transitions[3].contains(4));
  REQUIRE(cea.initial_states == 0b1);
  REQUIRE(cea.final_states == 0b100000);
}

TEST_CASE("Not event with sequence 2", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {}}, {"S", {}}}});
  auto query = Parsing::QueryParser::parse_query(create_query("S; NOT(H); S"), catalog);
  QueryCatalog query_catalog(catalog, query);
  AnnotatePredicatesWithNewPhysicalPredicates transformer(query_catalog);
  query = transformer(std::move(query));
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  INFO(cea.to_string());
  REQUIRE(cea.amount_of_states == 6);
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.transitions[2].size() == 2);
  REQUIRE(cea.transitions[3].size() == 0);
  REQUIRE(cea.transitions[4].size() == 2);
  REQUIRE(cea.transitions[5].size() == 0);
  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 1);
  REQUIRE(cea.epsilon_transitions[2].size() == 0);
  REQUIRE(cea.epsilon_transitions[3].size() == 1);
  REQUIRE(cea.epsilon_transitions[4].size() == 0);
  REQUIRE(cea.epsilon_transitions[5].size() == 0);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b100),
                                               Bitset::from_ulong(0b100)),
                             0b1000,
                             1));
  REQUIRE(cea.transitions[2][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b10),
                                               Bitset::from_ulong(0b00)),
                             0b00,
                             3));
  REQUIRE(cea.transitions[4][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b100),
                                               Bitset::from_ulong(0b100)),
                             0b1000,
                             5));
  REQUIRE(cea.transitions[2][1]
          == std::make_tuple(CEA::PredicateSet(CEA::PredicateSet::Type::Tautology), 0, 2));
  REQUIRE(cea.transitions[4][1]
          == std::make_tuple(CEA::PredicateSet(CEA::PredicateSet::Type::Tautology), 0, 4));
  REQUIRE(cea.epsilon_transitions[1].contains(2));
  REQUIRE(cea.epsilon_transitions[3].contains(4));
  REQUIRE(cea.initial_states == 0b1);
  REQUIRE(cea.final_states == 0b100000);
}

TEST_CASE("Not event with sequence 3", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {}}, {"S", {}}}});
  auto query = Parsing::QueryParser::parse_query(create_query("(H: NOT(S) :+: S) OR "
                                                              "(H:S)"),
                                                 catalog);
  QueryCatalog query_catalog(catalog, query);
  AnnotatePredicatesWithNewPhysicalPredicates transformer(query_catalog);
  query = transformer(std::move(query));
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  CEA::LogicalCEA cea = visitor.current_cea;
  INFO(cea.to_string());
  REQUIRE(cea.amount_of_states == 10);
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[1].size() == 0);
  REQUIRE(cea.transitions[2].size() == 1);
  REQUIRE(cea.transitions[3].size() == 0);
  REQUIRE(cea.transitions[4].size() == 1);
  REQUIRE(cea.transitions[5].size() == 0);
  REQUIRE(cea.transitions[6].size() == 1);
  REQUIRE(cea.transitions[7].size() == 0);
  REQUIRE(cea.transitions[8].size() == 1);
  REQUIRE(cea.transitions[9].size() == 0);

  REQUIRE(cea.epsilon_transitions[0].size() == 0);
  REQUIRE(cea.epsilon_transitions[1].size() == 1);
  REQUIRE(cea.epsilon_transitions[2].size() == 0);
  REQUIRE(cea.epsilon_transitions[3].size() == 2);
  REQUIRE(cea.epsilon_transitions[4].size() == 0);
  REQUIRE(cea.epsilon_transitions[5].size() == 0);
  REQUIRE(cea.epsilon_transitions[6].size() == 0);
  REQUIRE(cea.epsilon_transitions[7].size() == 1);
  REQUIRE(cea.epsilon_transitions[8].size() == 0);
  REQUIRE(cea.epsilon_transitions[9].size() == 0);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b10),
                                               Bitset::from_ulong(0b10)),
                             0b100,
                             1));
  REQUIRE(cea.transitions[2][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b100),
                                               Bitset::from_ulong(0b000)),
                             0b0000,
                             3));
  REQUIRE(cea.transitions[4][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b100),
                                               Bitset::from_ulong(0b100)),
                             0b1000,
                             5));
  REQUIRE(cea.transitions[6][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b10),
                                               Bitset::from_ulong(0b10)),
                             0b100,
                             7));
  REQUIRE(cea.transitions[8][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b100),
                                               Bitset::from_ulong(0b100)),
                             0b1000,
                             9));
  REQUIRE(cea.epsilon_transitions[1].contains(2));
  REQUIRE(cea.epsilon_transitions[3].contains(2));
  REQUIRE(cea.epsilon_transitions[3].contains(4));
  REQUIRE(cea.epsilon_transitions[7].contains(8));
  REQUIRE(cea.initial_states == 0b1000001);
  REQUIRE(cea.final_states == 0b1000100000);
}

CEA::LogicalCEA build_logical_cea(Catalog& catalog, std::string clause) {
  auto query = Parsing::QueryParser::parse_query(create_query(clause), catalog);
  QueryCatalog query_catalog(catalog, query);
  AnnotatePredicatesWithNewPhysicalPredicates transformer(query_catalog);
  query = transformer(std::move(query));
  auto visitor = FormulaToLogicalCEA(query_catalog);
  query.where.formula->accept_visitor(visitor);
  return visitor.current_cea;
}

// Whether a NOT automaton reads an event with the given predicate evaluation.
bool not_cea_reads(const CEA::LogicalCEA& cea, uint64_t evaluation) {
  REQUIRE(cea.amount_of_states == 2);
  REQUIRE(cea.initial_states == 0b1);
  REQUIRE(cea.final_states == 0b10);
  REQUIRE(cea.transitions[1].empty());
  bool reads = false;
  for (const auto& [predicate, marks, target] : cea.transitions[0]) {
    REQUIRE(marks.none());
    REQUIRE(target == 1);
    reads = reads || predicate.is_satisfied_by(Bitset::from_ulong(evaluation, 8));
  }
  return reads;
}

TEST_CASE("Not negates the whole OR of filters", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::AttributeInfo Int("Int", Types::ValueTypes::INT64);
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {Int}}}});
  // Bit 1 is the event type H, bits 2 and 3 are the filters.
  auto cea = build_logical_cea(catalog, "NOT (H FILTER H[Int > 2] OR H[Int < 0])");
  INFO(cea.to_string());
  for (uint64_t evaluation = 0; evaluation < 16; evaluation++) {
    bool is_h = (evaluation & 0b10) != 0;
    bool satisfies_a_filter = (evaluation & 0b1100) != 0;
    INFO("Evaluation: " + std::to_string(evaluation));
    REQUIRE(not_cea_reads(cea, evaluation) == !(is_h && satisfies_a_filter));
  }
}

TEST_CASE("Not negates an OR of event types", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {}}, {"T", {}}}});
  // Bits 1 and 2 are the event types H and T.
  auto not_cea = build_logical_cea(catalog, "NOT (H OR T)");
  INFO(not_cea.to_string());
  for (uint64_t evaluation = 0; evaluation < 16; evaluation++) {
    bool is_h_or_t = (evaluation & 0b110) != 0;
    INFO("Evaluation: " + std::to_string(evaluation));
    REQUIRE(not_cea_reads(not_cea, evaluation) == !is_h_or_t);
  }
}

TEST_CASE("Not of an empty atomic formula reads every event", "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {}}}});
  auto cea = build_logical_cea(catalog, "NOT ((H AS x) AND H)");
  INFO(cea.to_string());
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(std::get<0>(cea.transitions[0][0]).type == CEA::PredicateSet::Tautology);
  REQUIRE(not_cea_reads(cea, 0));
}

TEST_CASE("Not normalizes epsilon transitions of the atomic formula",
          "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {}}}});
  auto cea = CEA::NotAtomic()(
    CEA::AddUniqueInitialState()(build_logical_cea(catalog, "H")));
  INFO(cea.to_string());
  REQUIRE(cea.transitions[0].size() == 1);
  REQUIRE(cea.transitions[0][0]
          == std::make_tuple(CEA::PredicateSet(Bitset::from_ulong(0b10),
                                               Bitset::from_ulong(0b00)),
                             0b00,
                             1));
}

TEST_CASE("Not rejects automata that capture more than one event",
          "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {}}}});
  REQUIRE_THROWS_AS(CEA::NotAtomic()(build_logical_cea(catalog, "H : H")),
                    std::logic_error);
  REQUIRE_THROWS_AS(CEA::NotAtomic()(build_logical_cea(catalog, "H+")), std::logic_error);
}

TEST_CASE("Not rejects automata that accept without reading an event",
          "[CEQL To LogicalCEA]") {
  CEA::LogicalCEA cea(1);
  cea.initial_states = Bitset::with_bit(0, 1);
  cea.final_states = Bitset::with_bit(0, 1);
  REQUIRE_THROWS_AS(CEA::NotAtomic()(std::move(cea)), std::logic_error);
}

TEST_CASE("Intersection keeps only the state pairs a run can reach",
          "[CEQL To LogicalCEA]") {
  Catalog catalog;
  Types::StreamInfo stream_info = catalog.add_stream_type({"S", {{"H", {}}}});
  // Each H automaton reads one H from state 0 to state 1. Of the 2^k pairs of a
  // chain of k of them, only "all at 0" and "all at 1" can be reached.
  CEA::LogicalCEA h_cea = build_logical_cea(catalog, "H");
  CEA::LogicalCEA chain = h_cea;
  for (int operands = 2; operands <= 4; operands++) {
    CEA::LogicalCEA next = h_cea;
    chain = CEA::Intersection()(chain, next);
    INFO("Operands: " + std::to_string(operands));
    INFO(chain.to_string());
    REQUIRE(chain.amount_of_states == 2);
    REQUIRE(chain.initial_states == 0b1);
    REQUIRE(chain.final_states == 0b10);
    REQUIRE(chain.transitions[0].size() == 1);
    REQUIRE(std::get<2>(chain.transitions[0][0]) == 1);
  }
}
}  // namespace CORE::Internal::CEQL::UnitTests::FormulaToLogicalCEATests
