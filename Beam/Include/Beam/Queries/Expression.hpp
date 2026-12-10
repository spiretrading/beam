#ifndef BEAM_QUERIES_EXPRESSION_HPP
#define BEAM_QUERIES_EXPRESSION_HPP
#include <functional>
#include <iterator>
#include <ranges>
#include <type_traits>
#include <typeindex>
#include <utility>
#include <vector>
#include "Beam/Serialization/DataShuttle.hpp"
#include "Beam/Utilities/Streamable.hpp"

namespace Beam {
  class ExpressionVisitor;
  class VirtualExpression;

  /** Encapsulates an expression used in a Query. */
  class Expression final : public Streamable {
    public:

      /**
       * Constructs an Expression.
       * @param expression The VirtualExpression to encapsulate.
       */
      template<std::derived_from<VirtualExpression> T>
      Expression(T&& value);

      /**
       * Constructs an Expression.
       * @param expression The VirtualExpression to encapsulate.
       */
      template<std::derived_from<VirtualExpression> T>
      Expression(const T& value);

      /**
       * Casts the underlying expression to the given type.
       * @tparam T The type to cast to.
       * @return The underlying expression cast to the given type.
       */
      template<typename T>
      const T& as() const;

      /** Returns the type that this Expression evaluates to. */
      std::type_index get_type() const;

      /**
       * Applies an ExpressionVisitor to this instance.
       * @param visitor The ExpressionVisitor to apply.
       */
      void apply(ExpressionVisitor& visitor) const;

      std::ostream& to_stream(std::ostream& out) const override;

    protected:
      template<IsShuttle S>
      void shuttle(S& shuttle, unsigned int version);

    private:
      friend struct DataShuttle;
      std::shared_ptr<VirtualExpression> m_expression;

      Expression() = default;
  };

  /** Base class for an expression used in a Query. */
  class VirtualExpression : public Streamable {
    public:

      /** Returns the type that this Expression evaluates to. */
      virtual std::type_index get_type() const = 0;

      /**
       * Applies an ExpressionVisitor to this instance.
       * @param visitor The ExpressionVisitor to apply.
       */
      virtual void apply(ExpressionVisitor& visitor) const = 0;

    protected:

      /** Constructs a VirtualExpression. */
      VirtualExpression() = default;

      VirtualExpression(const VirtualExpression&) = default;
      VirtualExpression& operator =(const VirtualExpression&) = default;

      template<IsShuttle S>
      void shuttle(S& shuttle, unsigned int version);
  };

  /**
   * Combines a sequence of expressions in operand order into a balanced tree.
   * @param first An iterator to the first expression.
   * @param last An iterator to one past the last expression.
   * @param empty The expression to return for an empty sequence.
   * @param combine An associative operation that builds an expression from two
   *        operands.
   * @return The combined expression, or the operand itself for a singleton.
   */
  template<std::forward_iterator I, typename F>
    requires std::is_invocable_r_v<Expression, F&, Expression, Expression>
  Expression combine_expressions(I first, I last, Expression empty, F combine) {
    if(first == last) {
      return empty;
    }
    if(std::next(first) == last) {
      return *first;
    }
    auto operands = std::vector<Expression>(
      std::from_range, std::ranges::subrange(first, last));
    auto size = operands.size();
    while(size > 1) {
      auto pairs = size / 2;
      for(auto i = std::size_t(0); i < pairs; ++i) {
        operands[i] = std::invoke(
          combine, std::move(operands[2 * i]), std::move(operands[2 * i + 1]));
      }
      if(size % 2 != 0) {
        operands[pairs] = std::move(operands[size - 1]);
      }
      size = pairs + size % 2;
    }
    return std::move(operands.front());
  }

  template<std::derived_from<VirtualExpression> T>
  Expression::Expression(T&& value)
    : m_expression(std::make_shared<T>(std::forward<T>(value))) {}

  template<std::derived_from<VirtualExpression> T>
  Expression::Expression(const T& value)
    : m_expression(std::make_shared<T>(value)) {}

  template<typename T>
  const T& Expression::as() const {
    return *static_cast<const T*>(m_expression.get());
  }

  inline std::type_index Expression::get_type() const {
    return m_expression->get_type();
  }

  inline void Expression::apply(ExpressionVisitor& visitor) const {
    m_expression->apply(visitor);
  }

  inline std::ostream& Expression::to_stream(std::ostream& out) const {
    return out << *m_expression;
  }

  template<IsShuttle S>
  void Expression::shuttle(S& shuttle, unsigned int version) {
    shuttle.shuttle("expression", m_expression);
  }

  template<IsShuttle S>
  void VirtualExpression::shuttle(S& shuttle, unsigned int version) {}
}

#endif
