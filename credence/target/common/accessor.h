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

#include "flags.h"                   // for Flag_Accessor
#include "stack_frame.h"             // for Stack_Frame, Locals
#include "types.h"                   // for RValue, LValue, Table_Pointer
#include <concepts>                  // for same_as
#include <credence/error.h>          // for throw_compiletime_error
#include <credence/ir/instruction.h> // for Instructions, Instructions_PTR
#include <credence/map.h>            // for Ordered_Map
#include <credence/object/table.h>   // for Object_Table
#include <credence/object/vector.h>  // for Vector
#include <credence/types.h>          // for from_lvalue_offset, get_type_fr...
#include <credence/util.h>           // for PURE, overload
#include <cstddef>                   // for size_t
#include <deque>                     // for deque
#include <fmt/format.h>              // for format
#include <memory>                    // for unique_ptr, shared_ptr
#include <optional>                  // for optional
#include <source_location>           // for source_location
#include <string>                    // for basic_string, char_traits
#include <string_view>               // for basic_string_view, string_view
#include <utility>                   // for pair, exchange
#include <variant>                   // for monostate, visit

namespace credence::object {
class Function;
} // namespace credence::object

/****************************************************************************
 * Memory Accessors
 *
 * The platform-agnostic layers of the Memory_Accessor, a Layered Aggregate
 * written once for every target. It owns its layers as private members wired
 * in declaration order, so each depends only on the layers declared before it,
 * and an inserter reaches each layer through its role, such as `ir()` or
 * `buffers()`, and never through another layer. A target supplies its
 * Architecture, its device layer, and its address layer.
 *
 *  Example:
 *
 *    main() {
 *      auto x;
 *      x = 5;
 *      print("hello");
 *    }
 *
 *  Becomes, on arm64:
 *
 *    ldr w10, [sp, #16]               // x is on the stack of the device
 *    mov w10, #5
 *    str w10, [sp, #16]
 *    adrp x0, ._L_str1__@PAGE         // the label of the buffer accessor
 *    add x0, x0, ._L_str1__@PAGEOFF
 *    mov w1, #5                       // the size of the buffer accessor
 *    bl _print
 *
 ****************************************************************************/

namespace credence::target::common::memory {

/**
 * @brief Compile-time registers and operand sizes of a target, such as
 * `arm64::Architecture`, that the common memory layers read
 *
 *  Examples:
 *
 *    Architecture::get_accumulator_register_from_size(size)   // x8 or rax
 *    Architecture::get_second_register_from_size(size)        // x6 or rdi
 */
template<typename T>
concept Architecture_T =
    requires(Immediate const& immediate, typename T::Operand_Size size) {
        requires Enum_T<typename T::Register>;
        requires Stack_T<typename T::Stack>;
        requires Deque_T<typename T::Instructions>;
        typename T::Vector_Entry;
        { T::empty_register } -> std::convertible_to<typename T::Register>;
        { T::operand_size_64 } -> std::convertible_to<typename T::Operand_Size>;
        {
            T::argument_registers_64.at(0)
        } -> std::convertible_to<typename T::Register>;
        {
            T::argument_registers_32.at(0)
        } -> std::convertible_to<typename T::Register>;
        {
            T::get_operand_size_from_immediate(immediate)
        } -> std::same_as<typename T::Operand_Size>;
        {
            T::get_accumulator_register_from_size(size)
        } -> std::same_as<typename T::Register>;
        {
            T::get_second_register_from_size(size)
        } -> std::same_as<typename T::Register>;
        {
            T::get_size_from_vector_offset(immediate)
        } -> std::same_as<typename T::Vector_Entry>;
    };

/**
 * @brief Storage device layer below the address, where each target decides if a
 * local is a register or a stack address, reset at each `BeginFunc`
 *
 *  Example:
 *
 *    accessor_->devices().insert_lvalue_to_device("x");
 *    accessor_->devices().get_device_by_lvalue("x");   // w9 or [rbp - 4]
 */
template<typename T>
concept Device_Accessor_T = requires(T& devices, LValue const& lvalue) {
    devices.reset_storage_devices();
    devices.insert_lvalue_to_device(lvalue);
    { devices.is_lvalue_allocated_in_memory(lvalue) } -> std::same_as<bool>;
    devices.get_device_by_lvalue(lvalue);
    devices.get_word_size_from_lvalue(lvalue);
};

/**
 * @brief Roles of a target's Memory_Accessor, each handing out one private
 * layer, so an inserter reaches a layer only through its role
 *
 * Note: Each target's `devices()` satisfies Device_Accessor_T
 *
 *  Example:
 *
 *    accessor_->buffers().insert_string_literal(rvalue, label);
 */
template<typename T>
concept Memory_Accessor_T = requires(T& accessor) {
    { accessor.get_frame_in_memory() } -> std::same_as<Stack_Frame&>;
    { accessor.devices() } -> Device_Accessor_T;
    accessor.state();
    accessor.ir();
    accessor.flags();
    accessor.registers();
    accessor.accumulator();
    accessor.vectors();
    accessor.addresses();
    accessor.buffers();
    accessor.instructions();
    accessor.stack();
};

template<Memory_Accessor_T Accessor>
using Memory_Access = std::shared_ptr<Accessor>;

/**
 * @brief State an inserter passes to a later IR instruction
 *
 *  * the signal register, which holds a value for the next lvalue that reads
 *    it, such as a syscall result. Taking it resets it to the target's empty
 *    register
 *
 *  * the held temporary, and its register after the instruction that evaluates
 *    it, valid until the next instruction
 *
 *  * the relational jump, set when a relational expression inserted the next
 *    `IF`'s conditional jump
 *
 *  * the address assignment, set while an address-of expression is stored to
 *    an lvalue
 */
template<Enum_T Register>
class Instruction_State
{
  public:
    using Held_Temporary = std::optional<std::pair<LValue, Register>>;

