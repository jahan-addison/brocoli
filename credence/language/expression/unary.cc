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

#include <credence/error.h>              // for credence_assert_message
#include <credence/language/operators.h> // for Operator
#include <credence/util.h>               // for range_contains
#include <fmt/format.h>                  // for format
#include <map>                           // for map
#include <matchit.h>                     // for pattern, PatternHelper
#include <string>                        // for string
#include <string_view>                   // for string_view
#include <utility>                       // for make_pair

namespace credence::language::expression {

namespace m = matchit;

/**
 * @brief Transform a unary expression into its operator and operand
 *
 *  Examples:
 *
 *    ++x;     // PRE_INC
 *    x--;     // POST_DEC
 *    &x;      // U_ADDR_OF
 *    !x;      // U_NOT
 */
Data_Kind transform_unary_expression(Context const& context, Node const& node)
{
    using type::Operator;
    auto unary_type = node["node"].to_string();

    credence_assert_message(util::range_contains(std::string_view{ unary_type },
                                k_unary_expressions),
        fmt::format("Invalid unary expression type `{}`", unary_type));

    Data_Kind expression{};
    std::map<std::string, Operator> const other_unary = {
        { "!", Operator::U_NOT             },
        { "~", Operator::U_ONES_COMPLEMENT },
        { "*", Operator::U_INDIRECTION     },
        { "-", Operator::U_MINUS           },
        { "+", Operator::U_PLUS            },
    };

    if (node["root"].JSON_type() != util::AST_Node::Class::Array)
        return expression;

    credence_assert(node["root"].to_deque().size() >= 1);

    auto op = node["root"].to_deque().front().to_string();

    m::match(unary_type)(
        m::pattern | "pre_inc_dec_expression" =
            [&] {
                auto rhs = transform_expression_pointer(context, node["left"]);
                if (op == "++")
                    expression.value = std::make_pair(Operator::PRE_INC, rhs);
                else if (op == "--")
                    expression.value = std::make_pair(Operator::PRE_DEC, rhs);
            },
        m::pattern | "post_inc_dec_expression" =
            [&] {
                auto rhs = transform_expression_pointer(context, node["right"]);
                if (op == "++")
                    expression.value = std::make_pair(Operator::POST_INC, rhs);
                else if (op == "--")
                    expression.value = std::make_pair(Operator::POST_DEC, rhs);
            },
        m::pattern | "address_of_expression" =
            [&] {
                credence_assert_equal(op, "&");
                auto rhs = transform_expression_pointer(context, node["left"]);
                expression.value = std::make_pair(Operator::U_ADDR_OF, rhs);
            },
        m::pattern | m::_ =
            [&] {
                auto rhs = transform_expression_pointer(context, node["left"]);
                expression.value = std::make_pair(other_unary.at(op), rhs);
            });
    return expression;
}

} // namespace credence::language::expression
