#pragma once
#include <memory>
#include <string>
#include <utility>

#include "core_server/internal/ceql/cel_formula/formula/visitors/formula_visitor.hpp"
#include "filter_formula.hpp"
#include "formula.hpp"
#include "or_formula.hpp"

namespace CORE::Internal::CEQL {

/**
 * Conjunction of formulas. Its semantics is the intersection of the complex
 * events of both sides, so both sides must capture the same events in the
 * same variables. It is only exposed inside atomic formulas (NOT (...)).
 */
struct AndFormula : public Formula {
  std::unique_ptr<Formula> left;
  std::unique_ptr<Formula> right;

  AndFormula(std::unique_ptr<Formula>&& left, std::unique_ptr<Formula>&& right)
      : left(std::move(left)), right(std::move(right)) {}

  ~AndFormula() override = default;

  std::unique_ptr<Formula> clone() const override {
    return std::make_unique<AndFormula>(left->clone(), right->clone());
  }

  bool operator==(const AndFormula& other) const {
    return left->equals(other.left.get()) && right->equals(other.right.get());
  }

  bool equals(Formula* other) const override {
    if (auto other_formula = dynamic_cast<AndFormula*>(other)) {
      return *this == *other_formula;
    } else
      return false;
  }

  /**
   * Parenthesized so that the text parses back to this formula: AND binds
   * tighter than OR and FILTER, so an operand of either keeps its parentheses,
   * and the conjunction keeps its own under a tighter operator such as AS.
   */
  std::string to_string() const override {
    return "(" + operand_to_string(*left) + " AND " + operand_to_string(*right) + ")";
  }

  void accept_visitor(FormulaVisitor& visitor) override { visitor.visit(*this); }

 private:
  static std::string operand_to_string(const Formula& operand) {
    if (dynamic_cast<const OrFormula*>(&operand) != nullptr
        || dynamic_cast<const FilterFormula*>(&operand) != nullptr) {
      return "(" + operand.to_string() + ")";
    }
    return operand.to_string();
  }
};
}  // namespace CORE::Internal::CEQL
