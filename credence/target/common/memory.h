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

#include <credence/types.h> // for is_temporary, is_typed_rvalue
#include <credence/util.h>  // for contains
#include <cstddef>          // for size_t
#include <cstdint>          // for uint8_t
#include <string>           // for basic_string, string
#include <string_view>      // for basic_string_view

/****************************************************************************
 * Memory Utilities
 *
 * Stack alignment, and the checks that determine the kind of an IR operand
 * during code generation. The stack pointer is 16-byte aligned at each call, as
 * the System V and ARM64 PCS calling conventions require.
 *
 *  Example:
 *
 *    main() {
 *      auto x, y;
 *      x = 5;
 *      y = x + 10;
 *      printf("%d %d\n", compute(1, 2), y);
 *    }
 *
 *  Becomes, three 4-byte locals and the 16-byte frame record on arm64:
 *
 *    stp x29, x30, [sp, #-32]!     // align_up_to(16 + 12, 16)
 *
 *  And on x86-64, where rbp is pushed before the locals:
 *
 *    push rbp
 *    mov rbp, rsp
 *    sub rsp, 24
 *
 ****************************************************************************/

namespace credence::target::common::memory {

/**
 * @brief Align a value up to the nearest multiple of a power of two
 *
 *  Examples:
 *
 *    align_up_to(24, 16)   // 32
 *    align_up_to(5, 0)     // 5
 */
constexpr std::size_t align_up_to(std::size_t value, std::size_t alignment)
{
    if (alignment == 0) {
        return value;
    }
    return (value + alignment - 1) & ~(alignment - 1);
}

/**
 * @brief Operand position in an emitted instruction
 */
enum class Operand_Type : std::uint8_t
{
    Destination,
    Source
};

/**
 * Short-form predicates of IR operands, used in matchit patterns
 */

/**
 * @brief Check if an rvalue is a literal as a typed rvalue, `(5:int:4)`
 */
constexpr bool is_immediate(std::string const& rvalue)
{
    return type::is_typed_rvalue(rvalue);
}

/**
 * @brief Check if an rvalue is a temporary, `_t1`
 */
constexpr bool is_temporary(std::string const& rvalue)
{
    return type::is_temporary(rvalue);
}

/**
 * @brief Check if an rvalue is an object identifier (a union)
 */
constexpr bool is_object_identifier(std::string const& rvalue)
{
    return type::is_dot_notation_object_identifier(rvalue);
}

/**
 * @brief Check if an rvalue is a function parameter of a call, `_p1_1`
 *
 * A function parameter holds an argument before it is pushed, and is a
 * parameter of the called function, not the current function
 */
constexpr bool is_parameter(std::string const& rvalue)
{
    return rvalue.starts_with("_p");
}

/**
 * @brief Check if an rvalue is a vector element, `mess[1]`
 */
constexpr bool is_vector_offset(std::string const& rvalue)
{
    return util::contains(rvalue, "[") and util::contains(rvalue, "]");
}

} // namespace target::common::memory