  public:
    explicit Instruction_State(Register empty_register)
        : empty_register_(empty_register)
        , signal_register_(empty_register)
    {
    }

  public:
    void set_signal_register(Register signal) { signal_register_ = signal; }
    Register get_signal_register() const { return signal_register_; }
    bool has_signal_register() const
    {
        return signal_register_ != empty_register_;
    }
    Register take_signal_register()
    {
        return std::exchange(signal_register_, empty_register_);
    }

  public:
    void hold_temporary(LValue const& temporary, Register storage)
    {
        held_temporary_ = { temporary, storage };
    }
    Held_Temporary const& get_held_temporary() const { return held_temporary_; }
    void release_held_temporary() { held_temporary_.reset(); }

  public:
    void set_relational_jump() { relational_jump_ = true; }
    bool take_relational_jump()
    {
        return std::exchange(relational_jump_, false);
    }

  public:
    void set_address_assignment() { address_assignment_ = true; }
    bool take_address_assignment()
    {
        return std::exchange(address_assignment_, false);
    }

  private:
    Register empty_register_;
    Register signal_register_;
    Held_Temporary held_temporary_{};
    bool relational_jump_{ false };
    bool address_assignment_{ false };
};

/**
 * @brief Compile-time buffer sizes and data section literals
 *
 * A buffer argument to a library call or syscall, such as a `print` or
 * `write(2)` string, has its length passed in a register, known at compile time
 * from the object table. The last `read(2)` length is saved for the buffer it
 * filled.
 *
 * String, float, and double literals are emitted once in the data section,
 * and each literal is mapped to its label so every use loads the same
 * address.
 *
 *  Example:
 *
 *    x = "hello";
 *    print(x);
 *
 *  Becomes:
 *
 *    ._L_str1__:
 *        .asciz "hello"
 *
 *    get_string_address_offset("\"hello\"")   // ._L_str1__
 *    get_size_of_string_lvalue_buffer_address("x", frame)   // 5
 */
class Buffer_Accessor
{
  public:
    explicit Buffer_Accessor(Table_Pointer& table);
    ~Buffer_Accessor();

    Buffer_Accessor(const Buffer_Accessor&) = delete;
    Buffer_Accessor& operator=(const Buffer_Accessor&) = delete;

