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
#include <credence/language/hir/hir.h> // for Data_Kind
#include <credence/language/printer.h> // for print_hir, hir_to_string
#include <credence/util.h>             // for AST_Node, range_contains
#include <fmt/format.h>                // for format
#include <matchit.h>                   // for pattern, PatternHelper
#include <memory>                      // for make_shared
#include <utility>                     // for make_pair
#include <vector>                      // for vector

/****************************************************************************
 * Expressions
 *
 * Transforms the expression nodes of the AST into algebraic data types, a tree
 * of the Data_Kind type in hir.h. Each literal gets its type and size, and each
 * name is checked against its declaration. Statements are out of scope here,
 * and since the Parser's tree is right-associative with no real precedence,
 * Shunting_Yard (precedence.h) fixes the precedence of the tree next.
 *
 *   Brocoli source:  x = 5 + 3 * 2
 *
 *   ast node:  {"node": "assignment_expression",
 *               "root": ["="],
 *               "left": {"node": "lvalue", "root": "x"},
 *               "right": {"node": "relation_expression",
 *                         "root": ["+"], ...}}
 *
 *   HIR:  Symbol(LValue("x"),
 *                Relation(B_ADD,
 *                         Literal(5:int:4),
 *                         Relation(B_MUL, ...)))
 *
 *****************************************************************************/

namespace credence::language {

/**
 * @brief Print an expression's HIR to the HIR dump stream
 */
void dump_hir(hir::Data_Kind::Kind const& kind)
{
    if (hir_dump_tree) {
        print_hir(*hir_dump_stream, kind);
        *hir_dump_stream << '\n';
    } else
        *hir_dump_stream << hir_to_string(kind) << '\n';
}

namespace expression {

namespace m = matchit;

/**
 * @brief Transform an expression ast node into its Data_Kind, in the scope of
 * the symbols and globals
 */
Data_Kind transform(Node const& node,
    util::AST_Node const& hoisted_symbols,
    Symbol_Table<> const& symbols,
    Symbol_Table<> const& globals)
{
    auto kind = transform_expression(
        Context{ hoisted_symbols, symbols, globals }, node);
    if (hir_dump_stream)
        dump_hir(kind.value);
    return kind;
}

/**
 * @brief Transform an expression ast node into its Data_Kind
 */
Data_Kind transform_expression(Context const& context, Node const& node)
{
    auto expression = Data_Kind{};
    auto node_type = node["node"].to_string();

    // pointer indirection assignment, `*k = 10`
    if (node.has_key("left") and
        node["left"]["node"].to_string() == "assignment_expression") {
        expression.value = std::make_shared<Data_Kind>(
            transform_assignment_expression(context, node));
        return expression;
    }

    if (node_type == "indirect_lvalue" and
        node["left"]["node"].to_string() == "relation_expression")
        return transform_expression(context, move_indirection_to_operand(node));

    m::match(node_type)(
        m::pattern | "constant_literal" =
            [&] { expression.value = transform_constant_expression(node); },
        m::pattern | "integer_literal" =
            [&] { expression.value = transform_constant_expression(node); },
        m::pattern | "float_literal" =
            [&] { expression.value = transform_constant_expression(node); },
        m::pattern | "bool_literal" =
            [&] { expression.value = transform_constant_expression(node); },
        m::pattern | "double_literal" =
            [&] { expression.value = transform_constant_expression(node); },
        m::pattern | "string_literal" =
            [&] { expression.value = transform_constant_expression(node); },
        m::pattern | "lvalue" =
            [&] {
                expression.value = transform_lvalue_expression(context, node);
            },
        m::pattern | "vector_lvalue" =
            [&] {
                expression.value = transform_lvalue_expression(context, node);
            },
        m::pattern | "function_expression" =
            [&] {
                expression.value = std::make_shared<Data_Kind>(
                    transform_function_expression(context, node));
            },
        m::pattern | "evaluated_expression" =
            [&] {
                expression.value = std::make_shared<Data_Kind>(
                    transform_evaluated_expression(context, node));
            },
        m::pattern | "relation_expression" =
            [&] {
                expression.value = std::make_shared<Data_Kind>(
                    transform_relation_expression(context, node));
            },
        m::pattern | "ternary_expression" =
            [&] {
                expression.value = std::make_shared<Data_Kind>(
                    transform_ternary_expression(context, node));
            },
        m::pattern | "is_expression" =
            [&] {
                expression.value = std::make_shared<Data_Kind>(
                    transform_is_expression(context, node));
            },
        m::pattern | "indirect_lvalue" =
            [&] {
                expression.value = transform_lvalue_expression(context, node);
            },
        m::pattern | "assignment_expression" =
            [&] {
                expression.value = std::make_shared<Data_Kind>(
                    transform_assignment_expression(context, node));
            },
        m::pattern | m::_ =
            [&] {
                if (util::range_contains(
                        std::string_view{ node_type }, k_unary_expressions))
                    expression.value = std::make_shared<Data_Kind>(
                        transform_unary_expression(context, node));
                else
                    credence_error(
                        fmt::format("Invalid AST node type `{}`", node_type));
            });
    return expression;
}

/**
 * @brief Transform an expression ast node into a pointer to its Data_Kind
 */
Data_Kind::Pointer transform_expression_pointer(Context const& context,
    Node const& node)
{
    return std::make_shared<Data_Kind>(transform_expression(context, node));
}

/**
 * @brief Transform a function call and its arguments
 */
Data_Kind transform_function_expression(Context const& context,
    Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "function_expression");
    credence_assert(node["right"].to_deque().size() >= 1);
    Data_Kind expression{};
    std::vector<Data_Kind::Pointer> arguments{};
    auto argument_nodes = node["right"].to_deque();
    // no arguments, `[null]`
    if (!argument_nodes.empty() and not argument_nodes.front().is_null())
        for (auto& argument : argument_nodes)
            arguments.emplace_back(
                transform_expression_pointer(context, argument));
    auto callee = transform_lvalue_expression(context, node["left"]);
    expression.value = Data_Kind::Function{ callee, arguments };
    return expression;
}

/**
 * @brief Transform an expression wrapped in parentheses
 */
Data_Kind transform_evaluated_expression(Context const& context,
    Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "evaluated_expression");
    Data_Kind expression{};
    expression.value = transform_expression_pointer(context, node["root"]);
    return expression;
}

