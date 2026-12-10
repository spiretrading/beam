#ifndef BEAM_LOGICAL_EXPRESSION_TEST_HPP
#define BEAM_LOGICAL_EXPRESSION_TEST_HPP
#include <bit>
#include <forward_list>
#include <doctest/doctest.h>
#include "Beam/Queries/ParameterExpression.hpp"

namespace Beam::Tests {

  /**
   * Checks the operand order and tree height of a logical expression.
   * @tparam T The type of logical operator.
   * @param combine The function that combines the operands.
   */
  template<typename T>
  void test_logical_expression(Expression (*combine)(
      std::forward_list<Expression>::const_iterator,
      std::forward_list<Expression>::const_iterator)) {
    const auto COUNT = 3290;
    auto operands = std::forward_list<Expression>();
    for(auto i = COUNT; i > 0; --i) {
      operands.emplace_front(ParameterExpression(i - 1, typeid(bool)));
    }
    auto expression = combine(operands.cbegin(), operands.cend());
    auto index = 0;
    auto visit =
      [&] (this auto& self, const Expression& node, int remaining) -> void {
        auto& operand = node.as<VirtualExpression>();
        if(auto branch = dynamic_cast<const T*>(&operand)) {
          REQUIRE(remaining > 0);
          self(branch->get_left(), remaining - 1);
          self(branch->get_right(), remaining - 1);
        } else {
          REQUIRE(dynamic_cast<const ParameterExpression&>(
            operand).get_index() == index);
          ++index;
        }
      };
    visit(expression, std::bit_width(static_cast<unsigned int>(COUNT - 1)));
    REQUIRE(index == COUNT);
  }
}

#endif
