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

#include <credence/language/hir/analysis/analysis.h>

#include <credence/error.h> // for credence_assert_equal
#include <credence/language/expression/expression.h> // for transform, hir_dump_stream
#include <credence/language/hir/hir.h>               // for data_kind_to_string
#include <credence/language/literal.h> // for Literal, WORD_LITERAL
#include <credence/object/table.h>     // for Object_Table, Vector, Tagged_Union
#include <credence/types.h>            // for get_typed_rvalue_from_string
#include <cstddef>                     // for size_t
#include <easyjson.h>                  // for JSON
#include <fmt/format.h>                // for format
#include <matchit.h>                   // for pattern, match
#include <string>                      // for to_string
#include <utility>                     // for cmp_not_equal, move
#include <variant>                     // for get
#include <vector>                      // for vector

namespace credence::language::hir::analysis {

namespace m = matchit;

using type_checking::Storage;
using type_checking::Value;

/**
 * @brief Construct the object table from a program's definitions and
 * declarations
 *
 *  The definitions are the left-hand-side of the program node, and the
 *  declarations are its right-hand-side.
 *
 *   Program grammar:
 *
 *     program : ( definition | declaration ) *
 *
 *     definition : function_definition
 *         | union_definition
 *         | vector_definition
 *
 *     declaration : union_declaration
 *         | variable_declaration
 *
 *  Union definitions are scanned first, then vector definitions, the
 *  declarations, and each function's parameters, so each function is built
 *  with every global and checks each call against its callee's parameters
 */
void define_definitions(Context& context, Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "program");
    auto definitions = node["left"].array_range();
    for (auto& definition : definitions)
        if (definition["node"].to_string() == "union_definition")
            define_union_definition(context, definition);
    for (auto& definition : definitions)
        if (definition["node"].to_string() == "vector_definition")
            define_vector_definition(context, definition);
    if (node.has_key("right"))
        define_declarations(context, node["right"]);
    define_vector_definitions_from_symbols(context);
    define_vector_definitions_from_globals(context);
    for (auto& definition : definitions)
        if (definition["node"].to_string() == "function_definition")
            define_function_parameters(context, definition);
    for (auto& definition : definitions)
        if (definition["node"].to_string() == "function_definition")
            define_function_definition(context, definition);
}

/**
 * @brief Define the parameters of a function and their storage
 *
 *  Example:
 *
 *    show(*s, n) { printf("%s %d", s, n); }
 *
 *  Becomes:
 *
 *    context.parameters["show"] -> { { "s", POINTER }, { "n", SCALAR } }
 */
void define_function_parameters(Context& context, Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "function_definition");
    auto& parameters = context.parameters[node["root"].to_string()];
    auto idents = node["left"];
    if (idents.JSON_type() != util::AST_Node::Class::Array or
        idents.to_deque().front().is_null())
        return;
    for (auto& ident : idents.array_range()) {
        if (ident["node"].to_string() == "indirect_lvalue")
            parameters.emplace_back(
                ident["left"]["root"].to_string(), Storage::POINTER);
        else if (ident["node"].to_string() == "vector_lvalue")
            parameters.emplace_back(
                ident["root"].to_string(), Storage::POINTER);
        else
            parameters.emplace_back(ident["root"].to_string(), Storage::SCALAR);
    }
}

/**
 * @brief Global vector definition and its value types
 *
 * A vector defined with empty brackets is the size of its values
 *
 *  Examples:
 *
 *    mess[2] "too bad", "tough luck";   // size 2
 *    mess[] "too bad", "tough luck";    // size 2
 *    mess[];                            // not allowed, no size or values
 */
void define_vector_definition(Context& context, Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "vector_definition");
    credence_assert(node.has_key("right"));
    auto name = node["root"].to_string();
    auto count = node["right"].to_deque().size();
    auto size = node.has_key("left")
                    ? static_cast<std::size_t>(node["left"]["root"].to_int())
                    : count;
    if (size == 0)
        semantic_error(context,
            "invalid vector definition, a vector has a size or values",
            name);
    define_global_vector(context, name, size, node["right"]);
}

