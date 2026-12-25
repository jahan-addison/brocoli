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

#include <credence/language/hir/analysis/analysis.h>

#include <credence/error.h> // for credence_assert_equal
#include <easyjson.h>       // for JSON
#include <matchit.h>        // for pattern, match

namespace credence::language::hir::analysis {

namespace m = matchit;

/**
 * @brief Global variables and global union variables from the declarations
 */
void define_declarations(Context& context, Node const& node)
{
    for (auto& declaration : node.array_range()) {
        credence_assert_equal(declaration["node"].to_string(), "declaration");
        m::match(declaration["root"].to_string())(
            m::pattern | "variable" =
                [&] { define_variable_declaration(context, declaration); },
            m::pattern | "union" =
                [&] { define_union_declaration(context, declaration); });
    }
}

/**
 * @brief Global variable, a vector of its one initial value
 *
 *  Examples:
 *
 *    unit 10;        // int
 *    str "puts";     // string
 */
void define_variable_declaration(Context& context, Node const& node)
{
    credence_assert_equal(node["root"].to_string(), "variable");
    define_global_vector(context, node["left"].to_string(), 1, node["right"]);
}

/**
 * @brief Global union variables of a union declaration
 *
 * A global union variable is declared in a function with `extrn`, as any
 * global
 */
void define_union_declaration(Context& context, Node const& node)
{
    credence_assert_equal(node["root"].to_string(), "union");
    auto label = node["left"].to_string();
    if (!context.unions.contains(label))
        semantic_error(context, "union is not defined", label);
    for (auto& ident : node["right"].array_range()) {
        auto name = ident["root"].to_string();
        if (context.objects->globals().is_defined(name) or
            context.objects->union_globals().contains(name) or
            context.unions.contains(name))
            semantic_error(
                context, "identifier is already defined in global scope", name);
        context.objects->set_union_global(name, label);
    }
}
} // namespace credence::language::hir::analysis
