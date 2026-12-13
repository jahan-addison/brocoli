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

#include "definition.h"

#include <algorithm>                // for max
#include <credence/object/vector.h> // for Vector, get_storage_size
#include <credence/types.h>         // for Typed_RValue
#include <credence/util.h>          // for overload
#include <numeric>                  // for accumulate
#include <utility>                  // for move
#include <variant>                  // for visit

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
 * @brief Set a scalar tag's typed rvalue in the union
 */
void Tagged_Union::set_tag_entry(Label const& label,
    credence::type::Typed_RValue const& entry)
{
    entries.insert(label, entry);
}

/**
 * @brief Set a tuple tag's element Vector, moved into and owned by the union
 */
void Tagged_Union::set_tag_entry(Label const& label, Vector entry)
{
    entries.insert(label, std::move(entry));
}

/**
 * @brief Get the largest tag's unpadded storage size, which with the active tag
 * is each union variable's storage
 */
Size Tagged_Union::get_largest_tag_entry() const
{
    return std::accumulate(entries.begin(),
        entries.end(),
        Size{ 0 },
        [](Size largest, auto const& entry) {
            return std::max(largest,
                std::visit(
                    util::overload{ [](type::Typed_RValue const& rvalue) {
                                       return get_storage_size(rvalue);
                                   },
                        [](Vector const& vector) {
                            return vector.size_of_data();
                        } },
                    entry.second));
        });
}

} // namespace credence::object
