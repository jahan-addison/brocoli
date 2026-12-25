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

#include <credence/language/lexer.h> // for Lexer, Token_Type
#include <fmt/format.h>              // for format
#include <string>                    // for string
#include <utility>                   // for move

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

/**
 * @brief Tokenize a source program, and check the size of each identifier
 */
Token_Stream::Token_Stream(std::string source)
    : lexer_(std::move(source))
{
    tokens_ = lexer_.tokenize();
    for (std::size_t index = 0; index < tokens_.size(); index++) {
        if (tokens_[index].type != Token_Type::LONG_IDENTIFIER)
            continue;
        position_ = index;
        error(fmt::format("identifier '{}' is longer than {} characters",
            tokens_[index].lexeme,
            k_identifier_max_length));
    }
}

/**
 * @brief Parse a source program
 */
Node parse(std::string source)
{
    Token_Stream stream{ std::move(source) };
    return parse_program(stream);
}

} // namespace credence::language::parser