/**
 * @brief Global vector of a size, and its value types
 */
void define_global_vector(Context& context,
    Label const& name,
    std::size_t size,
    Node const& values)
{
    if (hir_dump_stream)
        *hir_dump_stream << name << ":\n";
    auto const& right_child_node = values;
    std::vector<literal::Literal> values_at{};

    if (context.objects->globals().is_defined(name) or
        context.objects->union_globals().contains(name) or
        context.unions.contains(name))
        semantic_error(
            context, "identifier is already defined in global scope", name);

    if (std::cmp_not_equal(size, right_child_node.to_deque().size()))
        semantic_error(context,
            fmt::format(
                "invalid vector definition, right-hand-side allocation of "
                "\"{}\" items is out of range; expected no more than "
                "\"{}\" items",
                right_child_node.to_deque().size(),
                size),
            name);

    context.objects->globals().set_symbol_by_name(name, values_at);
    for (auto& child_node : right_child_node.array_range()) {
        auto rvalue = expression::transform(child_node,
            context.objects->hoisted_symbols(),
            context.scope.symbols(),
            context.objects->globals());
        values_at.emplace_back(std::get<literal::Literal>(rvalue.value));
    }
    context.objects->globals().set_symbol_by_name(name, values_at);

    auto& vector = context.vectors[name];
    vector.size = size;
    // a string element is a scalar, only a string literal is a pointer
    for (std::size_t index = 0; index < values_at.size(); index++) {
        auto value = type_checking::get_value_from_literal(values_at[index]);
        value.storage = Storage::SCALAR;
        vector.data[std::to_string(index)] = value;
    }
}

/**
 * @brief Union definition and each tag's values
 *
 * A scalar tag is a typed rvalue in the object table's union, and a tuple tag
 * is a vector of its values
 *
 *  Examples:
 *
 *    union data_t { ab "", cd 0, list (0, "") };   // allowed
 *    union data_t { ab "", ab 0 };                 // not allowed, ab twice
 *    union data_t { };                             // not allowed, no tags
 */
void define_union_definition(Context& context, Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "union_definition");
    auto name = node["root"].to_string();
    if (hir_dump_stream)
        *hir_dump_stream << name << ":\n";
    if (context.unions.contains(name))
        semantic_error(context, "union is already defined", name);
    auto& definition = context.unions[name];
    if (node["left"].to_deque().empty())
        semantic_error(
            context, "invalid union definition, a union has a tag", name);
    auto& tagged_union = context.objects->set_union_definition(name);
    for (auto& tag : node["left"].array_range()) {
        auto label = tag["root"].to_string();
        if (definition.tags.contains(label))
            semantic_error(context,
                fmt::format("tag '{}' is already defined in union", label),
                name);
        auto& values = definition.tags[label];
        std::vector<credence::type::Typed_RValue> entries{};
        for (auto& constant : tag["left"].array_range()) {
            auto rvalue = expression::transform(constant,
                context.objects->hoisted_symbols(),
                context.scope.symbols(),
                context.objects->globals());
            auto const& literal = std::get<literal::Literal>(rvalue.value);
            values.emplace_back(type_checking::get_value_from_literal(literal));
            auto const& entry = entries.emplace_back(
                credence::type::get_typed_rvalue_from_string(
                    data_kind_to_string(literal, false)));
            context.objects->data().insert(entry);
        }
        if (entries.size() == 1) {
            tagged_union.set_tag_entry(label, entries.front());
            continue;
        }
        object::Vector tuple{ label, entries.size() };
        for (std::size_t index = 0; index < entries.size(); index++)
            tuple.data.insert(std::to_string(index), entries[index]);
        tagged_union.set_tag_entry(label, std::move(tuple));
    }
}

/**
 * @brief Function definition, its parameters, and its stack frame
 */
