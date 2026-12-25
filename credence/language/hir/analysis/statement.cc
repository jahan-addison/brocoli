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

#include <credence/error.h> // for credence_assert, credence_assert_equal
#include <credence/language/expression/expression.h> // for transform
#include <credence/language/literal.h> // for NULL_LITERAL, WORD_LITERAL
#include <credence/object/vector.h>    // for Vector
#include <easyjson.h>                  // for JSON
#include <fmt/format.h>                // for format
#include <matchit.h>                   // for pattern, match, _
#include <utility>                     // for cmp_greater
#include <vector>                      // for vector

namespace credence::language::hir::analysis {

namespace m = matchit;

using type_checking::Storage;
using type_checking::Value;

/**
 * @brief Check a statement in the current stack frame
 */
void check_statement(Context& context, Node const& node)
{
    m::match(node["root"].to_string())(
        m::pattern | "block" = [&] { check_block_statement(context, node); },
        m::pattern | "auto" = [&] { check_auto_statement(context, node); },
        m::pattern | "union" = [&] { check_union_statement(context, node); },
        m::pattern | "extrn" = [&] { check_extrn_statement(context, node); },
        m::pattern | "if" = [&] { check_if_statement(context, node); },
        m::pattern | "while" = [&] { check_while_statement(context, node); },
        m::pattern | "switch" = [&] { check_switch_statement(context, node); },
        m::pattern | "label" = [&] { check_label_statement(context, node); },
        m::pattern | "goto" = [&] { check_goto_statement(context, node); },
        m::pattern | "return" = [&] { check_return_statement(context, node); },
        m::pattern | "rvalue" = [&] { check_rvalue_statement(context, node); },
        m::pattern | m::_ = [&] {});
}

/**
 * @brief Check each statement in a block
 */
void check_block_statement(Context& context, Node const& node)
{
    credence_assert_equal(node["root"].to_string(), "block");
    for (auto& statement : node["left"].array_range())
        check_statement(context, statement);
}

/**
 * @brief Declare scalars, vectors, and pointers from an auto statement
 */
void check_auto_statement(Context& context, Node const& node)
{
    credence_assert(node.has_key("left"));
    auto& frame = context.scope.frame();
    for (auto& ident : node["left"].array_range()) {
        auto name = ident["node"].to_string() == "indirect_lvalue"
                        ? ident["left"]["root"].to_string()
                        : ident["root"].to_string();
        if (context.scope.symbols().is_defined(name))
            semantic_error(context,
                "identifier is already defined in auto declaration",
                name);
        m::match(ident["node"].to_string())(
            m::pattern | "lvalue" =
                [&] {
                    context.scope.set_symbol_by_name(
                        name, literal::NULL_LITERAL);
                    frame.locals[name] = Value{ Storage::SCALAR, "null" };
                },
            m::pattern | "vector_lvalue" =
                [&] {
                    auto size = ident["left"]["root"].to_int();
                    if (std::cmp_greater(
                            size, type_checking::k_max_vector_size))
                        semantic_error(context,
                            fmt::format("invalid vector declaration, size "
                                        "'{}' is a stack overflow",
                                size),
                            name);
                    context.scope.set_symbol_by_name(name,
                        {
                            static_cast<unsigned char>('0'),
                            { "byte", size }
                    });
                    frame.vectors[name].size = static_cast<std::size_t>(size);
                    context.objects->get_stack_frame(context.scope.label())
                        .vectors.insert(name,
                            object::Vector{
                                name, static_cast<std::size_t>(size) });
                },
            m::pattern | "indirect_lvalue" =
                [&] {
                    context.scope.set_symbol_by_name(
                        name, literal::WORD_LITERAL);
                    frame.locals[name] = Value{ Storage::POINTER, "null" };
                });
    }
}

/**
 * @brief Declare union variables in the stack frame from a union statement
 *
 *  Examples:
 *
 *    union data_t m, k;    // allowed
 *    auto x;
 *    union data_t x;       // not allowed, x is defined
 *    union other_t n;      // not allowed, other_t is not defined
 */
void check_union_statement(Context& context, Node const& node)
{
    credence_assert(node.has_key("right"));
    auto label = node["left"].to_string();
    if (!context.unions.contains(label))
        semantic_error(context, "union is not defined", label);
    for (auto& ident : node["right"].array_range()) {
        auto name = ident["root"].to_string();
        if (context.scope.symbols().is_defined(name))
            semantic_error(context,
                "identifier is already defined in union declaration",
                name);
        set_union_variable(context, name, label);
    }
}

/**
 * @brief Declare global vectors and global union variables in the stack
 * frame from an extrn statement
 */
void check_extrn_statement(Context& context, Node const& node)
{
    credence_assert(node.has_key("left"));
    for (auto& ident : node["left"].array_range()) {
        auto name = ident["root"].to_string();
        if (context.objects->union_globals().contains(name)) {
            set_union_variable(context,
                name,
                context.objects->union_globals().at(name).symbol);
            continue;
        }
        if (!context.objects->globals().is_defined(name))
            semantic_error(context, "symbol not defined in global scope", name);
        context.scope.set_symbol_by_name(
            name, context.objects->globals().get_pointer_by_name(name));
    }
}

/**
 * @brief Check an if statement and its else
 */
void check_if_statement(Context& context, Node const& node)
{
    check_expression(context, node["left"]);
    auto blocks = node["right"].to_deque();
    check_statement(context, blocks.at(0));
    if (!blocks.at(1).is_null())
        check_statement(context, blocks.at(1));
}

/**
 * @brief Check a while statement
 */
void check_while_statement(Context& context, Node const& node)
{
    check_expression(context, node["left"]);
    check_statement(context, node["right"].to_deque().at(0));
}

/**
 * @brief Check a switch statement and its cases
 */
void check_switch_statement(Context& context, Node const& node)
{
    check_expression(context, node["left"]);
    for (auto& case_statement : node["right"].array_range()) {
        check_expression(context, case_statement["left"]);
        for (auto& statement : case_statement["right"].array_range())
            check_statement(context, statement);
    }
}

/**
 * @brief Declare a label in the current stack frame
 */
void check_label_statement(Context& context, Node const& node)
{
    credence_assert(node.has_key("left"));
    auto label = node["left"].to_deque().front().to_string();
    auto& frame = context.scope.frame();
    if (frame.labels.contains(label))
        semantic_error(context, "label is already defined", label);
    frame.labels.emplace(label);
}

/**
 * @brief Check that a goto statement's label exists
 */
void check_goto_statement(Context& context, Node const& node)
{
    credence_assert(node.has_key("left"));
    auto label = node["left"].to_deque().front().to_string();
    if (!context.objects->hoisted_symbols().has_key(label))
        semantic_error(context, "label does not exist", label);
}

/**
 * @brief Type check a return statement's value
 *
 * A function may return from more than one statement, but each return
 * value must be the same type
 */
void check_return_statement(Context& context, Node const& node)
{
    credence_assert(node.has_key("left"));
    auto expressions = get_expression_nodes(node["left"]);
    if (expressions.empty())
        return;
    auto type_context = get_type_checking_context(context);
    for (auto it = expressions.begin(); it != expressions.end() - 1; it++)
        type_checking::type_check_expression(type_context,
            expression::transform(*it,
                context.objects->hoisted_symbols(),
                context.scope.symbols(),
                context.objects->globals())
                .value);
    type_checking::type_check_return_expression(type_context,
        expression::transform(expressions.back(),
            context.objects->hoisted_symbols(),
            context.scope.symbols(),
            context.objects->globals())
            .value);
}

/**
 * @brief Type check each expression of an rvalue statement
 */
void check_rvalue_statement(Context& context, Node const& node)
{
    credence_assert(node.has_key("left"));
    check_expression(context, node["left"]);
}

/**
 * @brief Transform and type check an expression node or array of nodes
 */
Value check_expression(Context& context, Node const& node)
{
    Value value{};
    auto type_context = get_type_checking_context(context);
    for (auto const& expression : get_expression_nodes(node))
        value = type_checking::type_check_expression(type_context,
            expression::transform(expression,
                context.objects->hoisted_symbols(),
                context.scope.symbols(),
                context.objects->globals())
                .value);
    return value;
}

/**
 * @brief Get the type checking context of the current stack frame
 */
type_checking::Context get_type_checking_context(Context& context)
{
    return type_checking::Context{ context.scope.frame(),
        context.vectors,
        context.unions,
        context.objects->hoisted_symbols(),
        context.parameters };
}

/**
 * @brief Flatten a node or nested arrays of nodes into expression nodes
 */
std::vector<Node> get_expression_nodes(Node const& node)
{
    std::vector<Node> expressions{};
    if (node.JSON_type() != util::AST_Node::Class::Array) {
        if (!node.is_null())
            expressions.emplace_back(node);
        return expressions;
    }
    for (auto& expression : node.array_range()) {
        auto nested = get_expression_nodes(expression);
        expressions.insert(expressions.end(), nested.begin(), nested.end());
    }
    return expressions;
}

/**
 * @brief Declare a union variable in the current stack frame
 *
 * Each tag, `m.ab`, is a member of the variable's symbol, resolved by the type
 * checker
 */
void set_union_variable(Context& context,
    LValue const& name,
    Label const& label)
{
    context.scope.frame().unions[name] = label;
    context.scope.set_symbol_by_name(name, literal::WORD_LITERAL);
}
} // namespace credence::language::hir::analysis