    Size get_size_of_string_lvalue_buffer_address(LValue const& lvalue,
        Stack_Frame const& stack_frame);

    void set_buffer_size_from_syscall(std::string_view routine,
        memory::Locals& argument_stack);

    bool has_read_bytes();

    std::size_t read_bytes();
    void insert_string_literal(RValue const& key, Label const& asciz_address);
    void insert_float_literal(RValue const& key, Label const& floatz_address);
    void insert_double_literal(RValue const& key, Label const& doublez_address);
    RValue get_string_address_offset(RValue const& string);

    RValue get_float_address_offset(RValue const& string);
    RValue get_double_address_offset(RValue const& string);
    bool is_allocated_string(RValue const& rvalue);
    bool is_allocated_float(RValue const& rvalue);
    bool is_allocated_double(RValue const& rvalue);

    std::size_t* get_constant_size_index();
    void set_constant_size_index(std::size_t index);

  private:
    Size get_size_in_local_address(LValue const& lvalue,
        Stack_Frame const& stack_frame);
    Size get_size_of_return_string(Stack_Frame const& stack_frame);

  private:
    struct impl;

    std::unique_ptr<impl> pimpl;
};

/**
 * @brief Access to the object table and the IR instruction under translation
 *
 * The visitor sets each IR instruction's index before it is translated, and the
 * inserters look behind and ahead of it. An inserter may emit different
 * instructions when the next IR instruction is an assignment or a temporary,
 * such as an address-of expression stored to a local.
 */
struct Table_Accessor
{
    Table_Accessor() = delete;
    explicit Table_Accessor(Table_Pointer& table,
        ir::Instructions_PTR& instructions);
    ~Table_Accessor();

    Table_Accessor(const Table_Accessor&) = delete;
    Table_Accessor& operator=(const Table_Accessor&) = delete;

    void set_ir_iterator_index(unsigned int index_);
    LValue get_last_lvalue_assignment(unsigned int index_,
        object::Function const& stack_frame);
    bool is_ir_instruction_temporary();
    LValue get_ir_instruction_lvalue();
    bool last_ir_instruction_is_assignment();
    bool next_ir_instruction_is_assignment();
    bool next_ir_instruction_is_temporary();

    Table_Pointer& get_table();
    const Table_Pointer& get_table() const;
    ir::Instructions& get_ir_instructions();
    unsigned int get_index() const;

  private:
    struct impl;

    std::unique_ptr<impl> pimpl;
};

/**
 * @brief A target's machine code instructions
 *
 * The inserters append to it in order, and the emitter writes it to the
 * text section after the function epilogues and labels are resolved.
 */
template<Architecture_T Architecture>
struct Instruction_Accessor
{
    using T = typename Architecture::Instructions;

    T& get_instructions() { return instructions_; }

    auto push(T& instruction) { instructions_.emplace_back(instruction); }

    auto begin() { return instructions_.begin(); }
    auto end() { return instructions_.end(); }
    auto begin() const { return instructions_.begin(); }
    auto end() const { return instructions_.end(); }

    std::size_t size() { return instructions_.size(); }

  private:
    T instructions_{};
};

template<Architecture_T Architecture>
struct Union_Accessor
{
  public:
    using Entry_Size = typename Architecture::Vector_Entry;

  public:
    explicit Union_Accessor(Table_Pointer& table, Stack_Frame& stack_frame)
        : table_(table)
        , stack_frame_(stack_frame)
    {
    }

  public:
    using Entry_Pair = std::pair<object::Vector::Address, Entry_Size>;
    using Offsets = Ordered_Map<Label, object::Vector::Address>;

  public:
    Entry_Pair get_tag_offset_address(LValue const& lvalue,
        RValue const& offset);

  protected:
    Table_Pointer& table_;
    Stack_Frame& stack_frame_;

