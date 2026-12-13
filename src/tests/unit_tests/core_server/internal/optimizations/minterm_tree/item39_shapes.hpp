#pragma once

// Backlog item 39's AND/OR shapes, shared by the short-circuit tests (item 39)
// and the split-granularity tests (item 6).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "shared/datatypes/eventWrapper.hpp"
#include "test_support.hpp"
#include "tests/unit_tests/core_server/internal/optimizations/ceql_fixture.hpp"

namespace CORE::Internal::Optimizations::MintermTree::UnitTests {

// Backlog item 39: the shapes of the AND/OR query families (ORs, ORs of ANDs,
// ANDs of ORs, nesting, atoms shared across predicates), small enough to
// check exhaustively. Integer1 plays the pickup zone, Integer2 the dropoff,
// Double1 a threshold attribute.
// Each shape is two or three predicates, joined with std::string so the
// literals' concatenation is explicit.
inline const std::string
  kOrPredicate1 = "X[Integer1 = 1 OR Integer2 = 11 OR Double1 > 1.5]";
inline const std::string kOrPredicate2 = "X[Integer1 = 2 OR Integer2 = 12]";
inline const std::string kDnfPredicate1 =
  "X[(Integer1 = 1 AND Integer2 = 11) OR (Integer1 = 2 AND Integer2 = 12)]";
inline const std::string kDnfPredicate2 =
  "X[(Integer1 = 3 AND Integer2 = 13) OR (Integer1 = 4 AND Double1 < 1.0)]";
inline const std::string kCnfPredicate1 =
  "X[(Integer1 = 1 OR Integer1 = 2) AND (Integer2 = 11 OR Integer2 = 12)]";
inline const std::string kCnfPredicate2 =
  "X[(Integer1 = 3 OR Double1 > 1.0) AND (Integer2 = 13 OR Integer2 = 14)]";
// ((a AND b) OR c) AND d) OR e, left-deep as in nest_*_d5
inline const std::string kNestPredicate1 =
  "X[(((Integer1 = 1 AND Integer2 = 11) OR Double1 > 1.5) AND Integer2 > 10) OR Integer1 "
  "= 3]";
inline const std::string kNestPredicate2 =
  "X[(Integer1 = 2 AND Integer2 = 12) OR Double1 > "
  "1.0]";
inline const std::vector<std::string> kItem39Shapes = {
  kOrPredicate1 + " AND " + kOrPredicate2,      // or: an OR chain per predicate
  kDnfPredicate1 + " AND " + kDnfPredicate2,    // dnf: ORs of ANDs
  kCnfPredicate1 + " AND " + kCnfPredicate2,    // cnf: ANDs of ORs
  kNestPredicate1 + " AND " + kNestPredicate2,  // nest
  // share: one atom written in several predicates
  std::string("X[Integer2 > 10 AND Integer1 = 1] AND X[Integer2 > 10 AND Integer1 = 2]")
    + " AND X[Double1 < 1.0 AND Integer2 > 10]",
};

inline size_t occurrences(const std::string& text, const std::string& needle) {
  size_t count = 0;
  for (size_t at = text.find(needle); at != std::string::npos;
       at = text.find(needle, at + 1)) {
    count++;
  }
  return count;
}

// Every combination of the values the shapes test, on both event types.
inline std::vector<Types::EventWrapper> item39_grid() {
  std::vector<Types::EventWrapper> events;
  for (int64_t integer1 = 0; integer1 <= 4; integer1++) {
    for (int64_t integer2 = 10; integer2 <= 14; integer2++) {
      for (double double1 : {0.0, 1.2, 2.0}) {
        events.push_back(make_event_type_1("s", integer1, integer2, double1, 0.0));
      }
      events.push_back(make_event_type_2(integer1, integer2));
    }
  }
  return events;
}

}  // namespace CORE::Internal::Optimizations::MintermTree::UnitTests
