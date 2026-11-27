#pragma once

#include <optional>
#include <stdexcept>
#include <string>

#include "cassert"
#include "core_server/internal/coordination/query_catalog.hpp"
#include "physical_predicate.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::CEA {

class CheckEventNamePredicate : public PhysicalPredicate {
  const QueryCatalog& query_catalog;
  Types::EventNameTypeId event_name_type_id;

 public:
  CheckEventNamePredicate(Types::EventNameTypeId event_name_type_id,
                          const QueryCatalog& query_catalog)
      : PhysicalPredicate(),
        event_name_type_id(event_name_type_id),
        query_catalog(query_catalog) {}

  ~CheckEventNamePredicate() override = default;

  bool eval(Types::EventWrapper& event) override {
    Types::UniqueEventTypeId unique_event_id = event.get_unique_event_type_id();

    Types::EventNameTypeId
      tuple_event_name_type_id = query_catalog.event_name_id_from_unique_event_id(
        unique_event_id);

    return tuple_event_name_type_id == event_name_type_id;
  }

  // Depends only on the event's type (backlog item 18). The same lookup as
  // eval(); a type the query catalog does not know makes eval() throw, so it
  // gets no value here and stays evaluated per event.
  std::optional<bool>
  value_for_event_type(Types::UniqueEventTypeId event_type) const override {
    try {
      return query_catalog.event_name_id_from_unique_event_id(event_type)
             == event_name_type_id;
    } catch (const std::runtime_error&) {
      return std::nullopt;
    }
  }

  std::string to_string() const override {
    std::string out = "CheckEventNamePredicate ";
    for (auto id : admissible_event_types) {
      out += std::to_string(id) + " ";
    }
    return out;
  }
};

}  // namespace CORE::Internal::CEA