  private:
    Ordered_Map<Label, Offsets> offsets_{};
};

/**
 * @brief Global vector element offset and size
 *
 * A global vector is in the data section, so an element is the vector's address
 * plus its offset. The index is an integer literal or a local with a value
 * known at compile time, and an index out of range is a compile-time error.
 *
 *  Example:
 *
 *    mess [3] "too bad", "tough luck", "that sucks";
 *    x = mess[1];
 *
 *  Becomes:
 *
 *    get_offset_address("mess[1]", "1")   // (8, Doubleword)
 */
template<Architecture_T Architecture>
class Vector_Accessor
{
  public:
    using Entry_Size = typename Architecture::Vector_Entry;

  public:
    explicit Vector_Accessor(Table_Pointer& table, Stack_Frame& stack_frame)
        : table_(table)
        , stack_frame_(stack_frame)
    {
    }

  public:
    using Entry_Pair = std::pair<object::Vector::Address, Entry_Size>;
    using Offsets = Ordered_Map<Label, object::Vector::Address>;

    Entry_Pair get_offset_address(LValue const& lvalue, RValue const& offset);

  private:
    Entry_Pair get_offset_from_hoisted_symbols(LValue const& vector,
        RValue const& offset);
    Entry_Pair get_offset_from_integer_rvalue(LValue const& vector,
        RValue const& offset);
    Entry_Pair get_offset_from_trivial_vector(LValue const& vector);

  public:
    /**
     * @brief Set a global vector element's data section offset, as the emitter
     * lays out the data section
     */
    void set_address_offset(Label const& vector,
        Label const& index,
        object::Vector::Address address)
    {
        offsets_[vector].insert(index, address);
    }

  protected:
    Table_Pointer& table_;
    Stack_Frame& stack_frame_;

  private:
    Ordered_Map<Label, Offsets> offsets_{};
};

/**
 * @brief Accumulator register selection for an operand
 *
 * The accumulator holds an expression's value, as wide as the operand it is
 * loaded from: a word register for an `int`, a doubleword register for a
 * pointer or `long`.
 *
 *  Example:
 *
 *    get_accumulator_register_from_storage(Immediate{ "5", "int", 4 })
 *    // w8 on arm64, eax on x86-64
 */
template<Architecture_T Architecture>
struct Accumulator_Accessor
{
    using Register = typename Architecture::Register;
    using Operand_Size = typename Architecture::Operand_Size;
    using Stack = typename Architecture::Stack;

    explicit Accumulator_Accessor(Instruction_State<Register>& state)
        : state_(state)
    {
    }

    /**
     * @brief Get the accumulator register from storage
     *
     * An empty storage is the first register of the target, and a register
     * storage is that register
     */
    constexpr Register get_accumulator_register_from_storage(
        Storage_T<Register> const& storage,
        Stack_Pointer<Stack>& stack)
    {
        Register accumulator{};
        std::visit(
            util::overload{ [&](std::monostate) {
                               accumulator = get_first_of_enum_t<Register>();
                           },
                [&](Stack_Offset const& offset) {
                    auto size = stack->get(offset).second;
                    accumulator = get_accumulator_register_from_size(size);
                },
                [&](Register const& device) { accumulator = device; },
                [&](Immediate const& immediate) {
                    auto size = Architecture::get_operand_size_from_immediate(
                        immediate);
                    accumulator = get_accumulator_register_from_size(size);
                } },
            storage);
        return accumulator;
    }

    /**
     * @brief Get the accumulator register for a size
     *
     * A signal register is returned once instead of the accumulator
     */
    constexpr Register get_accumulator_register_from_size(Operand_Size size)
    {
        if (state_.has_signal_register())
            return state_.take_signal_register();
        return Architecture::get_accumulator_register_from_size(size);
    }

  protected:
    Instruction_State<Register>& state_;
};

/**
 * @brief Address resolution of lvalues on the stack and in the data section
 *
 * Each target derives the lvalue address and insertion instructions from it,
 * the instructions that load a vector element, a dereference, or a stack
 * local into a register before it is used.
 */
template<Enum_T Registers, Stack_T Stack, Pair_T Address_Result>
class Address_Accessor
{
  public:
    explicit Address_Accessor(Table_Pointer& table,
        Stack_Pointer<Stack>& stack,
        Flag_Accessor& flag_accessor,
        Stack_Frame& stack_frame)
        : table_(table)
        , stack_(stack)
        , flag_accessor_(flag_accessor)
        , stack_frame_(stack_frame)
    {
    }