void define_function_definition(Context& context, Node const& node)
{
    credence_assert_equal(node["node"].to_string(), "function_definition");
    auto name = node["root"].to_string();
    auto parameters = node["left"];

    if (hir_dump_stream)
        *hir_dump_stream << name << ":\n";

    if (context.frames.contains(name))
        semantic_error(context, "function name already exists", name);

    auto& frame = context.frames[name];
    context.scope.open(name, frame);
    auto& function = context.objects->set_function_definition(name);
    frame.symbol = name;
    context.objects->labels().emplace(name);
    context.scope.set_symbol_by_name(name, literal::WORD_LITERAL);
    set_union_tag_symbols(context);

    if (parameters.JSON_type() == util::AST_Node::Class::Array and
        !parameters.to_deque().front().is_null()) {
        for (auto& ident : parameters.array_range()) {
            m::match(ident["node"].to_string())(
                m::pattern | "lvalue" =
                    [&] {
                        auto parameter = ident["root"].to_string();
                        context.scope.set_symbol_by_name(
                            parameter, literal::NULL_LITERAL);
                        frame.locals[parameter] =
                            Value{ Storage::SCALAR, "word" };
                        frame.parameters.emplace(parameter);
                        function.parameters.emplace_back(parameter);
                    },
                m::pattern | "vector_lvalue" =
                    [&] {
                        auto parameter = ident["root"].to_string();
                        auto size = ident["left"]["root"].to_int();
                        context.scope.set_symbol_by_name(parameter,
                            {
                                static_cast<unsigned char>('0'),
                                { "byte", size }
                        });
                        frame.locals[parameter] =
                            Value{ Storage::POINTER, "word" };
                        frame.parameters.emplace(parameter);
                        function.parameters.emplace_back(parameter);
                    },
                m::pattern | "indirect_lvalue" =
                    [&] {
                        auto parameter = ident["left"]["root"].to_string();
                        context.scope.set_symbol_by_name(
                            parameter, literal::WORD_LITERAL);
                        frame.locals[parameter] =
                            Value{ Storage::POINTER, "word" };
                        frame.parameters.emplace(parameter);
                        function.parameters.emplace_back(
                            fmt::format("*{}", parameter));
                    });
        }
    }

    check_statement(context, node["right"]);
    context.scope.close();
}

/**
 * @brief Construct table of vector symbols and size allocation
 */
void define_vector_definitions_from_symbols(Context& context)
{
    auto keys = context.objects->hoisted_symbols().dump_keys();
    for (LValue const& key : keys) {
        if (context.objects->hoisted_symbols()[key]["type"].to_string() ==
            "vector_lvalue") {
            auto size = static_cast<std::size_t>(
                context.objects->hoisted_symbols()[key]["size"].to_int());
            if (!context.objects->vector_contains(key))
                context.objects->set_vector_definition(key, size);
        }
    }
}

/**
 * @brief Construct table of global vectors and their values
 */
void define_vector_definitions_from_globals(Context& context)
{
    if (context.objects->globals().empty())
        return;
    for (auto i = context.objects->globals().begin_t();
        i != context.objects->globals().end_t();
        i++) {
        std::size_t index = 0;
        auto symbol = *i;
        auto& vector = context.objects->set_vector_definition(
            symbol.first, symbol.second.size());
        for (auto const& item : symbol.second) {
            auto key = std::to_string(index++);
            auto value = credence::type::get_typed_rvalue_from_string(
                data_kind_to_string(item, false));
            context.objects->data().insert(value);
            vector.data[key] = value;
        }
    }
}

/**
 * @brief Declare each union definition's label in the current function
 *
 * A union definition's tag, `data_t.ab`, is a member of its label, and the
 * right-hand-side of an `is` expression
 */
void set_union_tag_symbols(Context& context)
{
    for (auto const& definition : context.unions)
        context.scope.set_symbol_by_name(
            definition.first, literal::WORD_LITERAL);
}
} // namespace credence::language::hir::analysis
