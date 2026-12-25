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

#include <credence/language/parser/parser.h>

#include <credence/language/lexer.h> // for Token, Token_Type
#include <credence/util.h>           // for AST
#include <easyjson.h>                // for JSON
#include <fmt/format.h>              // for format
#include <string>                    // for string, stol

namespace credence::language::parser {

/**
 * @brief Program root: definitions and declarations
 */
Node parse_program(Token_Stream& stream)
{
    auto definitions = util::AST::array();
    auto declarations = util::AST::array();
    while (!stream.check(Token_Type::END_OF_FILE)) {
        auto declaration = parse_declaration(stream);
        if (declaration.has_value()) {
            declarations.append(*declaration);
            continue;
        }
        definitions.append(parse_definition(stream));
    }
    return make_node("program", json_string("root"), definitions, declarations);
}

/**
 * @brief Parse a top-level definition
 */
Node parse_definition(Token_Stream& stream)
{
    if (stream.check(Token_Type::KEYWORD_UNION) and
        stream.check_ahead(1, Token_Type::IDENTIFIER) and
        stream.check_ahead(2, Token_Type::LBRACE)) {
        return parse_union_definition(stream);
    }
    if (stream.check(Token_Type::IDENTIFIER) and
        stream.check_ahead(1, Token_Type::LPAREN)) {
        auto name = stream.expect(Token_Type::IDENTIFIER, "an identifier");
        return parse_function_definition(stream, name);
    }
    auto name = stream.expect(Token_Type::IDENTIFIER, "an identifier");
    if (!stream.check(Token_Type::LBRACKET))
        stream.error(
            fmt::format("expected '(' or '[' after '{}'", name.lexeme));
    return parse_vector_definition(stream, name);
}

/**
 * @brief Parse a top-level declaration
 */
Maybe_Node parse_declaration(Token_Stream& stream)
{
    if (stream.check(Token_Type::KEYWORD_UNION) and
        stream.check_ahead(1, Token_Type::IDENTIFIER) and
        stream.check_ahead(2, Token_Type::IDENTIFIER))
        return parse_union_declaration(stream);
    if (stream.check(Token_Type::IDENTIFIER) and
        not stream.check_ahead(1, Token_Type::LPAREN) and
        not stream.check_ahead(1, Token_Type::LBRACKET))
        return parse_variable_declaration(stream);
    return std::nullopt;
}

/**
 * @brief Parse a function definition's parameter list and body
 */
Node parse_function_definition(Token_Stream& stream, Token const& name)
{
    stream.advance(); // '('
    auto parameters = parse_call_arguments_or_parameters(stream);
    stream.expect(Token_Type::RPAREN, "')'");
    auto body = parse_function_body(stream);
    return make_node("function_definition",
        json_string(std::string(name.lexeme)),
        parameters,
        body);
}

/**
 * @brief Parse a union definition and its initial tag values
 */
Node parse_union_definition(Token_Stream& stream)
{
    stream.advance(); // 'union'
    auto name = std::string(
        stream.expect(Token_Type::IDENTIFIER, "an identifier").lexeme);
    auto values = util::AST::array();
    stream.expect(Token_Type::LBRACE, "'{'");
    while (!stream.check(Token_Type::RBRACE)) {
        values.append(parse_union_tag_symbol(stream));
        stream.match(Token_Type::COMMA); // the separating comma is optional
    }
    stream.expect(Token_Type::RBRACE, "'}'");
    stream.expect(Token_Type::SEMICOLON, "';'");
    return make_node("union_definition", json_string(name), values);
}

/**
 * @brief Parse a vector definition's optional size and initial values
 */
Node parse_vector_definition(Token_Stream& stream, Token const& name)
{
    auto values = util::AST::array();
    auto size = parse_vector_size(stream);
    if (!stream.check(Token_Type::SEMICOLON)) {
        values.append(parse_vector_symbol(stream));
        while (!stream.check(Token_Type::SEMICOLON)) {
            stream.match(Token_Type::COMMA); // the separating comma is optional
            values.append(parse_vector_symbol(stream));
        }
    }
    stream.expect(Token_Type::SEMICOLON, "';'");
    return make_node("vector_definition",
        json_string(std::string(name.lexeme)),
        size,
        values);
}

/**
 * @brief Parse a top-level union declaration
 */
Node parse_union_declaration(Token_Stream& stream)
{
    stream.advance(); // 'union'
    auto left = json_string(std::string(
        stream.expect(Token_Type::IDENTIFIER, "an identifier").lexeme));
    auto right = util::AST::array();
    auto name = std::string(
        stream.expect(Token_Type::IDENTIFIER, "an identifier").lexeme);
    right.append(make_node("lvalue", json_string(name)));
    while (stream.match(Token_Type::COMMA)) {
        name = std::string(
            stream.expect(Token_Type::IDENTIFIER, "an identifier").lexeme);
        right.append(make_node("lvalue", json_string(name)));
    }
    stream.expect(Token_Type::SEMICOLON, "';'");
    return make_node("declaration", json_string("union"), left, right);
}

/**
 * @brief Parse a global variable and its initial value
 *
 * A global with more than one value is a vector, and is defined with "[]".
 */
Node parse_variable_declaration(Token_Stream& stream)
{
    auto name = std::string(
        stream.expect(Token_Type::IDENTIFIER, "an identifier").lexeme);
    auto value = util::AST::array();
    if (stream.check(Token_Type::SEMICOLON))
        stream.error(fmt::format("'{}' has no initial value", name));
    value.append(parse_vector_symbol(stream));
    if (!stream.check(Token_Type::SEMICOLON))
        stream.error(fmt::format(
            "'{}' has more than one value, a vector is defined with '[]'",
            name));
    stream.expect(Token_Type::SEMICOLON, "';'");
    return make_node(
        "declaration", json_string("variable"), json_string(name), value);
}

/**
 * @brief Parse a global's initial value, a constant
 */
Node parse_vector_symbol(Token_Stream& stream)
{
    if (stream.check(Token_Type::IDENTIFIER))
        stream.error(
            fmt::format("a global is initialized with a constant, found '{}'",
                stream.current().lexeme));
    return parse_constant(stream);
}

/**
 * @brief Parse one union initial tag: an identifier and its tag type
 */
Node parse_union_tag_symbol(Token_Stream& stream)
{
    auto name = std::string(
        stream.expect(Token_Type::IDENTIFIER, "an identifier").lexeme);
    auto left = util::AST::array();
    if (stream.check(Token_Type::LPAREN)) {
        // The union item is a tagged vector:
        // union data_t {
        //     list (0, "", "", 0.0f),
        // };
        stream.expect(Token_Type::LPAREN, "'('");
        left.append(parse_constant(stream));
        while (stream.match(Token_Type::COMMA)) {
            left.append(parse_constant(stream));
        }
        stream.expect(Token_Type::RPAREN, "')'");
    } else {
        left.append(parse_constant(stream));
    }
    return make_node("tag", json_string(name), left, std::nullopt);
}

/**
 * @brief Parse a vector's "[" integer? "]" size
 */
Maybe_Node parse_vector_size(Token_Stream& stream)
{
    if (!stream.check(Token_Type::LBRACKET))
        return std::nullopt;
    stream.advance(); // '['
    if (stream.check(Token_Type::RBRACKET)) {
        // empty brackets, `name[];`, have no size
        stream.advance();
        return std::nullopt;
    }
    auto text = std::string(
        stream.expect(Token_Type::INTEGER, "an integer vector size").lexeme);
    auto size = make_node("v_size", json_int(std::stol(text)));
    stream.expect(Token_Type::RBRACKET, "']'");
    return size;
}
} // namespace credence::language::parser
