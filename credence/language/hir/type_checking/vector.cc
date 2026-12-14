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

#include <credence/types.h> // for from_decay_offset, from_lvalue_offset
#include <credence/util.h>  // for is_numeric
#include <fmt/format.h>     // for format
#include <optional>         // for optional
#include <string>           // for stoul

namespace credence::language::hir::type_checking {

/**
 * @brief Type check a vector element at its offset
 *
 *  * A string element and an `argv` element are pointers to a string
 *
 *  * An offset not known at compile time is the first element's type
 *
 *  * An element that was never assigned is an error
 *
 *  Examples:
 *
 *    mess [2] "too bad", "tough luck";
 *    main(argc, argv) { auto *s; s = mess[1]; s = argv[1]; }    // allowed
 *    main(argc, argv) { auto x; x = mess[1]; }                  // not allowed
 */
Value type_check_vector_offset(Context& context, LValue const& lvalue)
{
    if (context.frame.symbol == "main" and
        context.frame.parameters.contains("argv") and
        credence::type::from_lvalue_offset(lvalue) == "argv")
        return Value{ Storage::POINTER, "string" };
    auto* vector = get_vector_at_offset(context, lvalue);
    if (vector == nullptr)
        return Value{ Storage::SCALAR, "word" };
    auto offset = get_constant_offset(context, lvalue);
    auto element = [](Value const& value) {
        if (value.type == "string")
            return Value{ Storage::POINTER, value.type };
        return value;
    };
    if (vector->data.contains(offset))
        return element(vector->data.at(offset));
    if (vector->unknown_offset.has_value())
        return element(*vector->unknown_offset);
    if (!util::is_numeric(offset) and not vector->data.empty())
        return element(vector->data.begin()->second);
    type_error(context,
        fmt::format(
            "invalid vector access, element at '{}' does not exist", offset),
        lvalue);
    return Value{};
}

/**
 * @brief Type check an assignment to a vector element
 *
 *  Examples:
 *
 *    extrn numbers, strings;
 *    numbers[0] = 5;           // allowed
 *    strings[1] = "hi";        // allowed
 *    strings[1] = numbers[2];  // not allowed, string and int
 *    numbers[5] = 5;           // not allowed, numbers has 3 elements
 */
void assign_to_vector(Context& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol)
{
    auto* vector = get_vector_at_offset(context, lvalue);
    if (vector == nullptr)
        return;
    auto offset = credence::type::from_decay_offset(lvalue);
    Type type = rvalue.type;
    if (rvalue.storage == Storage::POINTER and rvalue.type != "string")
        type = "word";
    std::optional<Value> element{};
    if (vector->data.contains(offset))
        element = vector->data.at(offset);
    else if (vector->unknown_offset.has_value())
        element = vector->unknown_offset;
    else if (!util::is_numeric(offset) and not vector->data.empty())
        element = vector->data.begin()->second;
    if (element.has_value() and not is_compatible(element->type, type))
        type_error(context,
            fmt::format("invalid vector assignment, left-hand-side "
                        "'{}' with type '{}' is not the same type ({})",
                lvalue,
                element->type,
                type),
            symbol);
    if (type == "null")
        return;
    // an offset not known at compile time, such as `v[i]`
    if (util::is_numeric(offset))
        vector->data[offset] =
            Value{ Storage::SCALAR, type, {}, rvalue.constant };
    else
        vector->unknown_offset = Value{ Storage::SCALAR, type };
}

/**
 * @brief Check the boundary of a vector offset and get its vector, or nullptr
 * for a pointer or parameter, since neither has a size at compile time
 */
Vector* get_vector_at_offset(Context& context, LValue const& lvalue)
{
    auto label = credence::type::from_lvalue_offset(lvalue);
    auto offset = credence::type::from_decay_offset(lvalue);
    auto* vector = get_vector(context, label);
    if (vector == nullptr) {
        if (is_parameter_or_pointer(context, label))
            return nullptr;
        type_error(context,
            fmt::format("invalid vector access, vector identifier "
                        "'{}' does not exist",
                label),
            lvalue);
    }
    if (util::is_numeric(offset)) {
        auto index = std::stoul(offset);
        if (index > k_max_vector_size)
            type_error(context,
                fmt::format("invalid vector offset, integer offset "
                            "'{}' is a buffer-overflow",
                    index),
                lvalue);
        if (index >= vector->size)
            type_error(context,
                fmt::format("invalid out-of-range vector access '{}' "
                            "at index '{}'",
                    label,
                    index),
                lvalue);
    } else if (!context.frame.locals.contains(offset))
        type_error(
            context, fmt::format("invalid vector offset '{}'", offset), lvalue);
    auto constant = get_constant_offset(context, lvalue);
    if (constant != offset and util::is_numeric(constant) and
        std::stoul(constant) >= vector->size)
        type_error(context,
            fmt::format("invalid out-of-range vector access '{}' at "
                        "index '{}', the value of '{}'",
                label,
                constant,
                offset),
            lvalue);
    return vector;
}

/**
 * @brief Get a vector lvalue's offset, or its scalar offset's constant
 *
 *  Examples:
 *
 *    x = 2;
 *    v[x];           // 2
 *    v[i];           // i, not known at compile time
 */
RValue get_constant_offset(Context const& context, LValue const& lvalue)
{
    auto offset = credence::type::from_decay_offset(lvalue);
    if (!context.frame.locals.contains(offset))
        return offset;
    auto const& constant = context.frame.locals.at(offset).constant;
    return constant.has_value() ? *constant : offset;
}

/**
 * @brief Get a vector in the stack frame or the global vectors
 */
Vector* get_vector(Context& context, LValue const& label)
{
    if (context.frame.locals.contains(label))
        return nullptr;
    if (context.frame.vectors.contains(label))
        return &context.frame.vectors.at(label);
    if (context.globals.contains(label))
        return &context.globals.at(label);
    return nullptr;
}

/**
 * @brief Check if a label is a parameter or a pointer in the stack frame
 */
bool is_parameter_or_pointer(Context const& context, LValue const& label)
{
    return context.frame.parameters.contains(label) or
           (context.frame.locals.contains(label) and
               context.frame.locals.at(label).storage == Storage::POINTER);
}

} // namespace credence::language::hir::type_checking
