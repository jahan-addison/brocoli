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
#include <credence/library.h>            // for Library_Function
#include <fmt/format.h>                  // for format
#include <variant>                       // for get, holds_alternative
#include <vector>                        // for vector

namespace credence::language::hir::type_checking {

using type::Operator;

/**
 * @brief Type check a call to a standard library function
 *
 *  * The argument count must agree with the function's count
 *
 *  * The first argument of `print` and `printf` must be a string or an
 *    address, and a type not known at compile time is allowed
 *
 *  Examples:
 *
 *    print("hello");          // allowed
 *    print(&buffer);          // allowed
 *    printf("%d\n", x);       // allowed
 *    print(5);                // not allowed, 5 is an int
 *    printf(x);               // not allowed when x is an int
 *    putchar('a', 'b');       // not allowed, putchar takes 1 argument
 */
void type_check_library_function_expression(Context const& context,
    Data_Kind::Function const& function,
    std::vector<Value> const& values,
    Library_Function const& library)
{
    auto const& [callee, arguments] = function;
    if (!is_library_argument_count(library, arguments.size())) {
        if (library.variadic)
            type_error(context,
                fmt::format("invalid argument count '{}' of '{}', expected 1 "
                            "to '{}'",
                    arguments.size(),
                    callee.first,
                    library.arguments),
                callee.first);
        type_error(context,
            fmt::format("invalid argument count '{}' of '{}', expected '{}'",
                arguments.size(),
                callee.first,
                library.arguments),
            callee.first);
    }
    if (callee.first != "print" and callee.first != "printf")
        return;
    auto const& first = unwrap(arguments.front()->value);
    auto is_address =
        std::holds_alternative<Data_Kind::Unary>(first) and
        std::get<Data_Kind::Unary>(first).first == Operator::U_ADDR_OF;
    auto const& type = values.front().type;
    if (is_address or type == "string" or type == "word" or type == "null")
        return;
    auto symbol = get_symbol_from_expression(arguments.front()->value);
    if (callee.first == "print")
        type_error(context,
            fmt::format("invalid argument '{}' of 'print', not a string or "
                        "an address",
                symbol),
            symbol);
    type_error(context,
        fmt::format("invalid format string '{}' of 'printf'", symbol),
        symbol);
}

} // namespace credence::language::hir::type_checking