/**
 * @brief Transform an assignment into its left-hand-side and right-hand-side
 *
 *  Examples:
 *
 *    x = 5;
 *    *k = 10;     // an assignment through a pointer
 */
Data_Kind transform_assignment_expression(Context const& context,
    Node const& node)
{
    credence_assert(node.has_key("left"));
    auto left_child_node = node["left"];
    auto right_child_node = Node{};
    auto symbol = left_child_node;
    if (node["left"]["node"].to_string() == "assignment_expression") {
        left_child_node = util::AST::object();
        left_child_node["node"] = "indirect_lvalue";
        left_child_node["left"] = node["left"]["left"];
        left_child_node["root"][0] = "*";
        right_child_node = node["left"]["right"];
        symbol = left_child_node["left"];
    } else {
        credence_assert_equal(
            node["node"].to_string(), "assignment_expression");
        credence_assert(node.has_key("right"));
        right_child_node = node["right"];
    }
    if (!is_symbol(context, symbol))
        expression_error(context,
            "identifier of assignment not declared with 'auto' or 'extrn'",
            symbol["root"].to_string());
    Data_Kind expression{};
    expression.value =
        std::make_pair(transform_lvalue_expression(context, left_child_node),
            transform_expression_pointer(context, right_child_node));
    return expression;
}

/**
 * @brief Raise a compile error in an expression
 */
void expression_error(Context const& context,
    std::string_view message,
    std::string_view symbol,
    std::source_location const& location)
{
    credence_compile_error(location, message, symbol, context.hoisted_symbols);
}

} // namespace expression

} // namespace credence::language
