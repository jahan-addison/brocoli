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

#include <credence/language/lexer.h> // for Token_Type
#include <credence/util.h>           // for AST
#include <easyjson.h>                // for JSON
#include <matchit.h>                 // for match, pattern
#include <string>                    // for string

namespace credence::language::parser {

namespace m = matchit;

/**
 * @brief Parse a function body: statement_2* followed by an optional return
 */
Node parse_function_body(Token_Stream& stream)
{
    stream.expect(Token_Type::LBRACE, "'{'");
    auto body = util::AST::array();
    while (!stream.check(Token_Type::RBRACE) &&
           !stream.check(Token_Type::KEYWORD_RETURN)) {
        body.append(parse_statement(stream, false));
    }
    if (stream.check(Token_Type::KEYWORD_RETURN)) {
        body.append(parse_return_statement(stream));
    }
    stream.expect(Token_Type::RBRACE, "'}'");
    return make_node("statement", json_string("block"), body, std::nullopt);
}

/**
 * @brief Check if the current token is a NAME immediately followed by ':'
 */
bool at_label(Token_Stream const& stream)
{
    return stream.check(Token_Type::IDENTIFIER) &&
           stream.check_ahead(1, Token_Type::COLON);
}

/**
 * @brief Parse a statement by its leading token
 *
 * A block, and the body of an if, while, or switch, allows a block and a
 * return. A function body's statements, `statement_2`, allow neither, since
 * the body ends in its return statement.
 */
Node parse_statement(Token_Stream& stream, bool allow_block_and_return)
{
    if (allow_block_and_return && stream.check(Token_Type::LBRACE))
        return parse_block_statement(stream);
    if (at_label(stream))
        return parse_label_statement(stream);
    return m::match(stream.current().type)(
        m::pattern | Token_Type::KEYWORD_AUTO =
            [&] { return parse_auto_statement(stream); },
        m::pattern | Token_Type::KEYWORD_EXTRN =
            [&] { return parse_extrn_statement(stream); },
        m::pattern | Token_Type::KEYWORD_UNION =
            [&] { return parse_union_statement(stream); },
        m::pattern |
            Token_Type::KEYWORD_IF = [&] { return parse_if_statement(stream); },
        m::pattern | Token_Type::KEYWORD_WHILE =
            [&] { return parse_while_statement(stream); },
        m::pattern | Token_Type::KEYWORD_SWITCH =
            [&] { return parse_switch_statement(stream); },
        m::pattern | Token_Type::KEYWORD_BREAK =
            [&] { return parse_break_statement(stream); },
        m::pattern | Token_Type::KEYWORD_GOTO =
            [&] { return parse_goto_statement(stream); },
        m::pattern | Token_Type::KEYWORD_RETURN =
            [&] {
                if (!allow_block_and_return)
                    stream.error(
                        "'return' is only allowed as the last statement of "
                        "a function body");
                return parse_return_statement(stream);
            },
        m::pattern | m::_ = [&] { return parse_rvalue_statement(stream); });
}

/**
 * @brief Parse "{" statement* "}"
 */
Node parse_block_statement(Token_Stream& stream)
{
    stream.expect(Token_Type::LBRACE, "'{'");
    auto body = util::AST::array();
    while (!stream.check(Token_Type::RBRACE)) {
        body.append(parse_statement(stream, true));
    }
    stream.expect(Token_Type::RBRACE, "'}'");
    return make_node("statement", json_string("block"), body, std::nullopt);
}

/**
 * @brief Parse a label: NAME ":"
 */
Node parse_label_statement(Token_Stream& stream)
{
    auto const& label = stream.advance(); // NAME
    auto const& colon = stream.expect(Token_Type::COLON, "':'");
    // whitespace before the ':' is part of the name, `loop :`
    auto name = std::string(label.lexeme) +
                std::string(stream.get_source_between(label, colon));
    auto left = util::AST::array();
    left.append(json_string(name));
    return make_node("statement", json_string("label"), left, std::nullopt);
}

/**
 * @brief Parse "auto" lvalue ("," lvalue)* ";"
 */
Node parse_auto_statement(Token_Stream& stream)
{
    stream.advance(); // 'auto'
    auto left = util::AST::array();
    left.append(parse_lvalue(stream));
    while (stream.match(Token_Type::COMMA)) {
        left.append(parse_lvalue(stream));
    }
    stream.expect(Token_Type::SEMICOLON, "';'");
    return make_node("statement", json_string("auto"), left, std::nullopt);
}

/**
 * @brief Parse "extrn" NAME ("," NAME)* ";"
 */
Node parse_extrn_statement(Token_Stream& stream)
{
    stream.advance(); // 'extrn'
    auto left = util::AST::array();
    auto name = std::string(
        stream.expect(Token_Type::IDENTIFIER, "an identifier").lexeme);
    left.append(make_node("lvalue", json_string(name)));
    while (stream.match(Token_Type::COMMA)) {
        name = std::string(
            stream.expect(Token_Type::IDENTIFIER, "an identifier").lexeme);
        left.append(make_node("lvalue", json_string(name)));
    }
    stream.expect(Token_Type::SEMICOLON, "';'");
    return make_node("statement", json_string("extrn"), left, std::nullopt);
}

/**
 * @brief Parse "union" NAME NAME ("," NAME)* ";"
 */
Node parse_union_statement(Token_Stream& stream)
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
    return make_node("statement", json_string("union"), left, right);
}

