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

#include <credence/error.h>              // for credence_assert_equal
#include <credence/language/hir/hir.h>   // for Data_Kind
#include <credence/language/operators.h> // for Operator
#include <credence/types.h> // for from_decay_offset, from_lvalue_offset
#include <credence/util.h>  // for contains, is_numeric
#include <fmt/format.h>     // for format
#include <string>           // for stoul
#include <variant>          // for holds_alternative

namespace credence::language::hir::type_checking {

using type::Operator;

/**
 * @brief Type check a union variable's tag
 *
 * A tuple tag's values are read at a constant offset
 *
 *  Examples:
 *
 *    union data_t { ab "", cd 0, list (0, "") };
 *    union data_t m;
 *    m.ab;           // pointer to string
 *    m.cd;           // int
 *    m.list[1];      // pointer to string
 *    m.list;         // not allowed, list is a tuple
 *    m.list[2];      // not allowed, list has 2 values
 *    m.xy;           // not allowed, xy is not a tag of data_t
 */
Value type_check_union_member(Context const& context, LValue const& lvalue)
{
    auto member = credence::type::from_lvalue_offset(lvalue);
    auto const& values = get_union_tag(context, member);
    auto const& value =
        values[get_union_tag_index(context, lvalue, "access", lvalue)];
    return Value{ value.storage, value.type };
}

/**
 * @brief Type check an `is` expression, a word
 *
 * The left-hand-side is a union variable, and the right-hand-side a tag of its
 * union
 *
 *  Examples:
 *
 *    union data_t { ab "", cd 0 };
 *    union other_t { ef 0 };
 *    union data_t m;
 *    m is data_t.ab;       // allowed
 *    m is other_t.ef;      // not allowed, m is a data_t
 *    m is data_t.xy;       // not allowed, xy is not a tag of data_t
 *    m.cd is data_t.cd;    // not allowed, m.cd is not a union variable
 */
Value type_check_is_expression(Context& context,
    Data_Kind::Relation const& relation)
{
    credence_assert_equal(relation.second.size(), 2UL);
    auto const& lhs = unwrap(relation.second.front()->value);
    auto const& pattern = unwrap(relation.second.back()->value);
    auto lhs_symbol = get_symbol_from_expression(lhs);
    auto const& rhs = pattern;
    auto rhs_symbol = get_symbol_from_expression(rhs);
    if (!std::holds_alternative<Data_Kind::LValue>(lhs) or
        not context.frame.unions.contains(lhs_symbol))
        type_error(context,
            fmt::format("invalid 'is' expression, left-hand-side '{}' "
                        "is not a union variable",
                lhs_symbol),
            lhs_symbol);
    auto const& label = context.frame.unions.at(lhs_symbol);
    auto separator = rhs_symbol.find('.');
    if (!std::holds_alternative<Data_Kind::LValue>(rhs) or
        separator == RValue::npos or rhs_symbol.substr(0, separator) != label or
        not context.unions.at(label).tags.contains(
            rhs_symbol.substr(separator + 1)))
        type_error(context,
            fmt::format("invalid 'is' expression, right-hand-side '{}' "
                        "is not a tag of union '{}', the union of '{}'",
                rhs_symbol,
                label,
                lhs_symbol),
            rhs_symbol);
    return Value{ Storage::SCALAR, "word" };
}

/**
 * @brief Type check an assignment to a union variable's tag
 *
 * The right-hand-side must be the tag's type, and a tuple tag's values are
 * assigned at a constant offset
 *
 *  Examples:
 *
 *    union data_t { ab "", ll 0.0f, list (0, "") };
 *    union data_t m;
 *    m.ab = "hello";       // allowed
 *    m.ll = 5.5f;          // allowed
 *    m.list[1] = "hi";     // allowed
 *    m.ll = 5;             // not allowed, float and int
 *    m.ab = 5;             // not allowed, ab is a string pointer
 *    m.list = 5;           // not allowed, list is a tuple
 *    m.list[0] = "hi";     // not allowed, int and string
 *    m.list[2] = 5;        // not allowed, list has 2 values
 */
void assign_to_union_member(Context const& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol)
{
    auto member = credence::type::from_lvalue_offset(lvalue);
    auto const& values = get_union_tag(context, member);
    auto const& tag =
        values[get_union_tag_index(context, lvalue, "assignment", symbol)];
    if (tag.storage == Storage::SCALAR and rvalue.storage == Storage::POINTER)
        type_error(context,
            fmt::format("invalid union assignment, left-hand-side '{}' "
                        "is not a pointer",
                lvalue),
            symbol);
    if (tag.storage == Storage::POINTER and
        rvalue.storage == Storage::SCALAR and rvalue.type != "word")
        type_error(context,
            fmt::format("invalid union assignment, right-hand-side '{}' "
                        "is not a pointer, and '{}' is a pointer to '{}'",
                symbol,
                lvalue,
                tag.type),
            symbol);
    if (!is_compatible(tag.type, rvalue.type))
        type_error(context,
            fmt::format("invalid union assignment, right-hand-side '{}' "
                        "with type '{}' is not the type of tag '{}' ({})",
                symbol,
                rvalue.type,
                lvalue,
                tag.type),
            symbol);
}

/**
 * @brief Get a union variable tag's values, such as `m.ab`
 *
 * A tag of a union definition, `data_t.ab`, is only the right-hand-side of
 * an `is` expression
 */
std::vector<Value> const& get_union_tag(Context const& context,
    LValue const& lvalue)
{
    auto separator = lvalue.find('.');
    auto object = lvalue.substr(0, separator);
    auto tag = lvalue.substr(separator + 1);
    if (!context.frame.unions.contains(object)) {
        if (context.unions.contains(object))
            type_error(context,
                fmt::format("invalid union tag, '{}' is only the "
                            "right-hand-side of an 'is' expression",
                    lvalue),
                lvalue);
        type_error(context,
            fmt::format("invalid member access, '{}' is not a union "
                        "variable",
                object),
            lvalue);
    }
    auto const& label = context.frame.unions.at(object);
    auto const& definition = context.unions.at(label);
    if (!definition.tags.contains(tag))
        type_error(context,
            fmt::format("invalid union member access, '{}' is not a "
                        "tag of union '{}'",
                tag,
                label),
            lvalue);
    return definition.tags.at(tag);
}

/**
 * @brief Get the index of a union tag's value, a tuple tag's constant offset
 *
 *  Examples:
 *
 *    union data_t { cd 0, list (0, "") };
 *    union data_t m;
 *    m.cd;           // 0
 *    m.list[1];      // 1
 *    m.list;         // not allowed, list is a tuple
 *    m.list[2];      // not allowed, list has 2 values
 *    m.list[i];      // not allowed, i is not a constant
 */
std::size_t get_union_tag_index(Context const& context,
    LValue const& lvalue,
    std::string_view usage,
    RValue const& symbol)
{
    auto member = credence::type::from_lvalue_offset(lvalue);
    auto const& values = get_union_tag(context, member);
    if (!util::contains(lvalue, "[")) {
        if (values.size() != 1)
            type_error(context,
                fmt::format("invalid union {}, tag '{}' is a tuple of "
                            "{} values, and each value is at "
                            "'{}[<index>]'",
                    usage,
                    lvalue,
                    values.size(),
                    lvalue),
                symbol);
        return 0;
    }
    auto offset = credence::type::from_decay_offset(lvalue);
    if (values.size() == 1 or not util::is_numeric(offset))
        type_error(context,
            fmt::format("invalid union {}, '{}' is not a constant "
                        "offset of a tuple tag",
                usage,
                lvalue),
            symbol);
    auto index = std::stoul(offset);
    if (index >= values.size())
        type_error(context,
            fmt::format("invalid union {}, '{}' is out of range of "
                        "tuple tag '{}' with {} values",
                usage,
                lvalue,
                member,
                values.size()),
            symbol);
    return index;
}

} // namespace credence::language::hir::type_checking
