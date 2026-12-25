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

#include "types.h"

/****************************************************************************
 * Common Types
 *
 * The templates and concepts of a target's instructions and storage. A
 * target instantiates them with its mnemonic and register enumerations.
 *
 *  Example:
 *
 *    using Instruction = Instruction_T<Mnemonic, Register>;
 *    using Storage = Storage_T<Register>;
 *
 *  Becomes, on arm64:
 *
 *    std::variant<Label,
 *        std::tuple<Mnemonic, Storage, Storage>,            // mov w8, w9
 *        std::tuple<Mnemonic, Storage, Storage, Storage>>   // add w8, w8, w7
 *
 ****************************************************************************/

namespace credence::target::common::detail {

struct base_stack_pointer::impl
{
    using Offset = Stack_Offset;
};

base_stack_pointer::base_stack_pointer()
    : pimpl{ std::make_unique<impl>() }
{
}
base_stack_pointer::~base_stack_pointer() = default;
base_stack_pointer::base_stack_pointer(base_stack_pointer&&) noexcept = default;
base_stack_pointer& base_stack_pointer::operator=(
    base_stack_pointer&&) noexcept = default;

} // namespace credence::target::common::detail
