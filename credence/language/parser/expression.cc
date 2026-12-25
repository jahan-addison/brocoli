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

#include <cctype>                    // for isspace
#include <credence/language/lexer.h> // for Token_Type
#include <credence/util.h>           // for AST
#include <easyjson.h>                // for JSON
#include <fmt/format.h>              // for format
#include <matchit.h>                 // for match, pattern, or_
#include <string>                    // for string, stod, stol

namespace credence::language::parser {

namespace m = matchit;

/**
 * @brief Check if the current token is a flat "binary" operator
 */
bool at_binary_operator(Token_Stream const& stream)
{
    return m::match(stream.current().type)(
        m::pattern | m::or_(Token_Type::OR_OR,
                         Token_Type::AND_AND,
                         Token_Type::AMP,
                         Token_Type::PIPE,
                         Token_Type::EQ,
                         Token_Type::NEQ,
                         Token_Type::LT,
                         Token_Type::LE,
                         Token_Type::GT,
                         Token_Type::GE,
                         Token_Type::CARET,
                         Token_Type::SHL,
                         Token_Type::SHR,
                         Token_Type::MINUS,
                         Token_Type::PLUS,
                         Token_Type::PERCENT,
                         Token_Type::STAR,
                         Token_Type::SLASH) = [] { return true; },
        m::pattern | m::_ = [] { return false; });
}

/**
 * @brief Parse an rvalue
 *
 * An rvalue is right-associative, with no precedence: an operand, then an
 * '=', '?', or binary operator with the rest of the rvalue as its
 * right-hand-side.
 *
 * Shunting_Yard in precedence.h orders the precedence.
 */
Node parse_rvalue(Token_Stream& stream)
{
    auto left = parse_rvalue_primary(stream);

    // an '=' after an operand that isn't an lvalue belongs to the enclosing
    // rvalue, `(p + q)` in `*(p + q) = 1`
    if (stream.check(Token_Type::ASSIGN) && is_lvalue_node(left)) {
        stream.advance();
        auto right = parse_rvalue(stream);
        return make_node(
            "assignment_expression", operator_root("="), left, right);
    }

    if (stream.check(Token_Type::QUESTION)) {
        stream.advance();
        auto then_node = parse_rvalue(stream);
        stream.expect(Token_Type::COLON, "':'");
        auto else_node = parse_rvalue(stream);
        return make_node("ternary_expression", left, then_node, else_node);
    }

    if (stream.check(Token_Type::KEYWORD_IS)) {
        stream.advance();
        auto is_node = make_node("is_expression",
            operator_root("is"),
            left,
            parse_union_tag(stream));
        if (!at_binary_operator(stream))
            return is_node;
        auto op = std::string(stream.current().lexeme);
        stream.advance();
        auto right = parse_rvalue(stream);
        return make_node(
            "relation_expression", operator_root(op), is_node, right);
    }

    if (at_binary_operator(stream)) {
        auto op = std::string(stream.current().lexeme);
        stream.advance();
        auto right = parse_rvalue(stream);
        return make_node("relation_expression", operator_root(op), left, right);
    }

    return left;
}

/**
 * @brief Parse an `is` expression's tag, NAME
 *
 *  Example:
 *
 *    data_t.list2
 *
 *  Becomes:
 *
 *    { node: union_tag, root: data_t.list2 }
 */
Node parse_union_tag(Token_Stream& stream)
{
    auto name = std::string(
        stream.expect(Token_Type::IDENTIFIER, "a union tag").lexeme);
    return make_node("union_tag", json_string(name));
}

/**
 * @brief Parse the '&' / unary_modifier prefixed forms, else fall through
 */
Node parse_rvalue_primary(Token_Stream& stream)
{
    return m::match(stream.current().type)(
        m::pattern | Token_Type::AMP =
            [&] {
                stream.advance();
                auto operand = parse_lvalue(stream);
                return make_node(
                    "address_of_expression", operator_root("&"), operand);
            },
        m::pattern | m::or_(Token_Type::MINUS,
                         Token_Type::PLUS,
                         Token_Type::BANG,
                         Token_Type::TILDE) =
            [&] {
                auto op = std::string(stream.current().lexeme);
                stream.advance();
                auto operand = parse_unary_operand(stream);
                return make_node(
                    "unary_expression", operator_root(op), operand);
            },
        m::pattern | m::_ = [&] { return parse_unary_operand(stream); });
}

/**
 * @brief Parse a unary operand
 *
 * A unary operand is an increment or decrement, a constant, a parenthesized
 * expression, a call, or an lvalue, so `- -x` and `-&x` are not allowed
 */
Node parse_unary_operand(Token_Stream& stream)
{
    return m::match(stream.current().type)(
        m::pattern | m::or_(Token_Type::INC, Token_Type::DEC) =
            [&] {
                auto op = std::string(stream.current().lexeme);
                stream.advance();
                auto operand = parse_lvalue(stream);
                return make_node(
                    "pre_inc_dec_expression", operator_root(op), operand);
            },
        m::pattern | Token_Type::LPAREN =
            [&] {
                stream.advance();
                auto inner = parse_rvalue(stream);
                stream.expect(Token_Type::RPAREN, "')'");
                return make_node("evaluated_expression", inner);
            },
        m::pattern | m::or_(Token_Type::INTEGER,
                         Token_Type::FLOAT,
                         Token_Type::CHAR_LITERAL,
                         Token_Type::STRING_LITERAL,
                         Token_Type::BOOL_LITERAL) =
            [&] { return parse_constant(stream); },
        m::pattern | m::or_(Token_Type::IDENTIFIER, Token_Type::STAR) =
            [&] {
                auto lvalue_node = parse_lvalue(stream);
                if (stream.match(Token_Type::LPAREN)) {
                    auto args = parse_call_arguments_or_parameters(stream);
                    stream.expect(Token_Type::RPAREN, "')'");
                    return make_node("function_expression",
                        lvalue_node["root"],
                        lvalue_node,
                        args);
                }
                if (stream.check(Token_Type::INC) ||
                    stream.check(Token_Type::DEC)) {
                    auto op = std::string(stream.current().lexeme);
                    stream.advance();
                    return make_node("post_inc_dec_expression",
                        operator_root(op),
                        std::nullopt,
                        lvalue_node);
                }
                return lvalue_node;
            },
        m::pattern | m::_ =
            [&] {
                stream.error(fmt::format("expected an expression, found '{}'",
                    stream.current().lexeme));
                return Node{};
            });
}

/**
 * @brief Parse "*" rvalue | NAME, with any number of trailing "[" rvalue "]"
 */
Node parse_lvalue(Token_Stream& stream)
{
    Node node;
    if (stream.check(Token_Type::STAR)) {
        stream.advance();
        auto operand = parse_rvalue(stream);
        node = make_node("indirect_lvalue", operator_root("*"), operand);
    } else {
        auto name = std::string(
            stream.expect(Token_Type::IDENTIFIER, "an lvalue").lexeme);
        node = make_node("lvalue", json_string(name));
    }
    while (stream.check(Token_Type::LBRACKET)) {
        stream.advance();
        auto index = parse_rvalue(stream);
        stream.expect(Token_Type::RBRACKET, "']'");
        auto base_name = node["root"];
        node = make_node("vector_lvalue", base_name, index);
    }
    return node;
}

/**
 * @brief Parse a numeric, char, string, or boolean constant
 */
Node parse_constant(Token_Stream& stream)
{
    return m::match(stream.current().type)(
        m::pattern | Token_Type::FLOAT =
            [&] {
                auto text = stream.current().lexeme;
                stream.advance();
                auto value =
                    std::stod(std::string(text.substr(0, text.size() - 1)));
                return make_node("float_literal", json_float(value));
            },
        m::pattern | Token_Type::INTEGER =
            [&] {
                auto text = std::string(stream.current().lexeme);
                stream.advance();
                if (stream.check(Token_Type::DOT) &&
                    stream.check_ahead(1, Token_Type::INTEGER)) {
                    stream.advance(); // '.'
                    auto frac = std::string(stream.current().lexeme);
                    stream.advance();
                    auto value = std::stod(text + "." + frac);
                    return make_node("double_literal", json_float(value));
                }
                return make_node("integer_literal", json_int(std::stol(text)));
            },
        m::pattern | Token_Type::CHAR_LITERAL =
            [&] {
                auto text = stream.current().lexeme;
                stream.advance();
                auto inner = text.substr(1, text.size() - 2);
                // a whitespace character, `' '`, keeps its quotes
                if (inner.size() == 1 &&
                    std::isspace(static_cast<unsigned char>(inner[0])))
                    return make_node(
                        "constant_literal", json_string(std::string(text)));
                return make_node(
                    "constant_literal", json_string(std::string(inner)));
            },
        m::pattern | Token_Type::STRING_LITERAL =
            [&] {
                auto text = std::string(stream.current().lexeme);
                stream.advance();
                return make_node("string_literal", json_string(text));
            },
        m::pattern | Token_Type::BOOL_LITERAL =
            [&] {
                auto text = std::string(stream.current().lexeme);
                stream.advance();
                return make_node("bool_literal", json_string(text));
            },
        m::pattern | m::_ =
            [&] {
                stream.error(fmt::format("expected a constant, found '{}'",
                    stream.current().lexeme));
                return Node{};
            });
}

/**
 * @brief Parse a parenthesized rvalue list, shared by calls and definitions
 */
Node parse_call_arguments_or_parameters(Token_Stream& stream)
{
    auto items = util::AST::array();
    if (stream.check(Token_Type::RPAREN)) {
        // an empty list is a null, not an empty array
        items.append(Node{});
        return items;
    }
    items.append(parse_rvalue(stream));
    while (stream.match(Token_Type::COMMA)) {
        items.append(parse_rvalue(stream));
    }
    return items;
}
} // namespace credence::language::parser
