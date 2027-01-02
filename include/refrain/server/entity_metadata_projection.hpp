// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Projection from the simulation entity state to the protocol entity
// description: numeric entity type, spawn metadata and observable state.

#pragma once

#include <refrain/error.hpp>
#include <refrain/net/wire.hpp>
#include <refrain/server/entity_type_table.hpp>
#include <refrain/sim/ecs.hpp>

#include <cstdint>
#include <string>

namespace refrain::server {

/// Protocol-facing view of one entity. `type` is the canonical resource
/// location, `type_id` its numeric registry id and `uuid` a stable identifier
/// derived from the type id and entity id because free runtime entities carry
/// no persistent profile id.
struct projected_entity {
    std::uint32_t entity_id{0};
    std::string type{};
    std::uint32_t type_id{0};
    refrain::net::uuid uuid{};
    double x{0.0};
    double y{0.0};
    double z{0.0};
    float yaw{0.0F};
    float pitch{0.0F};
    refrain::net::entity_metadata metadata{};

    friend auto operator==(const projected_entity &, const projected_entity &)
        -> bool = default;
};

/// Project one simulation entity. Fails when the state names an invalid
/// resource location, uses a type absent from the table, has an entity id
/// outside the signed packet range or carries a non-finite position or angle.
[[nodiscard]] auto project_entity_metadata(const sim::entity_state &state,
                                           const entity_type_table &types)
    -> result<projected_entity>;

/// Synchronized metadata entries for the shared entity flags and silent bit.
/// Indices 0 (byte flags) and 4 (boolean silent) are the base Entity class
/// fields, so every entity type shares them; the values are sorted by index.
[[nodiscard]] auto
project_presentation_metadata(const sim::entity_presentation &presentation)
    -> refrain::net::entity_metadata;

/// Stable entity UUID derived from the protocol type id and logical entity
/// id. It is not persisted, and equal inputs always produce the same UUID.
[[nodiscard]] auto entity_presentation_uuid(std::uint32_t type_id,
                                            std::uint64_t entity_id)
    -> refrain::net::uuid;

/// Entries of `current` whose index is new or whose value differs from the
/// entry with the same index in `previous`, preserving index order.
[[nodiscard]] auto
changed_metadata(const refrain::net::entity_metadata &previous,
                 const refrain::net::entity_metadata &current)
    -> refrain::net::entity_metadata;

} // namespace refrain::server
