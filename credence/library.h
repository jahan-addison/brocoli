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

#include <algorithm>   // for find_if
#include <array>       // for array
#include <cstddef>     // for size_t
#include <optional>    // for optional
#include <string_view> // for string_view

/****************************************************************************
 *
 * Standard Library Functions
 *
 * The standard library functions a program may call and their argument
 * counts, where the type checker checks each call and each backend lowers
 * each call. A variadic function takes a format string and at most its
 * argument count.
 *
 *  Example:
 *
 *    main() {
 *      print("hello", "world");
 *    }
 *
 *  Becomes:
 *
 *    error: invalid argument count '2' of 'print', expected '1'
 *
 *****************************************************************************/

namespace credence {

/**
 * @brief Standard library function and its argument count
 */
struct Library_Function
{
    std::string_view name{};
    std::size_t arguments{ 0 };
    bool variadic{ false };
};

constexpr std::array<Library_Function, 4> k_library_functions = {
    Library_Function{ "getchar", 0,  false },
    Library_Function{ "print",   1,  false },
    Library_Function{ "printf",  10, true  },
    Library_Function{ "putchar", 1,  false },
};

/**
 * @brief Get a standard library function by name
 */
constexpr std::optional<Library_Function> get_library_function(
    std::string_view name)
{
    auto const* function = std::ranges::find_if(k_library_functions,
        [&](Library_Function const& entry) { return entry.name == name; });
    if (function == k_library_functions.end())
        return std::nullopt;
    return *function;
}

/**
 * @brief Check if a standard library function takes an argument count
 *
 *  Examples:
 *
 *    is_library_argument_count(*get_library_function("print"), 1)    // true
 *    is_library_argument_count(*get_library_function("printf"), 3)   // true
 *    is_library_argument_count(*get_library_function("printf"), 0)   // false
 */
constexpr bool is_library_argument_count(Library_Function const& function,
    std::size_t count)
{
    if (function.variadic)
        return count >= 1 and count <= function.arguments;
    return count == function.arguments;
}

} // namespace credence
