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

#include "assembly.h"                     // for Register, Operand_Size
#include "stack.h"                        // for Stack
#include <array>                          // for array
#include <credence/target/common/types.h> // for Size
#include <credence/types.h>               // for get_size_from_typed_rvalue

/****************************************************************************
 * ARM64 Architecture
 *
 * The registers and operand sizes of ARM64 that the common memory layers read
 * at compile time. A memory layer is written once for an architecture, such
 * as the accumulator, and each target defines its registers here.
 *
 *  Examples:
 *
 *    get_operand_size_from_immediate((5:long:8))      // Doubleword
 *    get_accumulator_register_from_size(Doubleword)   // x8
 *    get_second_register_from_size(Doubleword)        // x6
 *
 ****************************************************************************/

namespace credence::target::arm64 {

/**
 * @brief Compile-time registers and operand sizes of ARM64
 */
struct Architecture
{
    using Register = assembly::Register;
    using Operand_Size = assembly::Operand_Size;
    using Stack = assembly::Stack;
    using Instructions = assembly::Instructions;
    using Vector_Entry = Size;

    static constexpr Register empty_register = Register::wzr;
    static constexpr Operand_Size operand_size_64 = Operand_Size::Doubleword;

    // argument registers of a call, in order
    static constexpr std::array<Register, 9> argument_registers_64 = {
        Register::x0,
        Register::x1,
        Register::x2,
        Register::x3,
        Register::x4,
        Register::x5,
        Register::x6,
        Register::x7,
        Register::x8,
    };
    static constexpr std::array<Register, 9> argument_registers_32 = {
        Register::w0,
        Register::w1,
        Register::w2,
        Register::w3,
        Register::w4,
        Register::w5,
        Register::w6,
        Register::w7,
        Register::w8,
    };

    /**
     * @brief Get the operand size of an immediate from its type
     */
    static constexpr Operand_Size get_operand_size_from_immediate(
        assembly::Immediate const& immediate)
    {
        return assembly::get_operand_size_from_typed_rvalue(immediate);
    }

    /**
     * @brief Get the accumulator register for a size, w8 or x8
     *
     * Note: A byte or halfword is in a word register, since ARM64 has no
     * narrower general purpose registers
     */
    static constexpr Register get_accumulator_register_from_size(
        Operand_Size size)
    {
        return size == Operand_Size::Doubleword ? Register::x8 : Register::w8;
    }

    /**
     * @brief Get the second operand register of a binary expression, w6 or x6
     */
    static constexpr Register get_second_register_from_size(Operand_Size size)
    {
        return size == Operand_Size::Doubleword ? Register::x6 : Register::w6;
    }

    /**
     * @brief Get the size of a global vector element in bytes
     */
    static constexpr Vector_Entry get_size_from_vector_offset(
        assembly::Immediate const& immediate)
    {
        return type::get_size_from_typed_rvalue(immediate);
    }
};

} // namespace credence::target::arm64
