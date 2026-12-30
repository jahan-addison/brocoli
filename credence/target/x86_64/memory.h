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

#include "architecture.h"                       // for Architecture
#include "assembly.h"                           // for Register, Operand_Size
#include "stack.h"                              // for Stack
#include <credence/ir/instruction.h>            // for Instructions_PTR
#include <credence/object/table.h>              // for Object_Table
#include <credence/target/common/accessor.h>    // for Instruction_State
#include <credence/target/common/flags.h>       // for Flag_Accessor
#include <credence/target/common/memory.h>      // for Operand_Type, is_imm...
#include <credence/target/common/stack_frame.h> // for Stack_Frame
#include <credence/target/common/types.h>       // for Storage_T
#include <credence/types.h>                     // for LValue, RValue
#include <cstddef>                              // for size_t
#include <deque>                                // for deque
#include <functional>                           // for function
#include <matchit.h>                            // for PatternPair, pattern
#include <memory>                               // for shared_ptr, make_shared
#include <string>                               // for basic_string, string
#include <utility>                              // for move

/****************************************************************************
 * x86-64 Memory Accessor
 *
 * The Memory_Accessor of the x86-64 target, and the address of each lvalue.
 * A local is on the stack below rbp, a global is relative to rip,
 * and a vector element is an offset in its vector.
 *
 *  Example:
 *
 *    main() {
 *      auto x, arr[5];
 *      extrn value;
 *      x = value;
 *      arr[2] = 42;
 *    }
 *
 *  Becomes:
 *
 *    mov eax, dword ptr [rip + value]   // a global, from rip
 *    mov dword ptr [rbp - 4], eax       // x
 *    mov dword ptr [rbp - 12], 42       // arr[2]
 *
 ****************************************************************************/

/****************************************************************************
 * Register selection table:
 *
 *   rax      = accumulator for expression expansion, return value, and
 *              syscall number
 *   rdi, r8, r9, rsi, rdx, rcx
 *            = arguments to a program function
 *   rdi, rsi, rdx, rcx, r8, r9
 *            = standard library arguments, System V
 *   rdi, rsi, rdx, r10, r8, r9
 *            = syscall arguments
 *   xmm0 - xmm7
 *            = standard library float and double arguments
 *   xmm7     = float and double literal store register
 *   rcx      = address-of register, and shift count in cl
 *   rdx      = dividend high half, and `idiv` remainder
 *   r10      = dereference address register
 *   r11      = right-hand-side scratch register, `idiv` divisor, and
 *              global argument value
 *   r15      = argc, argv address on the stack
 *   rbp      = frame pointer
 *
 *   Locals, parameters, vectors, and vector offsets are always on the
 *   stack below rbp
 *
 *****************************************************************************/

namespace credence::target::x86_64::memory {
class Memory_Accessor;
}

namespace credence::target::x86_64 {

using Register = assembly::Register;
using Directive = assembly::Directive;
using Mnemonic = assembly::Mnemonic;
using Storage = common::Storage_T<assembly::Register>;
using Operator_Symbol = std::string;
using Operand_Size = assembly::Operand_Size;
using Immediate = assembly::Immediate;
using Directives = assembly::Directives;

/**
 * Short-form helpers for matchit predicate pattern matching
 */
// Re-export common predicates from common::memory
using common::memory::is_immediate;
using common::memory::is_parameter;
using common::memory::is_temporary;
using common::memory::is_vector_offset;

namespace memory {

using Operand_Type = common::memory::Operand_Type;

namespace registers {

using general_purpose = std::deque<Register>;

} // namespace registers

using Memory_Access = std::shared_ptr<Memory_Accessor>;
using Stack_Pointer = std::shared_ptr<assembly::Stack>;
using Table_Pointer = std::shared_ptr<object::Object_Table const>;
using Stack_Frame = common::memory::Stack_Frame;

using X8664_Memory_Accessor = common::memory::Memory_Accessor;

/**
 * @brief Get a memory operand's Intel syntax size prefix
 *
 *  Examples:
 *
 *    storage_prefix_from_operand_size(Operand_Size::Dword)   // dword ptr
 *    storage_prefix_from_operand_size(Operand_Size::Qword)   // qword ptr
 */
constexpr std::string storage_prefix_from_operand_size(
    assembly::Operand_Size size)
{
    namespace m = matchit;
    return m::match(size)(
        m::pattern | Operand_Size::Qword = [&] { return "qword ptr"; },
        m::pattern | Operand_Size::Dword = [&] { return "dword ptr"; },
        m::pattern | Operand_Size::Word = [&] { return "word ptr"; },
        m::pattern | Operand_Size::Byte = [&] { return "byte ptr"; },
        m::pattern | m::_ = [&] { return "dword ptr"; });
}

namespace detail {

class Device_Accessor;

using X8664_Address_Accessor =
    common::memory::Address_Accessor<assembly::Register,
        assembly::Stack,
        assembly::Instruction_Pair>;

using Accumulator_Accessor = common::memory::Accumulator_Accessor<Architecture>;

using Instruction_Accessor = common::memory::Instruction_Accessor<Architecture>;

using Vector_Accessor = common::memory::Vector_Accessor<Architecture>;

using Buffer_Accessor = common::memory::Buffer_Accessor;

using Table_Accessor = common::memory::Table_Accessor;

using Register_Accessor = common::memory::Register_Accessor<Architecture>;

using Instruction_State = common::memory::Instruction_State<Register>;

using Operand_Lambda = std::function<bool(RValue)>;

using Flag_Accessor = common::Flag_Accessor;

/**
 * @brief Lvalue address and the instructions that load it
 *
 * A local is its offset below rbp, a global is relative to rip with its
 * size prefix, and a dereference is the address loaded into rax
 *
 *  Example:
 *
 *    x = value;
 *
 *  Becomes, where value is global:
 *
 *    dword ptr [rip + value]
 */
struct Address_Accessor : public X8664_Address_Accessor
{
  public:
    explicit Address_Accessor(Table_Pointer& table,
        X8664_Address_Accessor::Stack_Pointer_Type& stack,
        Flag_Accessor& flag_accessor,
        Vector_Accessor& vector_accessor,
        Device_Accessor& device_accessor,
        Stack_Frame& stack_frame)
        : X8664_Address_Accessor(table, stack, flag_accessor, stack_frame)
        , vector_accessor_(vector_accessor)
        , device_accessor_(device_accessor)
    {
    }
    bool is_qword_storage_size(assembly::Storage const& storage) const;

