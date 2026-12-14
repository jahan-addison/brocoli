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

#pragma once

#include <array>                       // for array
#include <credence/language/hir/hir.h> // for Data_Kind
#include <credence/language/literal.h> // for Literal
#include <credence/symbol.h>           // for Symbol_Table
#include <credence/util.h>             // for AST_Node
#include <iosfwd>                      // for ostream
#include <source_location>             // for source_location
#include <string>                      // for string
#include <string_view>                 // for string_view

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

// when set, transform prints the HIR of each expression here, as a tree when
// hir_dump_tree is set, and on one line otherwise
inline std::ostream* hir_dump_stream = nullptr;
inline bool hir_dump_tree = false;

void dump_hir(hir::Data_Kind::Kind const& kind);

namespace expression {

using Data_Kind = hir::Data_Kind;
using Literal = literal::Literal;
using Node = util::AST_Node;

/**
 * @brief Hoisted symbols, and the symbols and globals in scope of an
 * expression
 */
// cppcheck-suppress-begin uninitMemberVarNoCtor
struct Context
{
    util::AST_Node const& hoisted_symbols;
    Symbol_Table<> const& symbols;
    Symbol_Table<> const& globals;
};
// cppcheck-suppress-end uninitMemberVarNoCtor

/**
 * @brief Unary expression node kinds
 */
inline constexpr std::array<std::string_view, 6> k_unary_expressions = {
    "pre_inc_dec_expression",
    "post_inc_dec_expression",
    "indirect_lvalue",
    "unary_indirection",
    "address_of_expression",
    "unary_expression"
};

/**
 * @brief Check if an lvalue is a member of a symbol, such as `m.ab`
 *
 * The type checker resolves the member against the union of its symbol
 */
inline bool is_member_symbol(Context const& context, std::string const& lvalue)
{
    auto separator = lvalue.find('.');
    return separator != std::string::npos and
           context.symbols.is_defined(lvalue.substr(0, separator));
}

/**
 * @brief Check if a node's name is a symbol, a global, or a member of a symbol
 */
inline bool is_symbol(Context const& context, Node const& node)
{
    auto lvalue = node["root"].to_string();
    return context.symbols.is_defined(lvalue) or
           context.globals.is_defined(lvalue) or
           is_member_symbol(context, lvalue);
}

/**
 * @brief Check if a label is in the hoisted symbols
 */
inline bool is_defined(Context const& context, std::string const& label)
{
    return context.hoisted_symbols.has_key(label);
}

/**
 * @brief Check if a label is a function in the hoisted symbols
 */
inline bool is_function(Context const& context, std::string const& label)
{
    return context.hoisted_symbols.has_key(label) and
           context.hoisted_symbols.at(label)["type"].to_string() ==
               "function_definition";
}

Data_Kind transform(Node const& node,
    util::AST_Node const& hoisted_symbols,
    Symbol_Table<> const& symbols = {},
    Symbol_Table<> const& globals = {});

// expression
Data_Kind transform_expression(Context const& context, Node const& node);
Data_Kind::Pointer transform_expression_pointer(Context const& context,
    Node const& node);
Data_Kind transform_function_expression(Context const& context,
    Node const& node);
Data_Kind transform_evaluated_expression(Context const& context,
    Node const& node);
Data_Kind transform_assignment_expression(Context const& context,
    Node const& node);
void expression_error(Context const& context,
    std::string_view message,
    std::string_view symbol,
    std::source_location const& location = std::source_location::current());

// relation
Data_Kind transform_relation_expression(Context const& context,
    Node const& node);
Data_Kind transform_ternary_expression(Context const& context,
    Node const& node);
Data_Kind transform_is_expression(Context const& context, Node const& node);
Node move_indirection_to_operand(Node const& node);

// unary
Data_Kind transform_unary_expression(Context const& context, Node const& node);

// lvalue
Data_Kind::LValue transform_lvalue_expression(Context const& context,
    Node const& node);
Literal transform_indirect_identifier(Context const& context, Node const& node);
Literal transform_vector_identifier(Context const& context, Node const& node);

// constant
Literal transform_constant_expression(Node const& node);
Literal transform_integer_literal(Node const& node);
Literal transform_float_literal(Node const& node);
Literal transform_double_literal(Node const& node);
Literal transform_bool_literal(Node const& node);
Literal transform_string_literal(Node const& node);
Literal transform_constant_literal(Node const& node);

} // namespace expression

} // namespace credence::language
