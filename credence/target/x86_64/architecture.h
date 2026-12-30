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

#include "assembly.h" // for Register, Operand_Size
#include "stack.h"    // for Stack
#include <matchit.h>  // for pattern, match, _

/****************************************************************************
 * x86-64 Architecture
 *
 * The registers and operand sizes of x86-64 that the common memory layers read
 * at compile time. A memory layer is written once for an architecture, such
 * as the accumulator, and each target defines its registers here.
 *
 *  Examples:
 *
 *    get_operand_size_from_immediate((5:long:8))   // Qword
 *    get_accumulator_register_from_size(Qword)     // rax
 *    get_second_register_from_size(Qword)          // rdi
 *
 ****************************************************************************/

namespace credence::target::x86_64 {

/**
 * @brief Compile-time registers and operand sizes of x86-64
 */
struct Architecture
{
    using Register = assembly::Register;
    using Operand_Size = assembly::Operand_Size;
    using Stack = assembly::Stack;
    using Instructions = assembly::Instructions;
    using Vector_Entry = Operand_Size;

    static constexpr Register empty_register = Register::eax;
    static constexpr Operand_Size operand_size_64 = Operand_Size::Qword;

    // argument registers of a call, in order
    static constexpr std::array<Register, 6> argument_registers_64 = {
        Register::rdi,
        Register::r8,
        Register::r9,
        Register::rsi,
        Register::rdx,
        Register::rcx,
    };
    static constexpr std::array<Register, 6> argument_registers_32 = {
        Register::edi,
        Register::r8d,
        Register::r9d,
        Register::esi,
        Register::edx,
        Register::ecx,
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
     * @brief Get the accumulator register for a size, al, ax, eax, or rax
     */
    static constexpr Register get_accumulator_register_from_size(
        Operand_Size size)
    {
        namespace m = matchit;
        return m::match(size)(
            m::pattern | Operand_Size::Qword = [&] { return Register::rax; },
            m::pattern | Operand_Size::Word = [&] { return Register::ax; },
            m::pattern | Operand_Size::Byte = [&] { return Register::al; },
            m::pattern | m::_ = [&] { return Register::eax; });
    }

    /**
     * @brief Get the second operand register of a binary expression, dil, di,
     * edi, or rdi
     */
    static constexpr Register get_second_register_from_size(Operand_Size size)
    {
        namespace m = matchit;
        return m::match(size)(
            m::pattern | Operand_Size::Qword = [&] { return Register::rdi; },
            m::pattern | Operand_Size::Word = [&] { return Register::di; },
            m::pattern | Operand_Size::Byte = [&] { return Register::dil; },
            m::pattern | m::_ = [&] { return Register::edi; });
    }

    /**
     * @brief Get the operand size of a global vector element
     */
    static constexpr Vector_Entry get_size_from_vector_offset(
        assembly::Immediate const& immediate)
    {
        return assembly::get_operand_size_from_typed_rvalue(immediate);
    }
};

} // namespace credence::target::x86_64