    Address_Accessor::Address get_lvalue_address_and_insertion_instructions(
        LValue const& lvalue,
        std::size_t instruction_index,
        bool use_prefix = true);

  private:
    Vector_Accessor& vector_accessor_;
    Device_Accessor& device_accessor_;
};

/**
 * @brief Storage device of each local in the function
 *
 * Every x86-64 local is on the stack below rbp, where a pointer is an aligned
 * quadword and any other local is its type's size. The devices are reset at
 * each `BeginFunc`
 *
 *  Example:
 *
 *    LOCL x;
 *    LOCL *p;
 *
 *  Becomes:
 *
 *    x  -> [rbp - 4]
 *    p  -> [rbp - 16]
 */
class Device_Accessor
{
  public:
    using Device = Storage;

  public:
    Device_Accessor(Table_Pointer& table,
        Stack_Frame& stack_frame,
        Stack_Pointer& stack)
        : table_(table)
        , stack_frame_(stack_frame)
        , stack_(stack)
    {
    }

  public:
    void reset_storage_devices() { stack_->clear(); }
    bool is_lvalue_allocated_in_memory(LValue const& lvalue)
    {
        return stack_->is_allocated(lvalue);
    }
    Device get_device_by_lvalue(LValue const& lvalue)
    {
        return stack_->get(lvalue).first;
    }
    Operand_Size get_word_size_from_lvalue(LValue const& lvalue)
    {
        return stack_->get(lvalue).second;
    }

  public:
    void insert_lvalue_to_device(LValue const& lvalue);
    void insert_pointer_to_device(LValue const& lvalue);

  private:
    Table_Pointer& table_;
    Stack_Frame& stack_frame_;
    Stack_Pointer& stack_;
};

} // namespace detail

using Instruction_Pointer = std::shared_ptr<detail::Instruction_Accessor>;

/**
 * @brief x86-64 Memory_Accessor, a Layered Aggregate
 *
 * The inserters, visitor, and emitter share one Memory_Accessor. Its layers are
 * private and declared in dependency order, with the device below the address,
 * and each is reached through its role, such as `ir()`, `devices()`, or
 * `state()`
 */
class Memory_Accessor final : public X8664_Memory_Accessor
{
  public:
    Memory_Accessor() = delete;

    Memory_Accessor(Memory_Accessor const&) = delete;
    Memory_Accessor& operator=(Memory_Accessor const&) = delete;
    Memory_Accessor(Memory_Accessor&&) = delete;
    Memory_Accessor& operator=(Memory_Accessor&&) = delete;

    explicit Memory_Accessor(Table_Pointer table,
        ir::Instructions_PTR instructions,
        Stack_Pointer stack_pointer)
        : X8664_Memory_Accessor(table)
        , table_(std::move(table))
        , instructions_(std::move(instructions))
        , stack_(std::move(stack_pointer))
    {
    }

  public:
    /**
     * @brief Get each private layer by its role
     */
    detail::Instruction_State& state() { return state_; }
    detail::Table_Accessor& ir() { return table_accessor_; }
    detail::Flag_Accessor& flags() { return flag_accessor_; }
    detail::Register_Accessor& registers() { return register_accessor_; }
    detail::Accumulator_Accessor& accumulator()
    {
        return accumulator_accessor_;
    }
    detail::Vector_Accessor& vectors() { return vector_accessor_; }
    detail::Address_Accessor& addresses() { return address_accessor_; }
    detail::Address_Accessor const& addresses() const
    {
        return address_accessor_;
    }
    detail::Device_Accessor& devices() { return device_accessor_; }
    detail::Buffer_Accessor& buffers() { return buffer_accessor_; }
    Instruction_Pointer& instructions() { return instruction_accessor_; }
    Stack_Pointer& stack() { return stack_; }

  private:
    Table_Pointer table_;
    ir::Instructions_PTR instructions_;
    Stack_Pointer stack_;

  private:
    detail::Instruction_State state_{ Architecture::empty_register };
    detail::Flag_Accessor flag_accessor_{};
    detail::Table_Accessor table_accessor_{ table_, instructions_ };
    detail::Buffer_Accessor buffer_accessor_{ table_ };
    detail::Accumulator_Accessor accumulator_accessor_{ state_ };
    detail::Vector_Accessor vector_accessor_{ table_, get_frame_in_memory() };
    detail::Register_Accessor register_accessor_{};
    detail::Device_Accessor device_accessor_{ table_,
        get_frame_in_memory(),
        stack_ };
    detail::Address_Accessor address_accessor_{ table_,
        stack_,
        flag_accessor_,
        vector_accessor_,
        device_accessor_,
        get_frame_in_memory() };
    Instruction_Pointer instruction_accessor_{
        std::make_shared<detail::Instruction_Accessor>()
    };
};

static_assert(common::memory::Memory_Accessor_T<Memory_Accessor>);

} // namespace memory

} // namespace x86_64