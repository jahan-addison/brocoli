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

#include <credence/map.h>           // for Ordered_Map
#include <credence/object/vector.h> // for Vector
#include <credence/types.h>         // for Typed_RValue, Label, Size
#include <string_view>              // for string_view
#include <utility>                  // for move
#include <variant>                  // for variant

/****************************************************************************
 * Definitions
 *
 * The definitions of a program, one for each name, which hir::Analyzer
 * builds and then freezes: every stage after the HIR reads a definition as
 * const. A value that two variables of one definition can hold differently,
 * such as a union variable's active tag, is in the variable's record and
 * never in its definition.
 *
 *   union value_t { integer 0, pair (0, 0) };
 *
 * Becomes:
 *
 *  * a Tagged_Union "value_t", where "integer" is (0:int:4) and "pair" is a
 *    Vector of two ints
 *
 ****************************************************************************/

namespace credence::object {

/**
 * @brief Tagged union definition with each tag's value, a typed rvalue for a
 * scalar tag or a Vector of a tuple tag's elements
 */
class Tagged_Union
{
  public:
    using Label = credence::type::semantic::Label;
    using Size = credence::type::semantic::Size;
    using Tag_Entry = std::variant<credence::type::Typed_RValue, Vector>;
    using Entries = Ordered_Map<Label, Tag_Entry>;

  public:
    explicit Tagged_Union(Label label)
        : symbol(std::move(label))
    {
    }
    // move only
    Tagged_Union(Tagged_Union const&) = delete;
    Tagged_Union& operator=(Tagged_Union const&) = delete;
    Tagged_Union(Tagged_Union&&) = default;
    Tagged_Union& operator=(Tagged_Union&&) = default;

  public:
    bool operator==(Tagged_Union const&) const = default;

  public:
    void set_tag_entry(Label const& label,
        credence::type::Typed_RValue const& entry);
    void set_tag_entry(Label const& label, Vector entry);
    [[nodiscard]] Size get_largest_tag_entry() const;

    /**
     * @brief Check if a tag is defined in the union
     */
    [[nodiscard]] constexpr bool is_tag_entry(std::string_view entry) const
    {
        return entries.contains(entry);
    }

  public:
    Label symbol{};
    Entries entries{};
};

static_assert(std::equality_comparable<Tagged_Union>);

} // namespace credence::object
