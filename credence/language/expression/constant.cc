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
#include <credence/language/literal.h> // for TYPE_LITERAL
#include <credence/util.h>             // for unescape_string
#include <matchit.h>                   // for pattern, PatternHelper

namespace credence::language::expression {

namespace m = matchit;

/**
 * @brief Transform a literal into its value, type, and size
 *
 *  Examples:
 *
 *    5        // (5:int:4)
 *    1.5f     // (1.5:float:4)
 *    'a'      // ('97':char:1)
 *    "hi"     // (hi:string:2)
 */
Literal transform_constant_expression(Node const& node)
{
    return m::match(node["node"].to_string())(
        m::pattern | "constant_literal" =
            [&] { return transform_constant_literal(node); },
        m::pattern |
            "integer_literal" = [&] { return transform_integer_literal(node); },
        m::pattern |
            "float_literal" = [&] { return transform_float_literal(node); },
        m::pattern |
            "double_literal" = [&] { return transform_double_literal(node); },
        m::pattern |
            "bool_literal" = [&] { return transform_bool_literal(node); },
        m::pattern |
            "string_literal" = [&] { return transform_string_literal(node); });
}

/**
 * @brief Transform an integer literal
 */
Literal transform_integer_literal(Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "integer_literal");
    return { static_cast<int>(node["root"].to_int()),
        literal::TYPE_LITERAL.at("int") };
}

/**
 * @brief Transform a float literal
 */
Literal transform_float_literal(Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "float_literal");
    return { static_cast<float>(node["root"].to_float()),
        literal::TYPE_LITERAL.at("float") };
}

/**
 * @brief Transform a double literal
 */
Literal transform_double_literal(Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "double_literal");
    return { static_cast<double>(node["root"].to_float()),
        literal::TYPE_LITERAL.at("double") };
}

/**
 * @brief Transform a bool literal
 */
Literal transform_bool_literal(Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "bool_literal");
    return { node["root"].to_string() == "true" ? 1 : 0,
        literal::TYPE_LITERAL.at("bool") };
}

/**
 * @brief Transform a string literal, sized by its length in memory
 *
 * Note: the value keeps its escape sequences for the data section, so "\n" is
 * the two characters `\n` with a size of 1 byte
 */
Literal transform_string_literal(Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "string_literal");
    auto string_literal = util::unescape_string(node["root"].to_string());
    auto value = string_literal.substr(1, string_literal.size() - 2);
    return {
        value, { "string", util::unescape_string(value).size() }
    };
}

/**
 * @brief Transform a character constant, `'a'`
 */
Literal transform_constant_literal(Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "constant_literal");
    auto constant = node["root"].to_string();
    // the parser keeps the quotes of a whitespace character, `' '`
    auto character = constant.size() == 3 and constant.front() == '\''
                         ? constant[1]
                         : constant[0];
    return { static_cast<char>(character), literal::TYPE_LITERAL.at("char") };
}

} // namespace credence::language::expression
