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

#include "hoisting.h"

#include <easyjson.h> // for JSON
#include <matchit.h>  // for match, pattern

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

namespace m = matchit;

namespace {

/**
 * @brief Create a function_definition entry and whether it returns a value
 */
void hoist_function_definition(util::AST_Node& table,
    util::AST_Node const& node)
{
    auto name = node["root"].to_string();
    auto body = node["right"]["left"].to_deque();

    table[name] = util::AST::object();
    auto& entry = table[name];
    entry["type"] = "function_definition";
    // "void" is false when the body ends in a return, and absent otherwise
    if (body.size() > 0 && body.back()["root"].to_string() == "return")
        entry["void"] = false;
}

/**
 * @brief Create a vector_definition entry and its size, if given
 */
void hoist_vector_definition(util::AST_Node& table, util::AST_Node const& node)
{
    auto name = node["root"].to_string();
    table[name] = util::AST::object();
    auto& entry = table[name];
    entry["type"] = "vector_definition";
    if (node.has_key("left"))
        entry["size"] = node["left"]["root"].to_int();
}

/**
 * @brief Create a union_definition entry
 */
void hoist_union_definition(util::AST_Node& table, util::AST_Node const& node)
{
    auto name = node["root"].to_string();
    table[name] = util::AST::object();
    auto& entry = table[name];
    entry["type"] = "union_definition";
}

/**
 * @brief Create a variable_declaration entry
 */
void hoist_variable_declaration(util::AST_Node& table,
    util::AST_Node const& node)
{
    auto name = node["left"].to_string();
    table[name] = util::AST::object();
    table[name]["type"] = "variable_declaration";
}

/**
 * @brief Create a union_declaration entry for each global union variable
 *
 *  Example:
 *
 *    union data_t k, j;
 *
 *  Becomes:
 *
 *    k -> { type: union_declaration, union: data_t }
 *    j -> { type: union_declaration, union: data_t }
 */
void hoist_union_declaration(util::AST_Node& table, util::AST_Node const& node)
{
    auto label = node["left"].to_string();
    for (auto& ident : node["right"].array_range()) {
        auto name = ident["root"].to_string();
        table[name] = util::AST::object();
        table[name]["type"] = "union_declaration";
        table[name]["union"] = label;
    }
}

/**
 * @brief Create a label entry
 */
void hoist_label_statement(util::AST_Node& table, util::AST_Node const& node)
{
    auto name = node["left"].to_deque().front().to_string();
    table[name] = util::AST::object();
    table[name]["type"] = "label";
}

/**
 * @brief Create a plain lvalue entry the first time a name is referenced
 */
void hoist_lvalue(util::AST_Node& table, util::AST_Node const& node)
{
    auto name = node["root"].to_string();
    if (!table.has_key(name)) {
        table[name] = util::AST::object();
        table[name]["type"] = "lvalue";
    }
}

/**
 * @brief Resolve a simple lvalue operand's entry to indirect_lvalue
 */
void hoist_indirect_lvalue(util::AST_Node& table, util::AST_Node const& node)
{
    auto operand = node["left"];
    if (operand["root"].JSON_type() != util::AST_Node::Class::String)
        return;
    auto name = operand["root"].to_string();
    if (table.has_key(name))
        table[name]["type"] = "indirect_lvalue";
}

/**
 * @brief Resolve a vector base name's entry to vector_lvalue and its size
 *
 * parser::parse_lvalue collapses a vector's base identifier into a plain
 * string, so unlike indirect_lvalue there is no separate lvalue node left
 * in the tree to have already seeded this entry.
 */
void hoist_vector_lvalue(util::AST_Node& table, util::AST_Node const& node)
{
    auto name = node["root"].to_string();
    if (!table.has_key(name)) {
        table[name] = util::AST::object();
        table[name]["type"] = "lvalue";
    }
    auto& entry = table[name];
    entry["type"] = "vector_lvalue";

    auto index = node["left"]["root"];
    if (index.JSON_type() == util::AST_Node::Class::Integral &&
        !entry.has_key("size"))
        entry["size"] = index.to_int();
}

/**
 * @brief Recurse into "left"/"right" before dispatching on the node type
 *
 * Children are visited before their parent acts on them, matching the
 * bottom-up order augur's Lark transform.
 */
void hoist_node(util::AST_Node& table, util::AST_Node const& node)
{
    m::match(node.JSON_type())(
        m::pattern | util::AST_Node::Class::Array =
            [&] {
                for (auto& child : node.array_range())
                    hoist_node(table, child);
            },
        m::pattern | util::AST_Node::Class::Object =
            [&] {
                if (node.has_key("left"))
                    hoist_node(table, node["left"]);
                if (node.has_key("right"))
                    hoist_node(table, node["right"]);

                m::match(node["node"].to_string())(
                    m::pattern | "function_definition" =
                        [&] { hoist_function_definition(table, node); },
                    m::pattern | "vector_definition" =
                        [&] { hoist_vector_definition(table, node); },
                    m::pattern | "union_definition" =
                        [&] { hoist_union_definition(table, node); },
                    m::pattern | "declaration" =
                        [&] {
                            if (node["root"].to_string() == "variable")
                                hoist_variable_declaration(table, node);
                            if (node["root"].to_string() == "union")
                                hoist_union_declaration(table, node);
                        },
                    m::pattern | "lvalue" = [&] { hoist_lvalue(table, node); },
                    m::pattern | "indirect_lvalue" =
                        [&] { hoist_indirect_lvalue(table, node); },
                    m::pattern | "vector_lvalue" =
                        [&] { hoist_vector_lvalue(table, node); },
                    m::pattern | "statement" =
                        [&] {
                            if (node["root"].to_string() == "label")
                                hoist_label_statement(table, node);
                        },
                    m::pattern | m::_ = [&] {});
            },
        m::pattern | m::_ = [&] {});
}

} // namespace

/**
 * @brief Hoist the symbols of a program into a table
 */
util::AST_Node hoist_symbols(util::AST_Node const& program)
{
    util::AST_Node table{};
    hoist_node(table, program);
    return table;
}

} // namespace credence::language
