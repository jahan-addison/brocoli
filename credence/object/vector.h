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

#include <algorithm>        // for transform
#include <credence/map.h>   // for Ordered_Map
#include <credence/types.h> // for Typed_RValue, Label, Address, Size, Type
#include <cstddef>          // for size_t
#include <iterator>         // for back_inserter
#include <numeric>          // for accumulate
#include <utility>          // for pair, move
#include <vector>           // for vector

/****************************************************************************
 * Vector
 *
 * A vector of typed rvalues at each offset and its storage size, the storage
 * of a vector or global, and the elements of a union's tuple tag.
 *
 *   auto array[10];
 *   array[5] = 42;
 *
 * Becomes:
 *
 *  * a Vector "array" of size 10, where array[5] is (42:int:4)
 *
 ****************************************************************************/

namespace credence::object {

constexpr type::semantic::Size k_pointer_size{ 8 };

/**
 * @brief Get a typed rvalue's storage size, where a string is its pointer's
 * size and not its literal's length
 *
 *  Examples:
 *
 *    get_storage_size((10:int:4))         // 4
 *    get_storage_size(("hello":string:5)) // 8
 */
constexpr type::semantic::Size get_storage_size(
    type::Typed_RValue const& rvalue)
{
    return rvalue.type == "string" ? k_pointer_size : rvalue.size;
}

/**
 * @brief Vector definition map and storage sizes for the object table
 */
class Vector
{
  public:
    using Label = credence::type::semantic::Label;
    using Address = credence::type::semantic::Address;
    using Size = credence::type::semantic::Size;
    using Type = credence::type::semantic::Type;
    using Entry = std::pair<Label, credence::type::Typed_RValue>;
    using Storage = Ordered_Map<Label, credence::type::Typed_RValue>;

    static constexpr std::size_t max_size{ 999 };

  public:
    Vector() = delete;
    explicit Vector(Label label, Address size_of)
        : size(size_of)
        , symbol(std::move(label))
    {
    }
    // move only
    Vector(Vector const&) = delete;
    Vector& operator=(Vector const&) = delete;
    Vector(Vector&&) = default;
    Vector& operator=(Vector&&) = default;

  public:
    bool operator==(Vector const&) const = default;

  public:
    /**
     * @brief Get the vector data's unpadded storage size, since each backend
     * aligns it
     */
    [[nodiscard]] constexpr Size size_of_data() const
    {
        return std::accumulate(data.begin(),
            data.end(),
            Size{ 0 },
            [](Size size, auto const& entry) {
                return size + get_storage_size(entry.second);
            });
    }

    /**
     * @brief Get the types of the vector's data, in offset order
     */
    [[nodiscard]] std::vector<Type> type_of_data() const
    {
        std::vector<Type> types{};
        types.reserve(data.size());
        std::transform(data.begin(),
            data.end(),
            std::back_inserter(types),
            [](auto const& entry) { return entry.second.type; });
        return types;
    }

  public:
    Storage data{};
    int decay_index{ 0 };
    Size size{ 0 };
    Label symbol{};
};

static_assert(std::equality_comparable<Vector>);

} // namespace credence::object
