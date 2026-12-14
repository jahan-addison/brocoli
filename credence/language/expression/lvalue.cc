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

#include <credence/error.h>            // for credence_assert_equal
#include <credence/language/hir/hir.h> // for make_lvalue
#include <credence/language/literal.h> // for WORD_LITERAL
#include <fmt/format.h>                // for format
#include <matchit.h>                   // for pattern, PatternHelper
#include <string>                      // for string

namespace credence::language::expression {

namespace m = matchit;

/**
 * @brief Transform a local, vector element, or indirect lvalue
 *
 * A name in the hoisted symbols that isn't in scope is an error
 *
 *  Examples:
 *
 *    x       // LValue("x", its symbol)
 *    v[2]    // LValue("v[2]")
 *    *p      // LValue("*p")
 */
Data_Kind::LValue transform_lvalue_expression(Context const& context,
    Node const& node)
{
    if (!context.symbols.is_defined(node["root"].to_string()) and
        !context.symbols.is_defined(node["left"]["root"].to_string()) and
        not is_member_symbol(context, node["root"].to_string())) {
        std::string name{};
        if (node.has_key("left"))
            name = node["left"]["root"].to_string();
        if (node.has_key("right"))
            name = node["right"]["root"].to_string();
        else
            name = node["root"].to_string();
        if (context.hoisted_symbols.has_key(name) and
            not is_function(context, name))
            expression_error(context,
                "identifier does not exist in current scope, did you mean to "
                "use extrn?",
                name);
    }
    Data_Kind::LValue lvalue{};
    m::match(node["node"].to_string())(
        m::pattern | "lvalue" =
            [&] {
                auto name = node["root"].to_string();
                if (context.symbols.is_pointer(name) or
                    is_member_symbol(context, name))
                    lvalue = hir::make_lvalue(name);
                // a function as a value is a word
                else if (!context.symbols.is_defined(name) and
                         is_function(context, name))
                    lvalue = hir::make_lvalue(name, literal::WORD_LITERAL);
                else
                    lvalue = hir::make_lvalue(
                        name, context.symbols.get_symbol_by_name(name));
            },
        m::pattern | "vector_lvalue" =
            [&] {
                auto offset = node["left"]["root"];
                if (offset.JSON_type() == util::AST_Node::Class::Integral)
                    lvalue = hir::make_lvalue(fmt::format(
                        "{}[{}]", node["root"].to_string(), offset.to_int()));
                else
                    lvalue = hir::make_lvalue(fmt::format("{}[{}]",
                        node["root"].to_string(),
                        offset.to_string()));
            },
        m::pattern | "indirect_lvalue" =
            [&] {
                if (node["left"].has_key("left"))
                    lvalue = hir::make_lvalue(fmt::format(
                        "*{}", node["left"]["left"]["root"].to_string()));
                else
                    lvalue = hir::make_lvalue(
                        fmt::format("*{}", node["left"]["root"].to_string()));
            });
    return lvalue;
}

/**
 * @brief Get the symbol of an indirect lvalue, `*p`
 */
Literal transform_indirect_identifier(Context const& context, Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "indirect_lvalue");
    credence_assert(node.has_key("left"));
    if (!is_symbol(context, node["left"]))
        expression_error(context,
            "indirect identifier not defined, did you forget to declare with "
            "auto or extrn?",
            node["root"].to_string());
    return context.symbols.get_symbol_by_name(node["left"]["root"].to_string());
}

/**
 * @brief Get the symbol of a vector lvalue, `v[2]`
 */
Literal transform_vector_identifier(Context const& context, Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "vector_lvalue");
    if (!is_symbol(context, node))
        expression_error(context,
            "vector not defined, did you forget to declare with auto or extrn? "
            "No symbol found",
            node["root"].to_string());
    return context.symbols.get_symbol_by_name(node["root"].to_string());
}

} // namespace credence::language::expression
