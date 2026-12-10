#include <doctest/doctest.h>
#include "Beam/Queries/AndExpression.hpp"
#include "Beam/Queries/ConstantExpression.hpp"
#include "Beam/QueriesTests/LogicalExpressionTest.hpp"
#include "Beam/Utilities/ToString.hpp"

using namespace Beam;

TEST_SUITE("AndExpression") {
  TEST_CASE("constructor") {
    {
      auto expression =
        AndExpression(ConstantExpression(true), ConstantExpression(true));
      REQUIRE(expression.get_type() == typeid(bool));
      auto left_value =
        expression.get_left().as<ConstantExpression>().get_value().as<bool>();
      auto right_value =
        expression.get_right().as<ConstantExpression>().get_value().as<bool>();
      REQUIRE(left_value);
      REQUIRE(right_value);
    }
    {
      auto expression =
        AndExpression(ConstantExpression(true), ConstantExpression(false));
      REQUIRE(expression.get_type() == typeid(bool));
      auto left_value =
        expression.get_left().as<ConstantExpression>().get_value().as<bool>();
      auto right_value =
        expression.get_right().as<ConstantExpression>().get_value().as<bool>();
      REQUIRE(left_value);
      REQUIRE(!right_value);
    }
    {
      auto expression =
        AndExpression(ConstantExpression(false), ConstantExpression(true));
      REQUIRE(expression.get_type() == typeid(bool));
      auto left_value =
        expression.get_left().as<ConstantExpression>().get_value().as<bool>();
      auto right_value =
        expression.get_right().as<ConstantExpression>().get_value().as<bool>();
      REQUIRE(!left_value);
      REQUIRE(right_value);
    }
    {
      auto expression =
        AndExpression(ConstantExpression(false), ConstantExpression(false));
      REQUIRE(expression.get_type() == typeid(bool));
      auto left_value =
        expression.get_left().as<ConstantExpression>().get_value().as<bool>();
      auto right_value =
        expression.get_right().as<ConstantExpression>().get_value().as<bool>();
      REQUIRE(!left_value);
      REQUIRE(!right_value);
    }
  }

  TEST_CASE("invalid_constructor") {
    REQUIRE_THROWS_AS(AndExpression(ConstantExpression(0),
      ConstantExpression(true)), TypeCompatibilityException);
    REQUIRE_THROWS_AS(AndExpression(ConstantExpression(true),
      ConstantExpression(0)), TypeCompatibilityException);
    REQUIRE_THROWS_AS(AndExpression(ConstantExpression(0),
      ConstantExpression(0)), TypeCompatibilityException);
  }

  TEST_CASE("empty_conjunction") {
    auto subexpressions = std::vector<Expression>();
    auto expression = conjunction(subexpressions.begin(), subexpressions.end());
    REQUIRE(expression.as<ConstantExpression>().get_value().as<bool>());
  }

  TEST_CASE("single_conjunction") {
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(true));
      auto expression =
        conjunction(subexpressions.begin(), subexpressions.end());
      REQUIRE(expression.as<ConstantExpression>().get_value().as<bool>());
    }
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(false));
      auto expression =
        conjunction(subexpressions.begin(), subexpressions.end());
      REQUIRE(!expression.as<ConstantExpression>().get_value().as<bool>());
    }
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(0));
      REQUIRE_THROWS_AS(
        conjunction(subexpressions.begin(), subexpressions.end()),
        TypeCompatibilityException);
    }
  }

  TEST_CASE("two_sub_expression_make_and_expression") {
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(false));
      subexpressions.push_back(ConstantExpression(false));
      auto expression =
        conjunction(subexpressions.begin(), subexpressions.end());
      auto and_expression = expression.as<AndExpression>();
      REQUIRE(and_expression.get_type() == typeid(bool));
      auto left_value = and_expression.get_left().as<
        ConstantExpression>().get_value().as<bool>();
      auto right_value = and_expression.get_right().as<
        ConstantExpression>().get_value().as<bool>();
      REQUIRE(!left_value);
      REQUIRE(!right_value);
    }
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(false));
      subexpressions.push_back(ConstantExpression(true));
      auto expression =
        conjunction(subexpressions.begin(), subexpressions.end());
      auto and_expression = expression.as<AndExpression>();
      REQUIRE(and_expression.get_type() == typeid(bool));
      auto left_value = and_expression.get_left().as<
        ConstantExpression>().get_value().as<bool>();
      auto right_value = and_expression.get_right().as<
        ConstantExpression>().get_value().as<bool>();
      REQUIRE(!left_value);
      REQUIRE(right_value);
    }
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(true));
      subexpressions.push_back(ConstantExpression(false));
      auto expression =
        conjunction(subexpressions.begin(), subexpressions.end());
      auto and_expression = expression.as<AndExpression>();
      REQUIRE(and_expression.get_type() == typeid(bool));
      auto left_value = and_expression.get_left().as<
        ConstantExpression>().get_value().as<bool>();
      auto right_value = and_expression.get_right().as<
        ConstantExpression>().get_value().as<bool>();
      REQUIRE(left_value);
      REQUIRE(!right_value);
    }
    {
      auto subexpressions = std::vector<Expression>();
      subexpressions.push_back(ConstantExpression(true));
      subexpressions.push_back(ConstantExpression(true));
      auto expression =
        conjunction(subexpressions.begin(), subexpressions.end());
      auto and_expression = expression.as<AndExpression>();
      REQUIRE(and_expression.get_type() == typeid(bool));
      auto left_value = and_expression.get_left().as<
        ConstantExpression>().get_value().as<bool>();
      auto right_value = and_expression.get_right().as<
        ConstantExpression>().get_value().as<bool>();
      REQUIRE(left_value);
      REQUIRE(right_value);
    }
  }

  TEST_CASE("balanced_conjunction") {
    Tests::test_logical_expression<AndExpression>(conjunction);
  }

  TEST_CASE("stream") {
    {
      auto expression =
        AndExpression(ConstantExpression(true), ConstantExpression(false));
      REQUIRE(to_string(expression) == "(and true false)");
    }
    {
      auto expression = AndExpression(ConstantExpression(true),
        AndExpression(ConstantExpression(false), ConstantExpression(true)));
      REQUIRE(to_string(expression) == "(and true (and false true))");
    }
  }
}
