// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/entity_metadata_projection.hpp>

#include <refrain/data/resource_location.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

namespace refrain::server {
namespace {

constexpr std::uint8_t shared_flags_index{0U};
constexpr std::uint32_t shared_flags_serializer{0U};
constexpr std::uint8_t shared_flags_invisible{1U << 5U};
constexpr std::uint8_t shared_flags_glowing{1U << 6U};
constexpr std::uint8_t silent_index{4U};
constexpr std::uint32_t silent_serializer{8U};

[[nodiscard]] auto splitmix64(std::uint64_t value) -> std::uint64_t {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

} // namespace

auto project_presentation_metadata(const sim::entity_presentation &presentation)
    -> refrain::net::entity_metadata {
    std::uint64_t flags{0};
    if (presentation.invisible) {
        flags |= shared_flags_invisible;
    }
    if (presentation.glowing) {
        flags |= shared_flags_glowing;
    }
    refrain::net::entity_metadata metadata{};
    metadata.values.push_back(refrain::net::metadata_value{
        .index = shared_flags_index,
        .serializer = shared_flags_serializer,
        .integer = static_cast<std::int64_t>(flags),
    });
    metadata.values.push_back(refrain::net::metadata_value{
        .index = silent_index,
        .serializer = silent_serializer,
        .flag = presentation.silent,
    });
    return metadata;
}

auto entity_presentation_uuid(std::uint32_t type_id, std::uint64_t entity_id)
    -> refrain::net::uuid {
    const auto mixed{static_cast<std::uint64_t>(type_id) << 32U};
    const auto high{splitmix64(entity_id ^ mixed ^ 0x6A09E667F3BCC909ULL)};
    const auto low{splitmix64(high ^ entity_id ^ 0xBB67AE8584CAA73BULL)};
    refrain::net::uuid uuid{};
    for (std::size_t index{0}; index < 8U; ++index) {
        const auto shift{static_cast<unsigned>((7U - index) * 8U)};
        uuid.bytes[index] = static_cast<std::uint8_t>((high >> shift) & 0xFFU);
        uuid.bytes[index + 8U] =
            static_cast<std::uint8_t>((low >> shift) & 0xFFU);
    }
    uuid.bytes[6] = static_cast<std::uint8_t>((uuid.bytes[6] & 0x0FU) | 0x40U);
    uuid.bytes[8] = static_cast<std::uint8_t>((uuid.bytes[8] & 0x3FU) | 0x80U);
    return uuid;
}

auto project_entity_metadata(const sim::entity_state &state,
                             const entity_type_table &types)
    -> result<projected_entity> {
    if (state.id >
        static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "entity id " + std::to_string(state.id) +
                           " is outside the protocol range")};
    }
    if (!std::isfinite(state.x) || !std::isfinite(state.y) ||
        !std::isfinite(state.z) || !std::isfinite(state.yaw) ||
        !std::isfinite(state.pitch)) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "entity " + std::to_string(state.id) +
                           " has a non-finite position or rotation")};
    }
    const auto type{data::resource_location::parse(state.type)};
    if (!type) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "entity " + std::to_string(state.id) +
                                              " has an invalid type name '" +
                                              state.type + "'")};
    }
    const auto canonical{type->to_string()};
    const auto type_id{types.find(canonical)};
    if (!type_id) {
        return std::unexpected{make_error(error_code::not_found,
                                          "entity " + std::to_string(state.id) +
                                              " has unknown type '" +
                                              canonical + "'")};
    }
    const auto entity_id{static_cast<std::uint32_t>(state.id)};
    return projected_entity{
        .entity_id = entity_id,
        .type = canonical,
        .type_id = *type_id,
        .uuid = entity_presentation_uuid(*type_id, state.id),
        .x = state.x,
        .y = state.y,
        .z = state.z,
        .yaw = state.yaw,
        .pitch = state.pitch,
        .metadata = project_presentation_metadata(state.presentation),
    };
}

auto changed_metadata(const refrain::net::entity_metadata &previous,
                      const refrain::net::entity_metadata &current)
    -> refrain::net::entity_metadata {
    refrain::net::entity_metadata changed{};
    for (const auto &entry : current.values) {
        const auto found{std::ranges::find_if(
            previous.values, [&entry](const auto &old_entry) {
                return old_entry.index == entry.index;
            })};
        if (found == previous.values.end() || *found != entry) {
            changed.values.push_back(entry);
        }
    }
    return changed;
}

} // namespace refrain::server
