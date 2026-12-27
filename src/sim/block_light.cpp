// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/sim/light.hpp>

#include <refrain/data/vanilla.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::sim {

namespace {

constexpr std::array<std::byte, 4> light_table_magic{
    std::byte{'R'}, std::byte{'F'}, std::byte{'L'}, std::byte{'T'}};
constexpr std::uint32_t light_table_version{1};

void append_u16(std::vector<std::byte> &out, std::uint16_t value) {
    out.push_back(static_cast<std::byte>(value & 0xFFU));
    out.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
}

void append_u32(std::vector<std::byte> &out, std::uint32_t value) {
    for (unsigned shift{0}; shift < 32; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xFFU));
    }
}

void append_u64(std::vector<std::byte> &out, std::uint64_t value) {
    for (unsigned shift{0}; shift < 64; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xFFU));
    }
}

struct light_cursor {
    std::span<const std::byte> bytes{};
    std::size_t offset{0};

    template <typename T> [[nodiscard]] auto read() -> std::optional<T> {
        constexpr auto width{sizeof(T)};
        if (bytes.size() - offset < width) {
            return std::nullopt;
        }
        std::uint64_t value{0};
        for (std::size_t index{0}; index < width; ++index) {
            value |= static_cast<std::uint64_t>(
                         static_cast<std::uint8_t>(bytes[offset + index]))
                     << (index * 8U);
        }
        offset += width;
        return static_cast<T>(value);
    }

    [[nodiscard]] auto read_f64() -> std::optional<double> {
        auto bits{read<std::uint64_t>()};
        if (!bits) {
            return std::nullopt;
        }
        return std::bit_cast<double>(*bits);
    }

    [[nodiscard]] auto read_string() -> std::optional<std::string> {
        auto length{read<std::uint32_t>()};
        if (!length || bytes.size() - offset < *length) {
            return std::nullopt;
        }
        std::string text{reinterpret_cast<const char *>(bytes.data() + offset),
                         *length};
        offset += *length;
        return text;
    }
};

[[nodiscard]] auto light_parse_error(std::string_view reason)
    -> refrain::error {
    return refrain::make_error(refrain::error_code::parse_error,
                               fmt::format("block light table: {}", reason));
}

} // namespace

auto block_light_table::from_tables(const data::vanilla_tables &tables)
    -> block_light_table {
    block_light_table table{};
    if (!tables.has_light()) {
        return table;
    }
    const auto shape_count{tables.light_shape_count()};
    std::vector<const block_light_shape *> shapes(shape_count, nullptr);
    for (std::uint32_t index{0}; index < shape_count; ++index) {
        const auto view{tables.light_shape_at(index)};
        block_light_shape shape{};
        for (std::size_t face{0}; face < shape.faces.size(); ++face) {
            const auto box_count{
                view.face_boxes[static_cast<std::size_t>(face)]};
            auto &boxes{shape.faces[face]};
            boxes.reserve(box_count);
            for (std::uint16_t box{0}; box < box_count; ++box) {
                const auto entry{tables.light_box(
                    index, static_cast<std::uint8_t>(face), box)};
                boxes.push_back(block_light_box{.bounds = entry.bounds});
            }
        }
        shapes[index] = table.append_shape(std::move(shape));
    }
    table.properties_.reserve(tables.state_count() + tables.block_count());
    for (std::uint32_t state{0}; state < tables.state_count(); ++state) {
        const auto light{tables.light_at(state)};
        block_light_property property{};
        property.emission = light.emission;
        property.dampening = light.dampening;
        if (light.shape != data::no_light_shape) {
            property.shape = shapes[light.shape];
        }
        table.properties_.emplace(std::string{tables.state_at(state).key},
                                  property);
    }
    // A stored palette writes the default state of a block as the bare block
    // name (a datapack does the same), so the table answers that spelling with
    // the default state's record. A named state key is never abbreviated this
    // way: the canonical key carries every property.
    for (std::uint32_t block{0}; block < tables.block_count(); ++block) {
        const auto view{tables.block_at(static_cast<std::uint16_t>(block))};
        if (view.state_count == 0) {
            continue;
        }
        const auto light{tables.light_at(view.default_state)};
        block_light_property property{};
        property.emission = light.emission;
        property.dampening = light.dampening;
        if (light.shape != data::no_light_shape) {
            property.shape = shapes[light.shape];
        }
        table.properties_.insert_or_assign(std::string{view.name}, property);
    }
    return table;
}

auto block_light_table::find(std::string_view key) const
    -> const block_light_property * {
    const auto found{properties_.find(key)};
    return found == properties_.end() ? nullptr : &found->second;
}

auto block_light_table::append_shape(block_light_shape shape)
    -> const block_light_shape * {
    shapes_.push_back(std::move(shape));
    return &shapes_.back();
}

void block_light_table::insert(std::string key, block_light_property property) {
    properties_.insert_or_assign(std::move(key), property);
}

