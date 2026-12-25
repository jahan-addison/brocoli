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

#include <credence/util.h> // for AST_Node
#include <easyjson.h>      // for JSON

/****************************************************************************
 *
 * Brocoli language Symbol Table
 *
 * Builds the flat "name -> {type, size?, void?}" symbol map that augur's
 * transformer.py used to build as a side effect of its AST transform, by
 * walking the finished AST_Node tree the parser produces instead. Each union
 * definition, global variable, and global union variable has an entry, and
 * a global union variable the label of its union.
 *
 * Not to be confused with the Symbol_Table template in symbol.h -
 * hoist_symbols builds the program-wide "internal symbols" table handed to
 * expression::transform and the IR, alongside the per-scope Symbol_Table
 * instances.
 *
 * https://github.com/jahan-addison/augur/blob/master/augur/transformer.py
 *
 *****************************************************************************/

namespace credence::language {

util::AST_Node hoist_symbols(util::AST_Node const& program);

void hoist_node(util::AST_Node& table, util::AST_Node const& node);
void hoist_function_definition(util::AST_Node& table,
    util::AST_Node const& node);
void hoist_vector_definition(util::AST_Node& table, util::AST_Node const& node);
void hoist_union_definition(util::AST_Node& table, util::AST_Node const& node);
void hoist_variable_declaration(util::AST_Node& table,
    util::AST_Node const& node);
void hoist_union_declaration(util::AST_Node& table, util::AST_Node const& node);
void hoist_label_statement(util::AST_Node& table, util::AST_Node const& node);
void hoist_lvalue(util::AST_Node& table, util::AST_Node const& node);
void hoist_indirect_lvalue(util::AST_Node& table, util::AST_Node const& node);
void hoist_vector_lvalue(util::AST_Node& table, util::AST_Node const& node);

} // namespace credence::language
