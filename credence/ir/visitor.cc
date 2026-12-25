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

#include <credence/ir/visitor.h>

#include <credence/error.h>                    // for credence_assert
#include <credence/ir/assignment/assignment.h> // for is_single_typed_rvalue
#include <credence/ir/instruction.h>           // for Instruction, Quadruple
#include <credence/object/table.h>             // for Object_Table, Function
#include <credence/types.h> // for get_label_as_human_readable
#include <credence/util.h>  // for str_trim_ws
#include <string>           // for basic_string, string
#include <tuple>            // for get

/****************************************************************************
 * Frame Visitor
 *
 * The IR visitor that records each function's frame in the object table, and
 * inserts each assignment with its handler.
 *
 *  Example:
 *
 *    __add(x,y):
 *     BeginFunc ;
 *      _t2 = x + y;
 *      RET _t2;
 *    _L1:
 *      LEAVE;
 *     EndFunc ;
 *
 *  Becomes:
 *
 *    from_label_ita        // __add(x,y):
 *    from_func_start_ita   // functions["add"]
 *    from_mov_ita          // _t2 = x + y, by its assignment handler
 *    from_return_ita       // ret: (_t2, x + y)
 *    from_label_ita        // labels: {_L1}
 *    from_leave_ita
 *    from_func_end_ita
 *
 ****************************************************************************/

namespace credence::ir {

/**
 * @brief Set function definition label as current frame stack,
 *  Set instruction address location on the frame
 */
void Frame_Visitor::from_func_start_ita(Label const& label)
{
    Label human_label = type::get_label_as_human_readable(label);
    auto& frame = objects_->get_stack_frame(human_label);
    frame.address_location[0] = instruction_index + 1;
    frame_symbol_ = human_label;
}

/**
 * @brief End of function, reset stack frame
 */
void Frame_Visitor::from_func_end_ita(Quadruple const&)
{
    if (is_stack_frame())
        get_stack_frame().address_location[1] = instruction_index - 1;

    frame_symbol_.clear();
}

/**
 * @brief Add a label to the current frame from a LABEL instruction
 */
void Frame_Visitor::from_label_ita(Quadruple const& instruction)
{
    Label label = std::get<1>(instruction);
    if (is_stack_frame()) {
        auto& frame = get_stack_frame();
        frame.labels.emplace(label);
    }
}

/**
 * @brief Insert table entry from locl (auto) instruction
 */
void Frame_Visitor::from_locl_ita(Quadruple const& instruction)
{
    using std::get;
    auto label = get<1>(instruction);
    auto& frame = get_stack_frame();

    // a local union declaration
    if (!get<2>(instruction).empty())
        frame.union_locals.insert(
            label, object::Union_Variable{ get<2>(instruction) });

    if (label.starts_with('*'))
        frame.locals.set_symbol_by_name(label.substr(1), "NULL");
    else
        frame.locals.set_symbol_by_name(label, type::NULL_RVALUE_LITERAL);
}

/**
 * @brief Insert table entry from globl (extrn) instruction
 */
void Frame_Visitor::from_globl_ita(Quadruple const& instruction)
{
    auto const& label = std::get<1>(instruction);
    auto& frame = get_stack_frame();
    // a global union variable's record is in the union globals
    frame.locals.set_symbol_by_name(label, type::NULL_RVALUE_LITERAL);
}

/**
 * @brief Push an RValue operand to the symbolic frame stack
 */
void Frame_Visitor::from_push_ita(Quadruple const& instruction)
{
    RValue operand = std::get<1>(instruction);
    auto& frame = get_stack_frame();
    if (is_stack_frame()) {
        stack_.emplace_back(frame.temporary.at(operand));
    }
}

/**
 * @brief Pop off the top of the symbolic frame stack based on operand size
 */
void Frame_Visitor::from_pop_ita(Quadruple const& instruction)
{
    auto operand = std::stoul(std::get<1>(instruction));
    auto pop_size = operand / sizeof(void*);
    credence_assert(pop_size <= stack_.size());
}

/**
 * @brief Set return rvalue on the current stack frame in the table
 *
 * The last return statement of a function is its return value for callers
 */
void Frame_Visitor::from_return_ita(Quadruple const& instruction)
{
    auto return_rvalue = util::str_trim_ws(std::get<1>(instruction));
    auto& frame = get_stack_frame();
    // a returned literal, such as a string, is a data section literal
    if (assignment::is_single_typed_rvalue(return_rvalue))
        objects_->data().insert(
            type::get_typed_rvalue_from_string(return_rvalue));
    objects_->set_stack_frame_return_value(return_rvalue, frame, stack_);
}

} // namespace credence::ir