auto block_light_table::serialize() const -> std::vector<std::byte> {
    std::vector<std::byte> out{};
    out.insert(out.end(), light_table_magic.begin(), light_table_magic.end());
    append_u32(out, light_table_version);
    append_u32(out, static_cast<std::uint32_t>(shapes_.size()));
    append_u32(out, static_cast<std::uint32_t>(properties_.size()));
    std::map<const block_light_shape *, std::uint32_t> shape_ids{};
    for (std::size_t index{0}; index < shapes_.size(); ++index) {
        shape_ids.emplace(&shapes_[index], static_cast<std::uint32_t>(index));
        for (const auto &face : shapes_[index].faces) {
            if (face.size() > std::numeric_limits<std::uint16_t>::max()) {
                return {};
            }
            append_u16(out, static_cast<std::uint16_t>(face.size()));
            for (const auto &box : face) {
                for (const auto value : box.bounds) {
                    append_u64(out, std::bit_cast<std::uint64_t>(value));
                }
            }
        }
    }
    std::vector<std::pair<std::string_view, const block_light_property *>>
        ordered{};
    ordered.reserve(properties_.size());
    for (const auto &[key, property] : properties_) {
        ordered.emplace_back(key, &property);
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const auto &left, const auto &right) {
                  return left.first < right.first;
              });
    for (const auto &[key, property] : ordered) {
        if (key.size() > std::numeric_limits<std::uint32_t>::max()) {
            continue;
        }
        append_u32(out, static_cast<std::uint32_t>(key.size()));
        for (const auto value : key) {
            out.push_back(
                static_cast<std::byte>(static_cast<std::uint8_t>(value)));
        }
        out.push_back(static_cast<std::byte>(property->emission));
        out.push_back(static_cast<std::byte>(property->dampening));
        const auto shape{property->shape == nullptr ? std::int32_t{-1} : [&] {
            const auto found{shape_ids.find(property->shape)};
            return found == shape_ids.end()
                       ? std::int32_t{std::numeric_limits<std::int32_t>::min()}
                       : static_cast<std::int32_t>(found->second);
        }()};
        append_u32(out, static_cast<std::uint32_t>(shape));
    }
    return out;
}

auto block_light_table::deserialize(std::span<const std::byte> bytes)
    -> result<block_light_table> {
    light_cursor cursor{bytes};
    for (const auto expected : light_table_magic) {
        auto byte{cursor.read<std::uint8_t>()};
        if (!byte || static_cast<std::byte>(*byte) != expected) {
            return std::unexpected{light_parse_error("bad magic")};
        }
    }
    auto version{cursor.read<std::uint32_t>()};
    if (!version || *version != light_table_version) {
        return std::unexpected{light_parse_error("unsupported version")};
    }
    auto shape_count{cursor.read<std::uint32_t>()};
    auto property_count{cursor.read<std::uint32_t>()};
    const auto remaining{bytes.size() - cursor.offset};
    if (!shape_count || !property_count || *shape_count > remaining / 12U ||
        *property_count > remaining / 10U) {
        return std::unexpected{light_parse_error("implausible counts")};
    }
    block_light_table table{};
    std::vector<const block_light_shape *> shapes{};
    shapes.reserve(*shape_count);
    for (std::uint32_t index{0}; index < *shape_count; ++index) {
        block_light_shape shape{};
        for (auto &face : shape.faces) {
            auto boxes{cursor.read<std::uint16_t>()};
            if (!boxes) {
                return std::unexpected{
                    light_parse_error("truncated shape box count")};
            }
            if (static_cast<std::size_t>(*boxes) * 48U >
                bytes.size() - cursor.offset) {
                return std::unexpected{
                    light_parse_error("truncated shape boxes")};
            }
            face.reserve(*boxes);
            for (std::uint16_t box{0}; box < *boxes; ++box) {
                block_light_box parsed{};
                for (auto &value : parsed.bounds) {
                    auto coordinate{cursor.read_f64()};
                    if (!coordinate) {
                        return std::unexpected{
                            light_parse_error("truncated shape box")};
                    }
                    value = *coordinate;
                }
                face.push_back(parsed);
            }
        }
        shapes.push_back(table.append_shape(std::move(shape)));
    }
    for (std::uint32_t index{0}; index < *property_count; ++index) {
        auto key{cursor.read_string()};
        auto emission{cursor.read<std::uint8_t>()};
        auto dampening{cursor.read<std::uint8_t>()};
        auto shape{cursor.read<std::uint32_t>()};
        if (!key || !emission || !dampening || !shape) {
            return std::unexpected{
                light_parse_error("truncated property record")};
        }
        if (*emission > max_light_level || *dampening > max_light_level) {
            return std::unexpected{
                light_parse_error("light level out of range")};
        }
        block_light_property property{.emission = *emission,
                                      .dampening = *dampening};
        const auto raw_shape{static_cast<std::int32_t>(*shape)};
        if (raw_shape >= 0) {
            if (static_cast<std::size_t>(raw_shape) >= shapes.size()) {
                return std::unexpected{
                    light_parse_error("shape index out of range")};
            }
            property.shape = shapes[static_cast<std::size_t>(raw_shape)];
        } else if (raw_shape != -1) {
            return std::unexpected{light_parse_error("invalid shape marker")};
        }
        table.properties_.insert_or_assign(std::move(*key), property);
    }
    if (cursor.offset != bytes.size()) {
        return std::unexpected{light_parse_error("trailing bytes")};
    }
    return table;
}

} // namespace refrain::sim
