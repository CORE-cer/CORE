#pragma once
#include <re2/re2.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "core_server/internal/evaluation/physical_predicate/math_expr/math_expr.hpp"
#include "core_server/internal/evaluation/physical_predicate/physical_predicate.hpp"
#include "core_server/internal/evaluation/physical_predicate/structural_key.hpp"
#include "shared/datatypes/aliases/event_type_id.hpp"
#include "shared/datatypes/eventWrapper.hpp"

namespace CORE::Internal::CEA {
class CompareWithRegexWeaklyTyped : public PhysicalPredicate {
 private:
  // A NonStronglyTypedAttribute, or the Attribute it was resolved to in a copy
  // specialized for one event type (specialize_for).
  std::unique_ptr<MathExpr<std::string_view>> left;
  std::string regex_string;
  re2::RE2 regex_compiled;

 public:
  CompareWithRegexWeaklyTyped(std::set<uint64_t> admissible_event_types,
                              std::unique_ptr<MathExpr<std::string_view>>&& left,
                              std::string&& regex)
      : PhysicalPredicate(admissible_event_types),
        left(std::move(left)),
        regex_string(std::move(regex)),
        regex_compiled(regex_string) {}

  ~CompareWithRegexWeaklyTyped() override = default;

  bool eval(Types::EventWrapper& event) override {
    return re2::RE2::PartialMatch(left->eval(event), regex_compiled);
  }

  // Exact identity for merging (see PhysicalPredicate::structural_key()):
  // The attribute and the pattern (regex_compiled is built from it).
  std::optional<std::string> structural_key() const override {
    return StructuralKey::node(*this,
                               {left->structural_key(),
                                StructuralKey::field(regex_string)});
  }

  // The attribute specialized, the same pattern compiled again (see
  // PhysicalPredicate::specialize_for). The compiled regex is not shared: that
  // would put a pointer between every evaluation and its regex, switch or not.
  std::unique_ptr<PhysicalPredicate>
  specialize_for(Types::UniqueEventTypeId event_type,
                 const SpecializeOptions& /*options*/) const override {
    return admitting_the_same(
      std::make_unique<CompareWithRegexWeaklyTyped>(admissible_event_types,
                                                    left->specialize_for(event_type),
                                                    std::string(regex_string)));
  }

  std::string to_string() const override {
    return left->to_string() + " (regex match) " + regex_string;
  }
};
}  // namespace CORE::Internal::CEA
