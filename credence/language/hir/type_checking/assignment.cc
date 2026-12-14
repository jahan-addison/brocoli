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

#include <credence/util.h> // for contains
#include <fmt/format.h>    // for format

namespace credence::language::hir::type_checking {

/**
 * @brief Assign a value to a local, parameter, dereference, vector element, or
 * union tag
 */
void assign(Context& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol)
{
    if (lvalue.starts_with('*')) {
        assign_to_dereference(context, lvalue.substr(1), rvalue, symbol);
        return;
    }
    if (is_union_member(lvalue)) {
        assign_to_union_member(context, lvalue, rvalue, symbol);
        return;
    }
    if (context.frame.unions.contains(lvalue))
        type_error(context,
            fmt::format("invalid assignment, union '{}' is assigned "
                        "through a tag, '{}.<tag>'",
                lvalue,
                lvalue),
            symbol);
    if (util::contains(lvalue, "[")) {
        assign_to_vector(context, lvalue, rvalue, symbol);
        return;
    }
    if (context.frame.locals.contains(lvalue)) {
        if (context.frame.locals.at(lvalue).storage == Storage::POINTER)
            assign_to_pointer(context, lvalue, rvalue, symbol);
        else
            assign_to_scalar(context, lvalue, rvalue, symbol);
        return;
    }
    if (get_vector(context, lvalue) != nullptr)
        assign_to_vector(context, fmt::format("{}[0]", lvalue), rvalue, symbol);
}

/**
 * @brief Type check an assignment to a scalar local or parameter
 *
 *  Examples:
 *
 *    auto x, y, *p;
 *    x = 5;            // allowed
 *    y = x;            // allowed
 *    y = x + 1;        // allowed, a word
 *    x = 2.5;          // not allowed, int and double
 *    x = p;            // not allowed, x is not a pointer
 *    x = "hello";      // not allowed, x is not a pointer
 */
void assign_to_scalar(Context& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol)
{
    auto& object = context.frame.locals.at(lvalue);
    if (rvalue.storage == Storage::POINTER)
        type_error(context,
            fmt::format("invalid pointer assignment, left-hand-side "
                        "'{}' is not a pointer",
                lvalue),
            symbol);
    if (!is_compatible(object.type, rvalue.type))
        type_error(context,
            fmt::format("invalid assignment, right-hand-side '{}' with "
                        "type '{}' is not the same type ({})",
                symbol,
                rvalue.type,
                object.type),
            lvalue);
    if (rvalue.type != "null")
        object.type = rvalue.type;
    object.constant = rvalue.constant;
}

/**
 * @brief Type check an assignment to a pointer local or parameter
 *
 * Once a pointer points to a type, it may only point to that type
 *
 *  Examples:
 *
 *    auto *p, *q, x, d;
 *    x = 5;
 *    d = 2.5;
 *    p = &x;           // allowed
 *    q = p;            // allowed
 *    p = p + 1;        // allowed, a word
 *    p = &d;           // not allowed, a pointer to int and double
 *    p = x;            // not allowed, x is not a pointer
 */
void assign_to_pointer(Context& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol)
{
    auto& object = context.frame.locals.at(lvalue);
    if (rvalue.storage == Storage::POINTER) {
        auto type = get_pointer_type(context, object);
        if (!is_compatible(type, get_pointer_type(context, rvalue)))
            type_error(context,
                fmt::format("invalid pointer assignment, left-hand-side "
                            "'{}' is a pointer to '{}', and '{}' is a "
                            "pointer to '{}'",
                    lvalue,
                    type,
                    symbol,
                    get_pointer_type(context, rvalue)),
                lvalue);
        object = rvalue;
        return;
    }
    if (rvalue.type == "word" or rvalue.type == "string") {
        object = Value{ Storage::POINTER, rvalue.type };
        return;
    }
    type_error(context,
        fmt::format("invalid pointer assignment, right-hand-side '{}' "
                    "is not a pointer",
            symbol),
        lvalue);
}

/**
 * @brief Type check an assignment through a dereferenced pointer
 *
 * The right-hand-side must be the type the pointer points to, and the first
 * assignment through an uninitialized pointer sets that type
 *
 *  Examples:
 *
 *    auto *p, *q, x;
 *    x = 5;
 *    p = &x;
 *    *p = 10;          // allowed, assigns to x
 *    *p = 2.5;         // not allowed, int and double
 *    *q = 5;           // allowed, q is now a pointer to int
 *    *q = 2.5;         // not allowed, int and double
 *    *q = p;           // not allowed, the right-hand-side is a pointer
 */
void assign_to_dereference(Context& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol)
{
    if (!context.frame.locals.contains(lvalue) or
        context.frame.locals.at(lvalue).storage != Storage::POINTER)
        type_error(context,
            fmt::format("invalid pointer dereference assignment, "
                        "left-hand-side '{}' is not a pointer",
                lvalue),
            symbol);
    auto& object = context.frame.locals.at(lvalue);
    if (object.address.has_value()) {
        assign(context, *object.address, rvalue, symbol);
        return;
    }
    if (rvalue.storage == Storage::POINTER and object.type != "word")
        type_error(context,
            fmt::format("invalid pointer dereference assignment, "
                        "right-hand-side '{}' is a pointer",
                symbol),
            lvalue);
    if (!is_compatible(object.type, rvalue.type))
        type_error(context,
            fmt::format("invalid dereference assignment, '*{}' with "
                        "type '{}' is not the same type ({})",
                lvalue,
                object.type,
                rvalue.type),
            symbol);
    if (object.type == "null")
        object.type = rvalue.type;
}

/**
 * @brief Get the type a pointer points to
 */
Type get_pointer_type(Context const& context, Value const& value)
{
    if (!value.address.has_value() or
        not context.frame.locals.contains(*value.address))
        return value.type;
    auto const& object = context.frame.locals.at(*value.address);
    return object.storage == Storage::POINTER ? Type{ "word" } : object.type;
}

} // namespace credence::language::hir::type_checking