    using Stack_Pointer_Type = Stack_Pointer<Stack>;
    using Address = Address_Result;
    using Storage = Storage_T<Registers>;

    /**
     * @brief Check the type of the value an lvalue holds
     *
     * An lvalue not in the object table is not the type, such as a
     * temporary or a register argument
     *
     *  Examples:
     *
     *    is_lvalue_storage_type("x", "string")   // true, x = "hello"
     *    is_lvalue_storage_type("_t1", "int")    // false
     */
    bool is_lvalue_storage_type(LValue const& lvalue,
        std::string_view type_check)
    {
        try {
            auto& frame = stack_frame_.get_stack_frame();
            return type::get_type_from_typed_rvalue(
                       type::get_typed_rvalue_as_string(
                           table_->get_rvalue_at_lvalue_object_storage(
                               lvalue, frame))) == type_check;
        } catch (...) {
            return false;
        }
    }

  protected:
    // a global vector is a pointer in the object table's globals
    Operand_Lambda is_vector = [&](RValue const& rvalue) {
        return table_->vector_contains(
            type::from_lvalue_offset(rvalue), stack_frame_.get_stack_frame());
    };
    Operand_Lambda is_global_vector = [&](RValue const& rvalue) {
        auto rvalue_reference = type::from_lvalue_offset(rvalue);
        return table_->is_global_vector(rvalue_reference);
    };

  protected:
    Table_Pointer& table_;
    Stack_Pointer<Stack>& stack_;
    Flag_Accessor& flag_accessor_;
    Stack_Frame& stack_frame_;
};

/**
 * @brief Argument registers for a call, from the target's architecture
 *
 * Each argument of a call takes the next register of its size, or a stack
 * location when none is left, and the registers are reset after the call. A
 * register of each size is taken together, since the doubleword and word lists
 * are the same registers.
 *
 *  Examples:
 *
 *    get_argument_register_at(0, Operand_Size::Doubleword)   // x0 on arm64
 *    get_argument_register_at(1, Operand_Size::Dword)        // r8d on x86-64
 */
template<Architecture_T Architecture>
class Register_Accessor
{
  public:
    using Register = typename Architecture::Register;
    using Operand_Size = typename Architecture::Operand_Size;
    using Stack = typename Architecture::Stack;
    using available_registers = std::deque<Register>;

  public:
    Register_Accessor() { reset_available_registers(); }

    /**
     * @brief Take the next argument register for a size, or a stack location
     * when none is left
     */
    Storage_T<Register> get_available_register(Operand_Size size,
        Stack_Pointer<Stack>& stack)
    {
        if (registers_64_.empty() or registers_32_.empty())
            return stack->allocate(size);
        Storage_T<Register> storage = size == Architecture::operand_size_64
                                          ? registers_64_.front()
                                          : registers_32_.front();
        registers_64_.pop_front();
        registers_32_.pop_front();
        return storage;
    }

    /**
     * @brief Get the argument register of a size at a function parameter's
     * index
     */
    static constexpr Register get_argument_register_at(std::size_t index,
        Operand_Size size)
    {
        return size == Architecture::operand_size_64
                   ? Architecture::argument_registers_64.at(index)
                   : Architecture::argument_registers_32.at(index);
    }

    void reset_available_registers()
    {
        registers_64_.assign(Architecture::argument_registers_64.begin(),
            Architecture::argument_registers_64.end());
        registers_32_.assign(Architecture::argument_registers_32.begin(),
            Architecture::argument_registers_32.end());
    }