/**
 * @brief Parse "case" constant ":" statement*
 */
Node parse_case_statement(Token_Stream& stream)
{
    stream.advance(); // 'case'
    auto value = parse_constant(stream);
    stream.expect(Token_Type::COLON, "':'");
    auto body = util::AST::array();
    while (!stream.check(Token_Type::KEYWORD_CASE) &&
           !stream.check(Token_Type::RBRACE)) {
        body.append(parse_statement(stream, true));
    }
    return make_node("statement", json_string("case"), value, body);
}

/**
 * @brief Parse "goto" NAME ";"
 */
Node parse_goto_statement(Token_Stream& stream)
{
    stream.advance(); // 'goto'
    auto name = std::string(
        stream.expect(Token_Type::IDENTIFIER, "an identifier").lexeme);
    stream.expect(Token_Type::SEMICOLON, "';'");
    auto left = util::AST::array();
    left.append(json_string(name));
    return make_node("statement", json_string("goto"), left, std::nullopt);
}

/**
 * @brief Parse "if" "(" rvalue ")" statement ["else" statement]
 */
Node parse_if_statement(Token_Stream& stream)
{
    stream.advance(); // 'if'
    stream.expect(Token_Type::LPAREN, "'('");
    auto condition = parse_rvalue(stream);
    stream.expect(Token_Type::RPAREN, "')'");
    auto branches = util::AST::array();
    branches.append(parse_statement(stream, true));
    if (stream.match(Token_Type::KEYWORD_ELSE)) {
        branches.append(parse_statement(stream, true));
    } else {
        branches.append(Node{});
    }
    return make_node("statement", json_string("if"), condition, branches);
}

/**
 * @brief Parse "return" ["(" rvalue ")"] ";"
 */
Node parse_return_statement(Token_Stream& stream)
{
    stream.advance(); // 'return'
    auto left = util::AST::array();
    if (stream.match(Token_Type::LPAREN)) {
        left.append(parse_rvalue(stream));
        stream.expect(Token_Type::RPAREN, "')'");
    } else {
        left.append(Node{});
    }
    stream.expect(Token_Type::SEMICOLON, "';'");
    return make_node("statement", json_string("return"), left, std::nullopt);
}

/**
 * @brief Parse one ";" or "rvalue ;"
 */
Node parse_expression(Token_Stream& stream)
{
    auto items = util::AST::array();
    if (!stream.match(Token_Type::SEMICOLON)) {
        items.append(parse_rvalue(stream));
        stream.expect(Token_Type::SEMICOLON, "';'");
    }
    return items;
}

/**
 * @brief Parse an expression statement
 */
Node parse_rvalue_statement(Token_Stream& stream)
{
    auto left = util::AST::array();
    left.append(parse_expression(stream));
    return make_node("statement", json_string("rvalue"), left, std::nullopt);
}

/**
 * @brief Parse "while" "(" rvalue ")" statement
 */
Node parse_while_statement(Token_Stream& stream)
{
    stream.advance(); // 'while'
    stream.expect(Token_Type::LPAREN, "'('");
    auto condition = parse_rvalue(stream);
    stream.expect(Token_Type::RPAREN, "')'");
    auto body = util::AST::array();
    body.append(parse_statement(stream, true));
    return make_node("statement", json_string("while"), condition, body);
}

/**
 * @brief Parse "switch" "(" rvalue ")" "{" case_statement* "}"
 */
Node parse_switch_statement(Token_Stream& stream)
{
    stream.advance(); // 'switch'
    stream.expect(Token_Type::LPAREN, "'('");
    auto condition = parse_rvalue(stream);
    stream.expect(Token_Type::RPAREN, "')'");
    stream.expect(Token_Type::LBRACE, "'{'");
    auto cases = util::AST::array();
    while (stream.check(Token_Type::KEYWORD_CASE)) {
        cases.append(parse_case_statement(stream));
    }
    stream.expect(Token_Type::RBRACE, "'}'");
    return make_node("statement", json_string("switch"), condition, cases);
}

/**
 * @brief Parse "break" ";"
 */
Node parse_break_statement(Token_Stream& stream)
{
    stream.advance(); // 'break'
    stream.expect(Token_Type::SEMICOLON, "';'");
    return make_node("statement", json_string("break"));
}
} // namespace credence::language::parser
