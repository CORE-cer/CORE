#include "catalog.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core_server/library/components/result_handler/result_handler_types.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/aliases/query_info_id.hpp"
#include "shared/datatypes/aliases/stream_type_id.hpp"
#include "shared/datatypes/catalog/event_info.hpp"
#include "shared/datatypes/catalog/query_info.hpp"
#include "shared/datatypes/catalog/stream_info.hpp"
#include "shared/datatypes/parsing/event_info_parsed.hpp"
#include "shared/datatypes/parsing/stream_info_parsed.hpp"

namespace CORE::Internal {

/*
     .--,       .--,
    ( (  \.---./  ) )
     '.__/o   o\__.'
        {=  ^  =}
         >  -  <
 ____.""`-------`"".____
/                       \
\        Events         /
/                       \
\_______________________/
       ___)( )(___
      (((__) (__)))       */

std::optional<const Types::EventInfo>
Catalog::get_event_info(const Types::UniqueEventTypeId event_type_id) const noexcept {
  if (event_type_id < events_info.size()) {
    return {events_info[event_type_id]};
  } else {
    // EventTypeId not found. Return an empty vector
    // maybe in the future, we will want to raise an exception.
    return {};
  }
}

const std::vector<Types::EventInfo>& Catalog::get_all_events_info() const noexcept {
  return events_info;
}

/*    \\\\////
     / _  _   \
    (| (.)(.) |)
.-.OOOo--()--oOOO.-.
|                  |
|     Streams      |
|                  |
'-.oooO------------'
   (   )   Oooo.
    \ (    (   )
     \_)    ) /
           (_/ */
[[nodiscard]] Types::StreamInfo
Catalog::add_stream_type(Types::StreamInfoParsed&& parsed_stream_info) {
  if (stream_names.contains(parsed_stream_info.name)) {
    for (Types::StreamInfo& stream_info : streams_info){
      if (stream_info.name != parsed_stream_info.name)
        continue;
      for (Types::EventInfoParsed& parsed_event_info : parsed_stream_info.events_info) {
        for (Types::EventInfo& event_info : stream_info.events_info){
	  if (event_info.name != parsed_event_info.name)
	    continue;
	  for (Types::AttributeInfo& parsed_att : parsed_event_info.attributes_info){
	    size_t id = event_info.attributes_info.size();
	    event_info.attributes_info.push_back(parsed_att);
	    event_info.attribute_names_to_ids[parsed_att.name] = id;
	  }
	}
      }
      return stream_info;
    }
  }
  stream_names.insert(parsed_stream_info.name);
  Types::StreamTypeId stream_type_id = streams_info.size();

  std::vector<Types::EventInfo> events_info;
  events_info.reserve(parsed_stream_info.events_info.size());
  for (Types::EventInfoParsed& parsed_event_info : parsed_stream_info.events_info) {
    Types::EventInfo event_info = add_event_type(std::move(parsed_event_info));
    events_info.push_back(event_info);
  }

  streams_info.push_back(
    Types::StreamInfo(stream_type_id, parsed_stream_info.name, std::move(events_info)));
  return streams_info.back();
}

[[nodiscard]] Types::EventInfo
Catalog::add_event_type(Types::EventInfoParsed&& parsed_event_info) noexcept {
  auto iter = std::find(unique_event_names.begin(),
                        unique_event_names.end(),
                        parsed_event_info.name);
  if (iter == unique_event_names.end()) {
    unique_event_names.push_back(parsed_event_info.name);
  }

  events_info.push_back(Types::EventInfo(events_info.size(),
                                         std::move(parsed_event_info.name),
                                         std::move(parsed_event_info.attributes_info)));
  return events_info.back();
}

Types::StreamInfo
Catalog::get_stream_info(const Types::StreamTypeId stream_type_id) const noexcept {
  if (stream_type_id < streams_info.size()) {
    return streams_info[stream_type_id];
  } else {
    std::cout << "WARNING: Stream type id not found! " << std::endl;
    // EventTypeId not found. Return an empty vector
    // maybe in the future, we will want to raise an exception.
    return {};
  }
}

const std::vector<Types::StreamInfo>& Catalog::get_all_streams_info() const noexcept {
  return streams_info;
}

Types::UniqueQueryId Catalog::add_query(Types::QueryInfo query_info) noexcept {
  Types::UniqueQueryId query_id = query_id_counter++;
  unique_query_id_to_queries_info[query_id] = query_info;
  return query_id;
}

void Catalog::inactivate_query(Types::UniqueQueryId query_id) noexcept {
  auto query_info_it = unique_query_id_to_queries_info.find(query_id);
  if (query_info_it != unique_query_id_to_queries_info.end()) {
    query_info_it->second.active = false;
  }
}

Types::QueryInfo Catalog::get_query_info(Types::UniqueQueryId query_id) const noexcept {
  auto query_info_it = unique_query_id_to_queries_info.find(query_id);
  if (query_info_it != unique_query_id_to_queries_info.end()) {
    return query_info_it->second;
  } else {
    // EventTypeId not found. Return an empty vector
    // maybe in the future, we will want to raise an exception.
    return {};
  }
}

const std::set<std::string>& Catalog::get_stream_names() const noexcept {
  return stream_names;
}

const std::vector<Types::StreamInfo>& Catalog::get_stream_info_vector() const noexcept {
  return streams_info;
}

// Filter by result_handler_type if it is provided
const std::vector<Types::QueryInfo>
Catalog::get_all_query_infos(std::optional<Library::Components::ResultHandlerType>
                               result_handler_type_filter) const noexcept {
  std::vector<Types::QueryInfo> filtered_queries_info;
  for (const auto& [query_info_id, query_info] : unique_query_id_to_queries_info) {
    // Filter by result_handler_type if it is provided
    if (result_handler_type_filter.has_value()) {
      if (query_info.result_handler_type != result_handler_type_filter) {
        continue;
      }
    }
    filtered_queries_info.push_back(query_info);
  }
  return filtered_queries_info;
}

}  // namespace CORE::Internal
