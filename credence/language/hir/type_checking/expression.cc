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

#include <credence/language/hir/type_checking/type_checking.h>

#include <credence/error.h>              // for throw_compiletime_error
#include <credence/language/hir/hir.h>   // for Data_Kind, data_kind_to_string
#include <credence/language/literal.h>   // for Literal, literal_to_string
#include <credence/language/operators.h> // for Operator, operator_to_string
#include <credence/library.h>            // for get_library_function
#include <credence/types.h>              // for from_lvalue_offset
#include <credence/util.h>               // for contains, overload, str_trim_ws
#include <fmt/format.h>                  // for format
#include <variant>                       // for get, holds_alternative, visit
#include <vector>                        // for vector

namespace credence::language::hir::type_checking {

using type::Operator;

/**
 * @brief Get the innermost expression of an HIR pointer chain
 */
Data_Kind::Kind const& unwrap(Data_Kind::Kind const& expression)
{
    if (std::holds_alternative<Data_Kind::Pointer>(expression))
        return unwrap(std::get<Data_Kind::Pointer>(expression)->value);
    return expression;
}

/**
 * @brief Get an expression's human-readable symbol for error messages
 */
RValue get_symbol_from_expression(Data_Kind::Kind const& expression)
{
    auto const& kind = unwrap(expression);
    if (std::holds_alternative<Data_Kind::LValue>(kind))
        return std::get<Data_Kind::LValue>(kind).first;
    if (std::holds_alternative<literal::Literal>(kind))
        return credence::type::get_value_from_typed_rvalue(
            credence::type::get_typed_rvalue_from_string(
                data_kind_to_string(kind, false)));
    if (std::holds_alternative<Data_Kind::Unary>(kind)) {
        auto const& [op, operand] = std::get<Data_Kind::Unary>(kind);
        return fmt::format("{}{}",
            util::str_trim_ws(type::operator_to_string(op)),
            get_symbol_from_expression(operand->value));
    }
    return data_kind_to_string(kind, false);
}

/**
 * @brief Get a literal's value, a pointer for a string literal
 */
Value get_value_from_literal(literal::Literal const& literal)
{
    auto const& type = literal.second.first;
    if (type == "string")
        return Value{ Storage::POINTER, type };
    auto constant = credence::type::get_value_from_typed_rvalue(
        credence::type::get_typed_rvalue_from_string(
            literal::literal_to_string(literal)));
    return Value{ Storage::SCALAR, type, {}, constant };
}

/**
 * @brief Type check an HIR expression and get its storage and type
 */
Value type_check_expression(Context& context, Data_Kind::Kind const& expression)
{
    Value value{};
    // clang-format off
    std::visit(
        util::overload{
            [&](std::monostate) {},
            [&](Data_Kind::Pointer const& pointer) {
                value = type_check_expression(context, pointer->value);
            },
            [&](literal::Array const&) {
                value = Value{ Storage::SCALAR, "word" };
            },
            [&](literal::Literal const& literal) {
                value = get_value_from_literal(literal);
            },
            [&](Data_Kind::Symbol const& assignment) {
                value = type_check_assignment_expression(context, assignment);
            },
            [&](Data_Kind::Unary const& unary) {
                value = type_check_unary_expression(context, unary);
            },
            [&](Data_Kind::Relation const& relation) {
                value = type_check_relation_expression(context, relation);
            },
            [&](Data_Kind::Function const& function) {
                value = type_check_function_expression(context, function);
            },
            [&](Data_Kind::LValue const& lvalue) {
                value = type_check_lvalue(context, lvalue.first);
            } },
        expression);
    // clang-format on
    return value;
}

/**
 * @brief Type check a return value against the function's previous returns
 *
 *  Examples:
 *
 *    if (x) return(1);
 *    return(2);          // allowed
 *    return(2.5);        // not allowed, int and double
 */
void type_check_return_expression(Context& context,
    Data_Kind::Kind const& expression)
{
    auto value = type_check_expression(context, expression);
    Type type = value.storage == Storage::POINTER ? "word" : value.type;
    if (context.frame.ret.has_value() and
        not is_compatible(*context.frame.ret, type))
        type_error(context,
            fmt::format("invalid return statement, right-hand-side '{}' with "
                        "type '{}' is not the same type as a previous return "
                        "({})",
                get_symbol_from_expression(expression),
                type,
                *context.frame.ret),
            context.frame.symbol);
    if (!context.frame.ret.has_value() or *context.frame.ret == "null" or
        *context.frame.ret == "word")
        context.frame.ret = type;
}

/**
 * @brief Type check a local, parameter, vector, or vector offset lvalue
 */
Value type_check_lvalue(Context& context, LValue const& lvalue)
{
    if (lvalue.starts_with('*')) {
        auto pointer = lvalue.substr(1);
        return type_check_dereference(
            context, type_check_lvalue(context, pointer), pointer);
    }
    if (is_union_member(lvalue))
        return type_check_union_member(context, lvalue);
    if (context.frame.unions.contains(lvalue))
        type_error(context,
            fmt::format("invalid use of union '{}', a tag of a union "
                        "is accessed with '{}.<tag>'",
                lvalue,
                lvalue),
            lvalue);
    if (context.unions.contains(lvalue))
        type_error(context,
            fmt::format("invalid use of union definition '{}', a tag "
                        "of a union is accessed with '{}.<tag>'",
                lvalue,
                lvalue),
            lvalue);
    if (util::contains(lvalue, "["))
        return type_check_vector_offset(context, lvalue);
    if (context.frame.locals.contains(lvalue))
        return context.frame.locals.at(lvalue);
    if (auto* vector = get_vector(context, lvalue)) {
        if (vector->data.contains("0"))
            return vector->data.at("0");
        return Value{ Storage::POINTER, "word" };
    }
    return Value{ Storage::SCALAR, "word" };
}

/**
 * @brief Type check a binary or ternary relation, a word
 */
Value type_check_relation_expression(Context& context,
    Data_Kind::Relation const& relation)
{
    if (relation.first == Operator::R_IS)
        return type_check_is_expression(context, relation);
    for (auto const& block : relation.second)
        type_check_expression(context, block->value);
    return Value{ Storage::SCALAR, "word" };
}

/**
 * @brief Type check a function call against its callee's parameters, a word
 *
 * A vector is a pointer, and a "word" or "null" argument agrees with either
 * parameter
 *
 *  Examples:
 *
 *    show(*s) { printf("%s", s); }
 *    print(n) { printf("%d", n); }
 *
 *    show("hi");          // allowed
 *    show(argv[1]);       // allowed
 *    print("hi");         // not allowed, n is not a pointer
 *    show(5);             // not allowed, s is a pointer
 */
Value type_check_function_expression(Context& context,
    Data_Kind::Function const& function)
{
    auto const& [callee, arguments] = function;
    auto parameters = context.parameters.find(callee.first);
    std::vector<Value> values{};
    for (std::size_t index = 0; index < arguments.size(); index++) {
        auto value = type_check_expression(context, arguments[index]->value);
        values.push_back(value);
        if (parameters == context.parameters.end() or
            index >= parameters->second.size())
            continue;
        auto const& [parameter, storage] = parameters->second[index];
        auto symbol = get_symbol_from_expression(arguments[index]->value);
        auto is_vector =
            !util::contains(symbol, "[") and get_vector(context, symbol);
        auto pointer = value.storage == Storage::POINTER or is_vector;
        auto scalar =
            !pointer and value.type != "word" and value.type != "null";
        if (pointer and storage == Storage::SCALAR)
            type_error(context,
                fmt::format("invalid argument '{}', parameter '{}' of '{}' "
                            "is not a pointer",
                    symbol,
                    parameter,
                    callee.first),
                symbol);
        if (scalar and storage == Storage::POINTER)
            type_error(context,
                fmt::format("invalid argument '{}', parameter '{}' of '{}' "
                            "is a pointer",
                    symbol,
                    parameter,
                    callee.first),
                symbol);
    }
    auto library = get_library_function(callee.first);
    if (parameters == context.parameters.end() and library.has_value())
        type_check_library_function_expression(
            context, function, values, *library);
    return Value{ Storage::SCALAR, "word" };
}

/**
 * @brief Type check an assignment expression
 */
Value type_check_assignment_expression(Context& context,
    Data_Kind::Symbol const& assignment)
{
    auto const& [lvalue, expression] = assignment;
    auto symbol = get_symbol_from_expression(expression->value);
    auto rvalue = type_check_expression(context, expression->value);
    assign(context, lvalue.first, rvalue, symbol);
    return rvalue;
}

/**
 * @brief Raise a type check error in the current stack frame
 */
void type_error(Context const& context,
    std::string_view message,
    std::string_view symbol,
    std::source_location const& location)
{
    throw_compiletime_error(message,
        symbol,
        location,
        "symbol",
        context.frame.symbol,
        context.hoisted_symbols);
}

} // namespace credence::language::hir::type_checking
