/*****************************************************************************
 * Copyright (c) Jahan Addison
 *
 * This software is dual-licensed under the Apache License, Version 2.0 or
 * the GNU General Public License, Version 3.0 or later.
 *
 * You may use this work, in part or in whole, under the terms of either
 * license.
 *
 * See the LICENSE.Apache-v2 and LICENSE.GPL-v3 files in the project root
 * for the full text of these licenses.
 ****************************************************************************/

#include <credence/language/expression/expression.h>

#include <credence/error.h>              // for credence_assert_equal
#include <credence/language/hir/hir.h>   // for make_lvalue, Data_Kind
#include <credence/language/operators.h> // for BINARY_OPERATORS
#include <credence/util.h>               // for AST
#include <memory>                        // for make_shared
#include <utility>                       // for make_pair, move
#include <vector>                        // for vector

namespace credence::language::expression {

/**
 * @brief Transform a binary relation of an operator and its operands
 */
Data_Kind transform_relation_expression(Context const& context,
    Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "relation_expression");
    if (node.has_key("right") and
        node["right"]["node"].to_string() == "ternary_expression")
        return transform_ternary_expression(context, node);
    Data_Kind expression{};
    std::vector<Data_Kind::Pointer> blocks{};
    auto op = node["root"].to_deque().front().to_string();
    blocks.emplace_back(transform_expression_pointer(context, node["left"]));
    blocks.emplace_back(transform_expression_pointer(context, node["right"]));
    expression.value =
        std::make_pair(type::BINARY_OPERATORS.at(op), std::move(blocks));
    return expression;
}

/**
 * @brief Transform a ternary relation of a condition and its two branches
 */
Data_Kind transform_ternary_expression(Context const& context, Node const& node)
{
    Data_Kind expression{};
    std::vector<Data_Kind::Pointer> blocks{};
    auto ternary = node["right"];
    if (node["root"].to_deque().empty())
        return expression;
    auto op = node["root"].to_deque().front().to_string();
    blocks.emplace_back(transform_expression_pointer(context, node["left"]));
    blocks.emplace_back(transform_expression_pointer(context, ternary["root"]));
    blocks.emplace_back(transform_expression_pointer(context, ternary["left"]));
    blocks.emplace_back(
        transform_expression_pointer(context, ternary["right"]));
    expression.value =
        std::make_pair(type::BINARY_OPERATORS.at(op), std::move(blocks));
    return expression;
}

/**
 * @brief Transform a relation of a union variable and its union's tag, `m is
 * data_t.ab`
 */
Data_Kind transform_is_expression(Context const& context, Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "is_expression");
    Data_Kind expression{};
    auto rhs = node["right"];
    std::vector<Data_Kind::Pointer> blocks{};
    if (node["root"].to_deque().empty())
        return expression;
    auto op = node["root"].to_deque().front().to_string();
    blocks.emplace_back(transform_expression_pointer(context, node["left"]));
    credence_assert_equal(rhs["node"].to_string(), "union_tag");
    Data_Kind tag{};
    tag.value = hir::make_lvalue(rhs["root"].to_string());
    blocks.emplace_back(std::make_shared<Data_Kind>(tag));
    expression.value =
        std::make_pair(type::BINARY_OPERATORS.at(op), std::move(blocks));
    return expression;
}

/**
 * @brief Move a relation chain's indirection to its leftmost operand
 *
 * The parser nests a relation chain's indirection around the whole chain, but
 * the indirection binds tighter than any binary operator.
 *
 *  Example:
 *
 *    x = *p + 1;
 *
 *    indirect_lvalue(relation_expression(+, p, 1))
 *
 *  Becomes:
 *
 *    relation_expression(+, indirect_lvalue(p), 1)
 */
Node move_indirection_to_operand(Node const& node)
{
    auto const& relation = node["left"];
    auto indirect = util::AST::object();
    indirect["node"] = node["node"];
    indirect["root"] = node["root"];
    indirect["left"] = relation["left"];
    auto chain = util::AST::object();
    chain["node"] = relation["node"];
    chain["root"] = relation["root"];
    chain["left"] = std::move(indirect);
    chain["right"] = relation["right"];
    return chain;
}

} // namespace credence::language::expression
