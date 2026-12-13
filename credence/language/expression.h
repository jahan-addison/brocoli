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

#include "hir/hir.h"         // for Data_Kind
#include "literal.h"         // for Literal
#include <array>             // for array
#include <credence/symbol.h> // for Symbol_Table
#include <credence/util.h>   // for AST_Node, CREDENCE_PRIVATE_UNLESS_TESTED
#include <easyjson.h>        // for JSON
#include <iosfwd>            // for ostream
#include <memory>            // for make_shared
#include <source_location>   // for source_location
#include <string>            // for basic_string, string
#include <string_view>       // for string_view
#include <vector>            // for vector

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

/**
 * @brief Transformer of expression ast nodes into algebraic data types, the
 * Data_Kind type in hir.h
 */
class Expression_Transformer
{

  public:
    Expression_Transformer(Expression_Transformer const&) = delete;
    Expression_Transformer& operator=(Expression_Transformer const&) = delete;
    ~Expression_Transformer() = default;

  public:
    using Data_Kind = hir::Data_Kind;
    using Literal = literal::Literal;
    using Node = util::AST_Node;
    using Parameters = std::vector<Data_Kind::Pointer>;

  public:
    explicit Expression_Transformer(util::AST_Node const& internal_symbols,
        Symbol_Table<> const& symbols = empty_symbols(),
        Symbol_Table<> const& globals = empty_symbols())
        : internal_symbols_(internal_symbols)
        , symbols_(symbols)
        , globals_(globals)
    {
    }

  public:
    static inline Data_Kind transform(util::AST_Node const& node,
        util::AST_Node const& internals,
        Symbol_Table<> const& symbols = {},
        Symbol_Table<> const& globals = {})
    {
        auto transformer =
            Expression_Transformer{ internals, symbols, globals };
        auto kind = transformer.transform_from_node(node);
        if (hir_dump_stream)
            dump_hir(kind.value);
        return kind;
    }

  public:
    Data_Kind transform_from_node(Node const& node);

    inline Data_Kind::Pointer make_expression_pointer_from_ast(Node const& node)
    {
        return std::make_shared<Data_Kind>(transform_from_node(node));
    }

  public:
    inline bool is_symbol(Node const& node)
    {
        auto lvalue = node["root"].to_string();
        return symbols_.is_defined(lvalue) or globals_.is_defined(lvalue) or
               is_member_symbol(lvalue);
    }

    /**
     * @brief Check if an lvalue is a member of a symbol, e.g. `m.ab`
     *
     * The type checker resolves the member against the union of its symbol
     */
    inline bool is_member_symbol(std::string const& lvalue)
    {
        auto separator = lvalue.find('.');
        return separator != std::string::npos and
               symbols_.is_defined(lvalue.substr(0, separator));
    }

    inline bool is_defined(std::string const& label)
    {
        return internal_symbols_.has_key(label);
    }

    /**
     * @brief Check if a label is a function in the hoisted symbols
     */
    inline bool is_function(std::string const& label)
    {
        return internal_symbols_.has_key(label) and
               internal_symbols_.at(label)["type"].to_string() ==
                   "function_definition";
    }

    // clang-format off
  CREDENCE_PRIVATE_UNLESS_TESTED:
    Data_Kind from_evaluated_expression_node(Node const& node);
    Data_Kind from_function_expression_node(Node const& node);
    Node from_indirect_relation_node(Node const& node);

  CREDENCE_PRIVATE_UNLESS_TESTED:
    Data_Kind from_relation_expression_node(Node const& node);

  private:
    Data_Kind from_ternary_expression_node(Node const& node);

  CREDENCE_PRIVATE_UNLESS_TESTED:
    Data_Kind from_is_expression_node(Node const& node);
    Data_Kind from_unary_expression_node(Node const& node);

  CREDENCE_PRIVATE_UNLESS_TESTED:
    Data_Kind::LValue from_lvalue_expression_node(Node const& node);
    Literal from_indirect_identifier_node(Node const& node);
    Literal from_vector_identifier_node(Node const& node);

  CREDENCE_PRIVATE_UNLESS_TESTED:
    Data_Kind from_assignment_expression_node(Node const& node);

  CREDENCE_PRIVATE_UNLESS_TESTED:
    Literal from_constant_expression_node(Node const& node);
    Literal from_integer_literal_node(Node const& node);
    Literal from_float_literal_node(Node const& node);
    Literal from_bool_literal_node(Node const& node);
    Literal from_double_literal_node(Node const& node);
    Literal from_string_literal_node(Node const& node);
    Literal from_constant_literal_node(Node const& node);

  private:
    /**
     * @brief Get an empty symbol table for a transformer with no scope
     */
    static Symbol_Table<> const& empty_symbols()
    {
        static Symbol_Table<> const symbols{};
        return symbols;
    }

    void expression_error(
        std::string_view message,
        std::string_view symbol,
        std::source_location const& location = std::source_location::current());

  private:
    // clang-format on
    const std::array<std::string, 6> unary_types = { "pre_inc_dec_expression",
        "post_inc_dec_expression",
        "indirect_lvalue",
        "unary_indirection",
        "address_of_expression",
        "unary_expression" };
    // clang-format off
  CREDENCE_PRIVATE_UNLESS_TESTED:
    util::AST_Node const& internal_symbols_;
    Symbol_Table<> const& symbols_;
    Symbol_Table<> const& globals_;
};

// clang-format on

inline hir::Data_Kind::Pointer lower_node_to_hir(util::AST_Node const& node,
    util::AST_Node const& internals,
    Symbol_Table<> const& symbols = {},
    Symbol_Table<> const& globals = {})
{
    return std::make_shared<hir::Data_Kind>(
        Expression_Transformer::transform(node, internals, symbols, globals));
}

} // namespace language
