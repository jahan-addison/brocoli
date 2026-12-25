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

#include <credence/error.h> // for credence_compile_error, throw_compiletime_error
#include <credence/object/table.h> // for Object_Table
#include <memory>                  // for make_shared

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

namespace credence::language::hir::analysis {

/**
 * @brief Analyze a program, and get the object table it defines
 */
Object_Table_PTR analyze(Node const& hoisted_symbols, Node const& program)
{
    auto context =
        Context{ .objects = std::make_shared<object::Object_Table>() };
    context.objects->hoisted_symbols() = hoisted_symbols;
    define_definitions(context, program);
    return context.objects;
}

/**
 * @brief Raise a semantic error in the scope of the function under analysis,
 * or in global scope
 */
void semantic_error(Context const& context,
    std::string_view message,
    std::string_view symbol,
    std::source_location const& location)
{
    auto const& hoisted_symbols = context.objects->hoisted_symbols();
    if (!context.scope.is_open())
        credence_compile_error(location, message, symbol, hoisted_symbols);
    throw_compiletime_error(message,
        symbol,
        location,
        "symbol",
        context.scope.label(),
        hoisted_symbols);
}

} // namespace credence::language::hir::analysis
