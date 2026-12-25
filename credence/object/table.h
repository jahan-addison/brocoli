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

#include <credence/error.h>             // for credence_assert
#include <credence/map.h>               // for Ordered_Map
#include <credence/object/definition.h> // for Tagged_Union
#include <credence/object/frame.h>      // for Function, Union_Variable, LValue
#include <credence/object/vector.h>     // for Vector, get_storage_size
#include <credence/symbol.h>            // for Symbol_Table
#include <credence/types.h> // for Parameters, Address, Typed_RValue, Label
#include <credence/util.h>  // for contains, AST_Node
#include <cstddef>          // for size_t
#include <deque>            // for deque
#include <functional>       // for reference_wrapper
#include <optional>         // for optional
#include <source_location>  // for source_location
#include <string>           // for basic_string, string
#include <string_view>      // for string_view
#include <utility>          // for pair, move
#include <variant>          // for variant

/****************************************************************************
 * Object Table
 *
 * The vectors, unions, functions, and stack frames of a program, as
 * queryable lvalues and rvalues. hir::analysis defines each function,
 * vector, union, and global, ir::Frame_Visitor defines the labels and locals of
 * each frame and binds the IR to them, and each backend allocates and addresses
 * memory from it. A definition is in definition.h and is const after the HIR,
 * and each function's frame, with its local vectors and union variables, is in
 * frame.h.
 *
 *   union value_t { integer 0, pair (0, 0) };
 *
 *   main() {
 *     auto array[10];
 *     union value_t v;
 *     array[5] = 42;
 *   }
 *
 * Becomes:
 *
 *  * a Tagged_Union "value_t", where "integer" is (0:int:4) and "pair" is a
 *    Vector of two ints
 *
 *  * a Function "main", with a Vector "array" of size 10 in its vectors, where
 *    array[5] is (42:int:4), and "v" of "value_t" in its union locals
 *
 ****************************************************************************/

namespace credence::object {

using Functions = Ordered_Map<std::string, std::reference_wrapper<Function>>;
using Vectors = Ordered_Map<std::string, std::reference_wrapper<Vector>>;
using Tagged_Unions =
    Ordered_Map<std::string, std::reference_wrapper<Tagged_Union>>;

/**
 * @brief Data section string, float, and double literals
 *
 * Each literal that is addressed relative to the program counter, rather
 * than as an immediate, is stored once.
 */
struct Data_Section
{
    void insert(RValue const& rvalue);
    void insert(credence::type::Typed_RValue const& rvalue);

    RValues strings{};
    RValues floats{};
    RValues doubles{};
};

/**
 * @brief A program's functions, vectors, unions, symbols, and data section,
 * each private and read through the table's queries
 */
class Object_Table
{
  public:
    explicit Object_Table() = default;
    Object_Table(Object_Table const&) = delete;
    Object_Table& operator=(Object_Table const&) = delete;
    Object_Table(Object_Table&&) = default;
    Object_Table& operator=(Object_Table&&) = default;

  public:
    Function& set_function_definition(Label const& label);
    Vector& set_vector_definition(Label const& label, Address size_of);
    Tagged_Union& set_union_definition(Label const& label);

  public:
    /**
     * @brief Check if a vector is a local of a stack frame, or a global
     */
    [[nodiscard]] constexpr bool vector_contains(std::string_view lvalue,
        Function const& frame) const
    {
        return frame.vectors.contains(lvalue) or vectors_.contains(lvalue);
    }

    /**
     * @brief Check if a function is defined in the object table
     */
    [[nodiscard]] bool function_contains(std::string_view label) const
    {
        return functions_.contains(label);
    }

    /**
     * @brief Get a vector, a local of a stack frame before a global
     */
    [[nodiscard]] Vector& get_vector(std::string_view label, Function& frame)
    {
        if (frame.vectors.contains(label))
            return frame.vectors.at(label);
        return get_global_vector(label);
    }
    [[nodiscard]] Vector const& get_vector(std::string_view label,
        Function const& frame) const
    {
        if (frame.vectors.contains(label))
            return frame.vectors.at(label);
        return get_global_vector(label);
    }

    /**
     * @brief Get a global vector
     */
    [[nodiscard]] Vector& get_global_vector(std::string_view label)
    {
        credence_assert(vectors_.contains(label));
        return vectors_.at(label);
    }
    [[nodiscard]] Vector const& get_global_vector(std::string_view label) const
    {
        credence_assert(vectors_.contains(label));
        return vectors_.at(label);
    }

    /**
     * @brief Get a function's stack frame by its label
     */
    [[nodiscard]] constexpr Function& get_stack_frame(std::string_view label)
    {
        credence_assert(functions_.contains(label));
        return functions_.at(label);
    }
    [[nodiscard]] Function const& get_stack_frame(std::string_view label) const
    {
        credence_assert(functions_.contains(label));
        return functions_.at(label);
    }

    /**
     * @brief Check if an rvalue, or an element's vector such as `v[2]`, is a
     * vector of a stack frame or a global
     */
    [[nodiscard]] bool is_vector(std::string_view rvalue,
        Function const& frame) const
    {
        if (util::contains(rvalue, "["))
            return vector_contains(type::from_lvalue_offset(rvalue), frame);
        return vector_contains(rvalue, frame);
    }

    /**
     * @brief Check if an rvalue is a vector, a pointer, or a dereference in
     * a stack frame
     */
    [[nodiscard]] bool is_vector_or_pointer(std::string_view rvalue,
        Function const& stack_frame) const
    {
        return is_vector(rvalue, stack_frame) or
               is_pointer(rvalue, stack_frame) or
               type::is_dereference_expression(rvalue);
    }

