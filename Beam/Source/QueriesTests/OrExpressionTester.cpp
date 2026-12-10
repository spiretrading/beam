#include <doctest/doctest.h>
#include "Beam/Queries/ConstantExpression.hpp"
#include "Beam/Queries/OrExpression.hpp"
#include "Beam/QueriesTests/LogicalExpressionTest.hpp"
#include "Beam/Utilities/ToString.hpp"

using namespace Beam;

TEST_SUITE("OrExpression") {
  TEST_CASE("constructor") {
    {
      auto or_expression =
        OrExpression(ConstantExpression(true), ConstantExpression(true));
      REQUIRE(or_expression.get_type() == typeid(bool));
      auto left_value = or_expression.get_left().as<ConstantExpression>().
        get_value().as<bool>();
      auto right_value = or_expression.get_right().as<ConstantExpression>().
        get_value().as<bool>();
      REQUIRE(left_value);
      REQUIRE(right_value);
    }
    {
      auto or_expression =
        OrExpression(ConstantExpression(true), ConstantExpression(false));
      REQUIRE(or_expression.get_type() == typeid(bool));
      auto left_value = or_expression.get_left().as<ConstantExpression>().
        get_value().as<bool>();
      auto right_value = or_expression.get_right().as<ConstantExpression>().
        get_value().as<bool>();
      REQUIRE(left_value);
      REQUIRE(!right_value);
    }
    {
      auto or_expression =
        OrExpression(ConstantExpression(false), ConstantExpression(true));
      REQUIRE(or_expression.get_type() == typeid(bool));
      auto left_value = or_expression.get_left().as<ConstantExpression>().
        get_value().as<bool>();
      auto right_value = or_expression.get_right().as<ConstantExpression>().
        get_value().as<bool>();
      REQUIRE(!left_value);
      REQUIRE(right_value);
    }
    {
      auto or_expression =
        OrExpression(ConstantExpression(false), ConstantExpression(false));
      REQUIRE(or_expression.get_type() == typeid(bool));
      auto left_value = or_expression.get_left().as<ConstantExpression>().
        get_value().as<bool>();
      auto right_value = or_expression.get_right().as<ConstantExpression>().
        get_value().as<bool>();
      REQUIRE(!left_value);
      REQUIRE(!right_value);
    }
  }

  TEST_CASE("invalid_constructor") {
    REQUIRE_THROWS_AS(OrExpression(ConstantExpression(0),
      ConstantExpression(true)), TypeCompatibilityException);
    REQUIRE_THROWS_AS(OrExpression(ConstantExpression(true),
      ConstantExpression(0)), TypeCompatibilityException);
    REQUIRE_THROWS_AS(OrExpression(ConstantExpression(0),
      ConstantExpression(0)), TypeCompatibilityException);
  }

  TEST_CASE("empty_make_or_expression") {
    auto subexpressions = std::vector<Expression>();
    auto or_expression =
      disjunction(subexpressions.begin(), subexpressions.end());
    REQUIRE(!or_expression.as<ConstantExpression>().get_value().as<bool>());
  }

  TEST_CASE("single_make_or_expression") {
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(true));
      auto or_expression =
        disjunction(subexpressions.begin(), subexpressions.end());
      REQUIRE(or_expression.as<ConstantExpression>().get_value().as<bool>());
    }
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(false));
      auto or_expression =
        disjunction(subexpressions.begin(), subexpressions.end());
      REQUIRE(!or_expression.as<ConstantExpression>().get_value().as<bool>());
    }
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(0));
      REQUIRE_THROWS_AS(
        disjunction(subexpressions.begin(), subexpressions.end()),
        TypeCompatibilityException);
    }
  }

  TEST_CASE("two_sub_expression_make_or_expression") {
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(false));
      subexpressions.push_back(ConstantExpression(false));
      auto expression =
        disjunction(subexpressions.begin(), subexpressions.end());
      auto or_expression = expression.as<OrExpression>();
      REQUIRE(or_expression.get_type() == typeid(bool));
      auto left_value = or_expression.get_left().as<ConstantExpression>().
        get_value().as<bool>();
      auto right_value = or_expression.get_right().as<ConstantExpression>().
        get_value().as<bool>();
      REQUIRE(!left_value);
      REQUIRE(!right_value);
    }
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(false));
      subexpressions.push_back(ConstantExpression(true));
      auto expression =
        disjunction(subexpressions.begin(), subexpressions.end());
      auto or_expression = expression.as<OrExpression>();
      REQUIRE(or_expression.get_type() == typeid(bool));
      auto left_value = or_expression.get_left().as<ConstantExpression>().
        get_value().as<bool>();
      auto right_value = or_expression.get_right().as<ConstantExpression>().
        get_value().as<bool>();
      REQUIRE(!left_value);
      REQUIRE(right_value);
    }
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(true));
      subexpressions.push_back(ConstantExpression(false));
      auto expression =
        disjunction(subexpressions.begin(), subexpressions.end());
      auto or_expression = expression.as<OrExpression>();
      REQUIRE(or_expression.get_type() == typeid(bool));
      auto left_value = or_expression.get_left().as<ConstantExpression>().
        get_value().as<bool>();
      auto right_value = or_expression.get_right().as<ConstantExpression>().
        get_value().as<bool>();
      REQUIRE(left_value);
      REQUIRE(!right_value);
    }
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(true));
      subexpressions.push_back(ConstantExpression(true));
      auto expression =
        disjunction(subexpressions.begin(), subexpressions.end());
      auto or_expression = expression.as<OrExpression>();
      REQUIRE(or_expression.get_type() == typeid(bool));
      auto left_value = or_expression.get_left().as<ConstantExpression>().
        get_value().as<bool>();
      auto right_value = or_expression.get_right().as<ConstantExpression>().
        get_value().as<bool>();
      REQUIRE(left_value);
      REQUIRE(right_value);
    }
  }

  TEST_CASE("balanced_disjunction") {
    Tests::test_logical_expression<OrExpression>(disjunction);
  }

  TEST_CASE("stream") {
    {
      auto expression =
        OrExpression(ConstantExpression(true), ConstantExpression(false));
      REQUIRE(to_string(expression) == "(or true false)");
    }
    {
      auto expression = OrExpression(
        OrExpression(ConstantExpression(true), ConstantExpression(false)),
        ConstantExpression(true));
      REQUIRE(to_string(expression) == "(or (or true false) true)");
    }
  }
}
