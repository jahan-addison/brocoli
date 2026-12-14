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

#include <credence/language/hir/hir.h>   // for Data_Kind
#include <credence/language/operators.h> // for Operator
#include <credence/util.h>               // for contains
#include <fmt/format.h>                  // for format
#include <variant>                       // for holds_alternative

namespace credence::language::hir::type_checking {

using type::Operator;

/**
 * @brief Type check a unary expression
 */
Value type_check_unary_expression(Context& context,
    Data_Kind::Unary const& unary)
{
    auto const& [op, operand] = unary;
    switch (op) {
        case Operator::U_ADDR_OF:
            return type_check_address_of_expression(context, operand->value);
        case Operator::U_INDIRECTION:
            return type_check_dereference_expression(context, operand->value);
        case Operator::PRE_INC:
        case Operator::POST_INC:
        case Operator::PRE_DEC:
        case Operator::POST_DEC:
            return type_check_increment_expression(context, operand->value);
        default:
            break;
    }
    auto value = type_check_expression(context, operand->value);
    if (value.storage == Storage::POINTER)
        return Value{ Storage::SCALAR, "word" };
    return Value{ Storage::SCALAR, value.type };
}

/**
 * @brief Type check an address-of expression
 *
 *  Examples:
 *
 *    p = &x;          // allowed
 *    p = &array[2];   // allowed
 *    p = &strings[1]; // not allowed, a pointer to a string pointer
 */
Value type_check_address_of_expression(Context& context,
    Data_Kind::Kind const& operand)
{
    auto const& kind = unwrap(operand);
    auto symbol = get_symbol_from_expression(operand);
    if (!std::holds_alternative<Data_Kind::LValue>(kind))
        type_error(context,
            "invalid address-of expression, the operand is not an "
            "lvalue",
            symbol);
    auto value = type_check_lvalue(context, symbol);
    if (util::contains(symbol, "[") and value.type == "string")
        type_error(context,
            fmt::format("invalid address-of expression, '&{}' is a "
                        "pointer to a string pointer, which is not "
                        "allowed",
                symbol),
            symbol);
    return Value{ Storage::POINTER, value.type, symbol };
}

/**
 * @brief Type check a dereference expression
 *
 *  * The operand must be a pointer
 *
 *  * The pointer must be initialized, and point to an initialized object
 */
Value type_check_dereference_expression(Context& context,
    Data_Kind::Kind const& operand)
{
    return type_check_dereference(context,
        type_check_expression(context, operand),
        get_symbol_from_expression(operand));
}

/**
 * @brief Type check a dereferenced pointer value
 */
Value type_check_dereference(Context& context,
    Value const& value,
    RValue const& symbol)
{
    if (value.storage != Storage::POINTER)
        type_error(context,
            fmt::format(
                "invalid pointer dereference, '{}' is not a pointer", symbol),
            symbol);
    if (value.address.has_value()) {
        auto object = type_check_lvalue(context, *value.address);
        if (object.storage == Storage::SCALAR and object.type == "null")
            type_error(context,
                fmt::format("invalid pointer dereference, '{}' points "
                            "to an uninitialized object",
                    symbol),
                symbol);
        return object;
    }
    if (value.type == "null")
        type_error(context,
            fmt::format("invalid pointer dereference, '{}' is an "
                        "uninitialized pointer",
                symbol),
            symbol);
    if (value.type == "string")
        return Value{ Storage::SCALAR, "char" };
    return Value{ Storage::SCALAR, value.type };
}

/**
 * @brief Type check an increment or decrement expression
 *
 *  Examples:
 *
 *    auto x, y, *p;
 *    x = 5;
 *    x++;            // allowed
 *    y = x + 1;
 *    y++;            // allowed, a word
 *    p = &x;
 *    p++;            // allowed, pointer arithmetic
 *    auto z;
 *    z++;            // not allowed, z has no type
 */
Value type_check_increment_expression(Context& context,
    Data_Kind::Kind const& operand)
{
    auto value = type_check_expression(context, operand);
    auto symbol = get_symbol_from_expression(operand);
    if (value.storage == Storage::POINTER)
        return value;
    if (!is_numeric(value.type))
        type_error(context,
            fmt::format("invalid numeric unary expression, '{}' with "
                        "type '{}' is not a numeric type",
                symbol,
                value.type),
            symbol);
    return value;
}

} // namespace credence::language::hir::type_checking
