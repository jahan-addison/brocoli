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

#include <algorithm>                     // for find
#include <credence/language/hir/hir.h>   // for Data_Kind
#include <credence/language/hir/types.h> // for LValue, RValue, Type, Label
#include <credence/language/literal.h>   // for Literal
#include <credence/library.h>            // for Library_Function
#include <credence/types.h>              // for integral_unary_types
#include <credence/util.h>               // for AST_Node
#include <cstddef>                       // for size_t
#include <cstdint>                       // for uint8_t
#include <functional>                    // for less
#include <map>                           // for map
#include <optional>                      // for optional
#include <set>                           // for set
#include <source_location>               // for source_location
#include <string_view>                   // for string_view
#include <utility>                       // for pair
#include <vector>                        // for vector

/****************************************************************************
 *  Type Checking
 *
 *  Type checks the HIR of a stack frame. Each expression evaluates to the
 *  storage and type of its value, and an assignment between storage or types
 *  that do not agree is a compile-time error. Each kind of expression and
 *  assignment has a function over the context, in a file for each kind.
 *
 *  Example type checking:
 *
 *  main() {
 *    auto x, *p;
 *    x = 5;
 *    p = &x;
 *    p = x;
 *  }
 *
 *  Becomes:
 *
 *    x  -> scalar int
 *    p  -> pointer to int
 *    error: invalid pointer assignment, right-hand-side 'x' is not a pointer
 *
 ****************************************************************************/