  public:
    /**
     * @brief Query the storage of an rvalue in a stack frame
     *
     * Each query resolves an lvalue or rvalue against the current stack frame
     * and the program's vectors, so the frame is an argument from the stage
     * that walks the program.
     */
    type::Typed_RValue get_rvalue_at_lvalue_object_storage(LValue const& lvalue,
        Function const& stack_frame,
        std::source_location const& location =
            std::source_location::current()) const;
    type::Typed_RValue get_rvalue_at_union_tag(std::string_view lvalue,
        Function const& stack_frame) const;
    Type get_type_from_object_data_type(LValue const& lvalue,
        Function const& stack_frame) const;
    void set_stack_frame_return_value(RValue const& rvalue,
        Function& frame,
        Stack const& stack);

  public:
    /**
     * @brief Get a union variable's record from the frame's union locals, then
     * the union globals
     */
    [[nodiscard]] constexpr std::optional<
        std::reference_wrapper<Union_Variable>>
    get_union_variable(std::string_view variable, Function& frame)
    {
        if (frame.union_locals.contains(variable))
            return frame.union_locals.at(variable);
        if (union_globals_.contains(variable))
            return union_globals_.at(variable);
        return std::nullopt;
    }
    [[nodiscard]] constexpr std::optional<
        std::reference_wrapper<Union_Variable const>>
    get_union_variable(std::string_view variable, Function const& frame) const
    {
        if (frame.union_locals.contains(variable))
            return frame.union_locals.at(variable);
        if (union_globals_.contains(variable))
            return union_globals_.at(variable);
        return std::nullopt;
    }

    /**
     * @brief Get a union variable's definition, such as `value_t` of `v`
     */
    [[nodiscard]] constexpr std::optional<
        std::reference_wrapper<Tagged_Union const>>
    get_union_of_variable(std::string_view variable,
        Function const& frame) const
    {
        auto union_variable = get_union_variable(variable, frame);
        if (!union_variable)
            return std::nullopt;
        return unions_.at(union_variable->get().symbol);
    }

    /**
     * @brief Check if an lvalue is a union variable's tag, such as `v.text` or
     * `v.pair[0]`
     */
    [[nodiscard]] constexpr bool is_union_variable(std::string_view lvalue,
        Function const& frame) const
    {
        if (!type::is_dot_notation_object_identifier(lvalue))
            return false;
        auto [variable, tag] = type::get_union_identifier_sections(lvalue);
        auto tagged_union = get_union_of_variable(variable, frame);
        return tagged_union and tagged_union->get().is_tag_entry(tag);
    }

  private:
    std::deque<Function> function_storage_{};
    std::deque<Vector> vector_storage_{};
    std::deque<Tagged_Union> union_storage_{};

  public:
    /**
     * @brief Check if a vector is a global, a pointer in the object table's
     * globals
     */
    [[nodiscard]] bool is_global_vector(std::string_view label) const
    {
        return vectors_.contains(label) and globals_.is_pointer(label);
    }

    /**
     * @brief Check if a union is defined in the object table
     */
    [[nodiscard]] bool union_contains(std::string_view label) const
    {
        return unions_.contains(label);
    }

    /**
     * @brief Get a label's union definition in the object table
     */
    [[nodiscard]] Tagged_Union const& get_union(std::string_view label) const
    {
        credence_assert(unions_.contains(label));
        return unions_.at(label);
    }

    /**
     * @brief Set a global variable's union, such as `union value_t last;`
     */
    void set_union_global(LValue const& variable, Label const& label)
    {
        union_globals_.insert(variable, Union_Variable{ label });
    }

    /**
     * @brief Check if an rvalue is a union type's tag, such as `value_t.text`,
     * where a union variable's tag like `v.text` is checked by
     * is_union_variable
     */
    [[nodiscard]] bool is_union(std::string_view rvalue) const
    {
        if (!type::is_dot_notation_object_identifier(rvalue))
            return false;
        auto [label, tag] = type::get_union_identifier_sections(rvalue);
        return unions_.contains(label) and
               unions_.at(label).get().is_tag_entry(tag);
    }

  public:
    /**
     * @brief Get the program's functions and global vectors, read-only and in
     * insertion order
     */
    [[nodiscard]] Functions const& get_functions() const { return functions_; }
    [[nodiscard]] Vectors const& get_vectors() const { return vectors_; }

    /**
     * @brief Get the program's symbols and data section
     */
    util::AST_Node& hoisted_symbols() { return hoisted_symbols_; }
    util::AST_Node const& hoisted_symbols() const { return hoisted_symbols_; }
    Symbol_Table<>& globals() { return globals_; }
    Symbol_Table<> const& globals() const { return globals_; }
    Union_Globals& union_globals() { return union_globals_; }
    Union_Globals const& union_globals() const { return union_globals_; }
    Data_Section& data() { return data_; }
    Data_Section const& data() const { return data_; }
    Labels& labels() { return labels_; }
    Labels const& labels() const { return labels_; }

  private:
    util::AST_Node hoisted_symbols_;
    Symbol_Table<> globals_{};
    Union_Globals union_globals_{};
    Functions functions_{};
    Vectors vectors_{};
    Tagged_Unions unions_{};
    Data_Section data_{};
    Labels labels_{};
};

} // namespace credence::object