  private:
    available_registers registers_64_{};
    available_registers registers_32_{};
};

/**
 * @brief Check that each function's parameters fit in the argument registers
 *
 * Note: A parameter past the last argument register is a compile error, since
 * no argument is passed on the stack
 */
template<Architecture_T Architecture>
void check_parameter_count(object::Object_Table const& table)
{
    constexpr auto limit = Architecture::argument_registers_64.size();
    for (auto const& [name, function] : table.get_functions()) {
        auto count = function.get().parameters.size();
        if (count > limit)
            throw_compiletime_error(
                fmt::format(
                    "invalid parameter count '{}', expected at most '{}'",
                    count,
                    limit),
                name,
                std::source_location::current(),
                "function",
                name);
    }
}

/**
 * @brief Layered Aggregate of a target's memory layers, shared by the
 * inserters, visitor, and emitter
 *
 * The layers are private and declared in dependency order, with the device
 * below the address, and each is reached through its role, such as `ir()`,
 * `devices()`, or `state()`. A target supplies its Architecture, its device
 * layer, and its address layer, and each of the two takes every layer it may
 * read
 *
 *  Example:
 *
 *    using Memory_Accessor = common::memory::Memory_Accessor<Architecture,
 *        detail::Device_Accessor,
 *        detail::Address_Accessor>;
 */
template<Architecture_T Architecture, typename Devices, typename Addresses>
class Memory_Accessor
{
  public:
    using Register = typename Architecture::Register;
    using Stack_Pointer = std::shared_ptr<typename Architecture::Stack>;
    using Instruction_Pointer =
        std::shared_ptr<Instruction_Accessor<Architecture>>;

  public:
    Memory_Accessor() = delete;
    Memory_Accessor(Memory_Accessor const&) = delete;
    Memory_Accessor& operator=(Memory_Accessor const&) = delete;
    Memory_Accessor(Memory_Accessor&&) = delete;
    Memory_Accessor& operator=(Memory_Accessor&&) = delete;
    ~Memory_Accessor() = default;

    explicit Memory_Accessor(Table_Pointer table,
        ir::Instructions_PTR instructions,
        Stack_Pointer stack)
        : table_(std::move(table))
        , instructions_(std::move(instructions))
        , stack_(std::move(stack))
    {
    }

  public:
    Stack_Frame& get_frame_in_memory() { return stack_frame_; }
    Stack_Frame const& get_frame_in_memory() const { return stack_frame_; }

  public:
    /**
     * @brief Get each private layer by its role
     */
    Instruction_State<Register>& state() { return state_; }
    Table_Accessor& ir() { return table_accessor_; }
    Flag_Accessor& flags() { return flag_accessor_; }
    Buffer_Accessor& buffers() { return buffer_accessor_; }
    Accumulator_Accessor<Architecture>& accumulator()
    {
        return accumulator_accessor_;
    }
    Vector_Accessor<Architecture>& vectors() { return vector_accessor_; }
    Register_Accessor<Architecture>& registers() { return register_accessor_; }
    Devices& devices() { return device_accessor_; }
    Addresses& addresses() { return address_accessor_; }
    Addresses const& addresses() const { return address_accessor_; }
    Instruction_Pointer& instructions() { return instruction_accessor_; }
    Stack_Pointer& stack() { return stack_; }

  private:
    Table_Pointer table_;
    ir::Instructions_PTR instructions_;
    Stack_Pointer stack_;
    Stack_Frame stack_frame_{ table_ };

  private:
    Instruction_State<Register> state_{ Architecture::empty_register };
    Flag_Accessor flag_accessor_{};
    Table_Accessor table_accessor_{ table_, instructions_ };
    Buffer_Accessor buffer_accessor_{ table_ };
    Accumulator_Accessor<Architecture> accumulator_accessor_{ state_ };
    Vector_Accessor<Architecture> vector_accessor_{ table_, stack_frame_ };
    Register_Accessor<Architecture> register_accessor_{};
    Devices device_accessor_{ table_, table_accessor_, stack_frame_, stack_ };
    Addresses address_accessor_{ table_,
        stack_,
        flag_accessor_,
        vector_accessor_,
        device_accessor_,
        state_,
        stack_frame_ };
    Instruction_Pointer instruction_accessor_{
        std::make_shared<Instruction_Accessor<Architecture>>()
    };
};

} // namespace credence::target::common::memory