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

#include <credence/error.h> // for credence_assert
#include <credence/language/hir/type_checking/type_checking.h> // for Frame, Vectors
#include <credence/language/hir/types.h> // for Label, LValue
#include <credence/language/literal.h>   // for Literal, Array
#include <credence/object/table.h>       // for Object_Table
#include <credence/symbol.h>             // for Symbol_Table
#include <credence/util.h>               // for AST_Node
#include <cstddef>                       // for size_t
#include <map>                           // for map
#include <memory>                        // for shared_ptr
#include <source_location>               // for source_location
#include <string>                        // for string
#include <string_view>                   // for string_view
#include <vector>                        // for vector

/****************************************************************************
 *  Analysis
 *
 *  Semantic analysis on the HIR. A pass over each definition and statement
 *  of a program that transforms its expressions into the HIR and type checks
 *  them in their stack frame. The result is the definitions of the object
 *  table - vectors, functions, and parameters - that the IR binds to. A
 *  global variable is a vector of one element.
 *
 *  Example:
 *
 *  main() {
 *    extrn unit;
 *    auto x, arr[3];
 *    x = unit;
 *  }
 *
 *  unit 10;
 *
 *  Becomes:
 *
 *    functions["main"] -> { parameters: {} }
 *    vectors["arr"]    -> { size: 3, data: {} }
 *    vectors["unit"]   -> { size: 1, data: {"0": (10:int:4)} }
 *
 ****************************************************************************/

namespace credence::language::hir {

using Object_Table_PTR = std::shared_ptr<object::Object_Table>;

} // namespace credence::language::hir

namespace credence::language::hir::analysis {

using Node = util::AST_Node;

/**
 * @brief Scope of the function under analysis, its label, stack frame, and
 * symbols
 *
 * A scope is open while a function body is checked. A closed scope has no
 * label, stack frame, or symbols
 */
class Scope
{
  public:
    Scope() = default;
    Scope(Scope const&) = delete;
    Scope& operator=(Scope const&) = delete;
    // the move of the symbol table may throw
    // NOLINTBEGIN(performance-noexcept-move-constructor,bugprone-exception-escape)
    Scope(Scope&&) = default;
    Scope& operator=(Scope&&) = default;
    // NOLINTEND(performance-noexcept-move-constructor,bugprone-exception-escape)
    ~Scope() = default;

  public:
    /**
     * @brief Open the scope of a function and its stack frame
     */
    void open(Label const& function, type_checking::Frame& stack_frame)
    {
        credence_assert(!is_open());
        label_ = function;
        frame_ = &stack_frame;
    }

    /**
     * @brief Close the scope, and clear its symbols
     */
    void close() noexcept
    {
        label_.clear();
        frame_ = nullptr;
        symbols_.clear();
    }

    /**
     * @brief Check if a function's scope is open
     */
    constexpr bool is_open() const noexcept { return frame_ != nullptr; }

    /**
     * @brief Get the label of the function, or empty when closed
     */
    constexpr Label const& label() const noexcept { return label_; }

    /**
     * @brief Get the stack frame of the function
     */
    type_checking::Frame& frame()
    {
        credence_assert(is_open());
        return *frame_;
    }

    /**
     * @brief Get the symbols of the function, or none when closed
     */
    constexpr Symbol_Table<> const& symbols() const noexcept
    {
        return symbols_;
    }

    /**
     * @brief Set a symbol of the function
     */
    void set_symbol_by_name(std::string const& name,
        literal::Literal const& entry)
    {
        credence_assert(is_open());
        symbols_.set_symbol_by_name(name, entry);
    }

    /**
     * @brief Set a global vector's symbol in the function
     */
    void set_symbol_by_name(std::string const& name, literal::Array entry)
    {
        credence_assert(is_open());
        symbols_.set_symbol_by_name(name, std::move(entry));
    }

  private:
    Label label_{};
    type_checking::Frame* frame_{ nullptr };
    Symbol_Table<> symbols_{};
};

/**
 * @brief State of the analysis, the object table it defines, the scope of the
 * function under analysis, and the definitions the type checker scans
 */
// the move of the symbol table may throw
// NOLINTNEXTLINE(bugprone-exception-escape)
struct Context
{
    Object_Table_PTR objects;
    Scope scope{};
    type_checking::Vectors vectors{};
    type_checking::Unions unions{};
    std::map<Label, type_checking::Frame> frames{};
    type_checking::Parameters parameters{};
};

Object_Table_PTR analyze(Node const& hoisted_symbols, Node const& program);

void semantic_error(Context const& context,
    std::string_view message,
    std::string_view symbol,
    std::source_location const& location = std::source_location::current());

// definitions

void define_definitions(Context& context, Node const& node);
void define_function_definition(Context& context, Node const& node);
void define_function_parameters(Context& context, Node const& node);
void define_union_definition(Context& context, Node const& node);
void define_vector_definition(Context& context, Node const& node);
void define_global_vector(Context& context,
    Label const& name,
    std::size_t size,
    Node const& values);
void define_vector_definitions_from_symbols(Context& context);
void define_vector_definitions_from_globals(Context& context);
void set_union_tag_symbols(Context& context);

// declarations

void define_declarations(Context& context, Node const& node);
void define_variable_declaration(Context& context, Node const& node);
void define_union_declaration(Context& context, Node const& node);

// statements

void check_statement(Context& context, Node const& node);
void check_block_statement(Context& context, Node const& node);
void check_auto_statement(Context& context, Node const& node);
void check_union_statement(Context& context, Node const& node);
void check_extrn_statement(Context& context, Node const& node);
void check_if_statement(Context& context, Node const& node);
void check_while_statement(Context& context, Node const& node);
void check_switch_statement(Context& context, Node const& node);
void check_label_statement(Context& context, Node const& node);
void check_goto_statement(Context& context, Node const& node);
void check_return_statement(Context& context, Node const& node);
void check_rvalue_statement(Context& context, Node const& node);
type_checking::Value check_expression(Context& context, Node const& node);
std::vector<Node> get_expression_nodes(Node const& node);
type_checking::Context get_type_checking_context(Context& context);
void set_union_variable(Context& context,
    LValue const& name,
    Label const& label);

} // namespace credence::language::hir::analysis
