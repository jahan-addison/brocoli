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

#include <credence/error.h>          // for credence_error
#include <credence/language/lexer.h> // for Lexer, Token, Token_Type
#include <credence/util.h>           // for AST_Node, AST
#include <cstddef>                   // for size_t
#include <easyjson.h>                // for JSON
#include <fmt/format.h>              // for format
#include <optional>                  // for optional, nullopt
#include <string>                    // for string
#include <string_view>               // for string_view
#include <utility>                   // for move
#include <vector>                    // for vector

/****************************************************************************
 *
 * Brocoli language Parser
 *
 * Hand-written recursive-descent parser that transforms a token stream (see
 * lexer.h) into an AST. It began as the AST and parse tree structure of the
 * Python frontend's Lark transformer, and has grown with Brocoli - the
 * program node and its declarations, unions, and `is` expressions:
 *
 * https://github.com/jahan-addison/augur/blob/master/augur/transformer.py
 *
 * A definition calls a statement, and a statement calls an expression, never
 * the other way round.
 *
 * See grammar.lark for details on the language grammar.
 *
 *****************************************************************************/

namespace credence::language::parser {

using Node = util::AST_Node;
using Maybe_Node = std::optional<Node>;

// identifier max size
constexpr std::size_t k_identifier_max_length = 16;

/**
 * @brief Tokens of a source program and the parse position
 */
class Token_Stream
{
  public:
    explicit Token_Stream(std::string source);
    Token_Stream(Token_Stream const&) = delete;
    Token_Stream& operator=(Token_Stream const&) = delete;
    Token_Stream(Token_Stream&&) = delete;
    Token_Stream& operator=(Token_Stream&&) = delete;
    ~Token_Stream() = default;

  public:
    /**
     * @brief Get the token at the parse position
     */
    Token const& current() const { return tokens_[position_]; }

    /**
     * @brief Get the token `ahead` positions past the current one, clamped to
     * the end of file
     */
    Token const& peek(std::size_t ahead = 1) const
    {
        auto index = position_ + ahead;
        if (index >= tokens_.size())
            return tokens_.back();
        return tokens_[index];
    }

    /**
     * @brief Consume and return the current token
     */
    Token const& advance()
    {
        auto const& token = current();
        if (position_ + 1 < tokens_.size())
            ++position_;
        return token;
    }

    /**
     * @brief Check if the current token is a type
     */
    bool check(Token_Type type) const { return current().type == type; }

    /**
     * @brief Check if the token `ahead` positions past the current one is a
     * type
     */
    bool check_ahead(std::size_t ahead, Token_Type type) const
    {
        return peek(ahead).type == type;
    }

    /**
     * @brief Consume the current token if it matches type
     */
    bool match(Token_Type type)
    {
        if (!check(type))
            return false;
        advance();
        return true;
    }

    /**
     * @brief Consume the current token, or raise a syntax error
     */
    Token const& expect(Token_Type type, std::string_view what)
    {
        if (!check(type))
            error(fmt::format(
                "expected {} but found '{}'", what, current().lexeme));
        return advance();
    }

    /**
     * @brief Get the source text between two tokens, such as the whitespace
     * in `loop :`
     */
    std::string_view get_source_between(Token const& left,
        Token const& right) const
    {
        if (right.start_pos <= left.end_pos)
            return {};
        return lexer_.source().substr(
            left.end_pos, right.start_pos - left.end_pos);
    }

    /**
     * @brief Raise a syntax error at the current token's source position
     */
    void error(std::string_view message) const
    {
        auto const& token = current();
        credence_error(fmt::format("syntax error at line {} column {}: {}",
            token.line,
            token.column,
            message));
    }

  private:
    // before tokens_, each a view into its buffer
    Lexer lexer_;
    std::vector<Token> tokens_;
    std::size_t position_{ 0 };
};

/**
 * @brief Create a string node
 */
inline Node json_string(std::string s)
{
    return Node(std::move(s));
}

/**
 * @brief Create an integer node
 */
inline Node json_int(long v)
{
    return Node(v);
}

/**
 * @brief Create a floating point node
 */
inline Node json_float(double v)
{
    return Node(v);
}

/**
 * @brief Create an operator root, an array of the operator
 */
inline Node operator_root(std::string_view op)
{
    auto arr = util::AST::array();
    arr.append(json_string(std::string(op)));
    return arr;
}

/**
 * @brief Create a node, matching augur's transformer __construct_node
 */
inline Node make_node(std::string_view node_type,
    Node root,
    Maybe_Node left = std::nullopt,
    Maybe_Node right = std::nullopt)
{
    auto node = util::AST::object();
    node["node"] = json_string(std::string(node_type));
    node["root"] = std::move(root);
    if (left.has_value())
        node["left"] = *left;
    if (right.has_value())
        node["right"] = *right;
    return node;
}

/**
 * @brief Check if a node is an lvalue, a name, vector element, or
 * indirection
 */
inline bool is_lvalue_node(Node const& node)
{
    auto type = node["node"].to_string();
    return type == "lvalue" || type == "vector_lvalue" ||
           type == "indirect_lvalue";
}

Node parse(std::string source);

// definitions

Node parse_program(Token_Stream& stream);
Node parse_definition(Token_Stream& stream);
Maybe_Node parse_declaration(Token_Stream& stream);
Node parse_function_definition(Token_Stream& stream, Token const& name);
Node parse_union_definition(Token_Stream& stream);
Node parse_vector_definition(Token_Stream& stream, Token const& name);
Node parse_union_declaration(Token_Stream& stream);
Node parse_variable_declaration(Token_Stream& stream);
Node parse_vector_symbol(Token_Stream& stream);
Node parse_union_tag_symbol(Token_Stream& stream);
Maybe_Node parse_vector_size(Token_Stream& stream);

// statements

Node parse_function_body(Token_Stream& stream);
bool at_label(Token_Stream const& stream);
Node parse_statement(Token_Stream& stream, bool allow_block_and_return);
Node parse_block_statement(Token_Stream& stream);
Node parse_label_statement(Token_Stream& stream);
Node parse_auto_statement(Token_Stream& stream);
Node parse_extrn_statement(Token_Stream& stream);
Node parse_union_statement(Token_Stream& stream);
Node parse_case_statement(Token_Stream& stream);
Node parse_goto_statement(Token_Stream& stream);
Node parse_if_statement(Token_Stream& stream);
Node parse_return_statement(Token_Stream& stream);
Node parse_expression(Token_Stream& stream);
Node parse_rvalue_statement(Token_Stream& stream);
Node parse_while_statement(Token_Stream& stream);
Node parse_switch_statement(Token_Stream& stream);
Node parse_break_statement(Token_Stream& stream);

// expressions

bool at_binary_operator(Token_Stream const& stream);
Node parse_rvalue(Token_Stream& stream);
Node parse_union_tag(Token_Stream& stream);
Node parse_rvalue_primary(Token_Stream& stream);
Node parse_unary_operand(Token_Stream& stream);
Node parse_lvalue(Token_Stream& stream);
Node parse_constant(Token_Stream& stream);
Node parse_call_arguments_or_parameters(Token_Stream& stream);

} // namespace credence::language::parser
