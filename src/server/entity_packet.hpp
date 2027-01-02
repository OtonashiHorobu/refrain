// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Shared construction of play-phase entity packet bodies. Every emitter
// (player broadcast, free entity sync and column streamer) writes the same
// packet shapes and rotation quantisation.

#pragma once

#include <refrain/protocol/current.hpp>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace refrain::server {

/// Packet body with the leading packet-id varint.
template <typename Packet, typename Encoder>
[[nodiscard]] auto encode_play_body(std::uint16_t packet_id,
                                    const Packet &packet, Encoder encode)
    -> std::vector<std::byte> {
    std::vector<std::byte> body;
    refrain::net::writer writer{body};
    writer.write_varint(packet_id);
    if (auto encoded{encode(writer, packet)}; !encoded) {
        body.clear();
    }
    return body;
}

/// Quantise degrees to the signed byte angle used by entity packets.
///
/// Non-finite input packs to zero. Finite input wraps into [0, 360) and
/// floors the scaled angle, matching the reference rotation encoding, then
/// wraps the byte into a signed value.
[[nodiscard]] inline auto angle_byte(float degrees) -> std::int8_t {
    if (!std::isfinite(degrees)) {
        return 0;
    }
    auto wrapped{std::fmod(static_cast<double>(degrees), 360.0)};
    if (wrapped < 0.0) {
        wrapped += 360.0;
    }
    const auto quantised{static_cast<std::uint8_t>(
        static_cast<std::uint32_t>(std::floor(wrapped * (256.0 / 360.0))) &
        0xFFU)};
    return std::bit_cast<std::int8_t>(quantised);
}

[[nodiscard]] inline auto encode_add_entity_body(
    std::int32_t id, const refrain::net::uuid &uuid, std::uint32_t type,
    double x, double y, double z, std::int8_t x_rot, std::int8_t y_rot,
    std::int8_t y_head_rot, std::int32_t data = 0) -> std::vector<std::byte> {
    using namespace refrain::protocol::current::play::clientbound;
    add_entity packet{
        .id = id,
        .uuid = uuid,
        .type_ = type,
        .x = x,
        .y = y,
        .z = z,
        .movement = {},
        .x_rot = x_rot,
        .y_rot = y_rot,
        .y_head_rot = y_head_rot,
        .data = data,
    };
    return encode_play_body(add_entity::packet_id, packet, encode_add_entity);
}

[[nodiscard]] inline auto
encode_remove_entities_body(std::span<const std::uint32_t> entity_ids)
    -> std::vector<std::byte> {
    using namespace refrain::protocol::current::play::clientbound;
    remove_entities packet{};
    packet.entity_ids.assign(entity_ids.begin(), entity_ids.end());
    return encode_play_body(remove_entities::packet_id, packet,
                            encode_remove_entities);
}

[[nodiscard]] inline auto
encode_set_entity_data_body(std::uint32_t entity_id,
                            const refrain::net::entity_metadata &metadata)
    -> std::vector<std::byte> {
    using namespace refrain::protocol::current::play::clientbound;
    set_entity_data packet{.entity_id = entity_id, .values = metadata};
    return encode_play_body(set_entity_data::packet_id, packet,
                            encode_set_entity_data);
}

} // namespace refrain::server