namespace credence::language::hir::type_checking {

/**
 * @brief Storage of an object or expression value
 */
enum class Storage : std::uint8_t
{
    SCALAR,
    POINTER
};

/**
 * @brief Storage and type of an object or expression value
 *
 * A pointer is an internal "null" type until it's assigned, and "word" is a
 * representation used on expressions with implementation detail, such as a
 * parameter or a binary expression
 *
 */
struct Value
{
    Storage storage{ Storage::SCALAR };
    Type type{ "null" };
    std::optional<LValue> address{};
    std::optional<RValue> constant{};
};

/**
 * @brief Vector definition and its assigned element types
 */
struct Vector
{
    std::size_t size{ 0 };
    std::map<RValue, Value> data{};
    std::optional<Value> unknown_offset{};
};

using Vectors = std::map<LValue, Vector>;

/**
 * @brief Union definition and each tag's values
 *
 * A tag is its initial value's type, and a tag with a list of values is a tuple
 * of their types
 *
 *  Example:
 *
 *    union data_t { ab "", cd 0, list (0, "") };
 *
 *  Becomes:
 *
 *    tags["ab"]   -> { pointer string }
 *    tags["cd"]   -> { scalar int }
 *    tags["list"] -> { scalar int, pointer string }
 */
struct Union
{
    std::map<Label, std::vector<Value>> tags{};
};

using Unions = std::map<Label, Union>;

/**
 * @brief A function's objects, vectors, union variables, labels, and return
 * type
 */
struct Frame
{
    Label symbol{};
    std::map<LValue, Value> locals{};
    std::set<LValue> parameters{};
    Vectors vectors{};
    std::map<LValue, Label> unions{};
    Labels labels{};
    std::optional<Type> ret{};
};

/**
 * @brief Parameters of each function, and their storage
 *
 *  Example:
 *
 *    show(*s, n) { printf("%s %d", s, n); }
 *
 *  Becomes:
 *
 *    { "show", { { "s", POINTER }, { "n", SCALAR } } }
 */
using Parameters =
    std::map<Label, std::vector<std::pair<LValue, Storage>>, std::less<>>;

/**
 * @brief Stack frame, vectors, unions, and parameters of a type check
 */
// cppcheck-suppress-begin uninitMemberVarNoCtor
struct Context
{
    Frame& frame;
    Vectors& globals;
    Unions const& unions;
    util::AST_Node const& hoisted_symbols;
    Parameters const& parameters;
};
// cppcheck-suppress-end uninitMemberVarNoCtor

/**
 * @brief Largest vector size and constant vector offset
 */
constexpr std::size_t k_max_vector_size = 999;

/**
 * @brief Check if a left-hand-side and right-hand-side type agree
 *
 * An unassigned "null" type or an untyped "word" agrees with every type
 *
 *  Examples:
 *
 *    is_compatible("int", "int")       // true
 *    is_compatible("null", "double")   // true
 *    is_compatible("int", "double")    // false
 */
constexpr bool is_compatible(Type const& lhs, Type const& rhs)
{
    return lhs == "null" or rhs == "null" or lhs == "word" or rhs == "word" or
           lhs == rhs;
}

/**
 * @brief Check if a type is a numeric type
 *
 *  Examples:
 *
 *    is_numeric("double")   // true
 *    is_numeric("word")     // true
 *    is_numeric("string")   // false
 */
constexpr bool is_numeric(Type const& type)
{
    return type == "word" or
           std::ranges::find(credence::type::integral_unary_types, type) !=
               credence::type::integral_unary_types.end();
}

/**
 * @brief Check if an lvalue is a union tag
 *
 *  Examples:
 *
 *    is_union_member("m.ab")       // true
 *    is_union_member("data_t.ab")  // true
 *    is_union_member("*p")         // false
 */
constexpr bool is_union_member(LValue const& lvalue)
{
    return util::contains(lvalue, ".") and not lvalue.starts_with('*');
}

// expression
Value type_check_expression(Context& context,
    Data_Kind::Kind const& expression);
void type_check_return_expression(Context& context,
    Data_Kind::Kind const& expression);
Value type_check_lvalue(Context& context, LValue const& lvalue);
Value type_check_relation_expression(Context& context,
    Data_Kind::Relation const& relation);
Value type_check_function_expression(Context& context,
    Data_Kind::Function const& function);
Value type_check_assignment_expression(Context& context,
    Data_Kind::Symbol const& assignment);
RValue get_symbol_from_expression(Data_Kind::Kind const& expression);
Data_Kind::Kind const& unwrap(Data_Kind::Kind const& expression);
// no temporaries
Data_Kind::Kind const& unwrap(Data_Kind::Kind&& expression) = delete;
Value get_value_from_literal(literal::Literal const& literal);
[[noreturn]] void type_error(Context const& context,
    std::string_view message,
    std::string_view symbol,
    std::source_location const& location = std::source_location::current());

// library
void type_check_library_function_expression(Context const& context,
    Data_Kind::Function const& function,
    std::vector<Value> const& values,
    Library_Function const& library);

// unary
Value type_check_unary_expression(Context& context,
    Data_Kind::Unary const& unary);
Value type_check_address_of_expression(Context& context,
    Data_Kind::Kind const& operand);
Value type_check_dereference_expression(Context& context,
    Data_Kind::Kind const& operand);
Value type_check_dereference(Context& context,
    Value const& value,
    RValue const& symbol);
Value type_check_increment_expression(Context& context,
    Data_Kind::Kind const& operand);

// assignment
void assign(Context& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol);
void assign_to_scalar(Context& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol);
void assign_to_pointer(Context& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol);
void assign_to_dereference(Context& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol);
Type get_pointer_type(Context const& context, Value const& value);

// vector
Value type_check_vector_offset(Context& context, LValue const& lvalue);
void assign_to_vector(Context& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol);
Vector* get_vector_at_offset(Context& context, LValue const& lvalue);
RValue get_constant_offset(Context const& context, LValue const& lvalue);
Vector* get_vector(Context& context, LValue const& label);
bool is_parameter_or_pointer(Context const& context, LValue const& label);

// union
Value type_check_union_member(Context const& context, LValue const& lvalue);
Value type_check_is_expression(Context& context,
    Data_Kind::Relation const& relation);
void assign_to_union_member(Context const& context,
    LValue const& lvalue,
    Value const& rvalue,
    RValue const& symbol);
std::vector<Value> const& get_union_tag(Context const& context,
    LValue const& lvalue);
std::size_t get_union_tag_index(Context const& context,
    LValue const& lvalue,
    std::string_view usage,
    RValue const& symbol);

} // namespace credence::language::hir::type_checking
