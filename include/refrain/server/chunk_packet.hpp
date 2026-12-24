// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/error.hpp>
#include <refrain/data/vanilla.hpp>
#include <refrain/net/registry.hpp>
#include <refrain/server/world_port.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

namespace refrain::server {

/// Wire encoding of one runtime block state, resolved once when the state id
/// is entered into the dense encode table.
struct chunk_state_encoding {
    std::uint32_t vanilla_id{0};
    bool fluid{false};
};

/// Dense cache indexed by runtime `sim::block_state_id`. Readers load one
/// immutable snapshot; a growing registry publishes a replacement snapshot
/// instead of mutating the one readers hold.
struct chunk_encode_table {
    const sim::block_registry *registry{nullptr};
    const data::vanilla_tables *tables{nullptr};
    std::size_t built_states{0};
    std::uint32_t max_vanilla_id{0};
    std::mutex mutex{};
    std::atomic<std::shared_ptr<const std::vector<chunk_state_encoding>>>
        states{std::make_shared<const std::vector<chunk_state_encoding>>()};
};

/// Inputs shared by every chunk packet encoded for one world. The source is
/// used only on the thread that owns the simulation; the server builds the
/// spawn batch before the tick loop starts.
struct chunk_packet_source {
    /// World the encoder reads block data and the block-key registry from.
    /// A port whose backend cannot expose chunk payloads fails `chunk_load`.
    world_port *world{nullptr};
    const data::vanilla_tables *tables{nullptr};
    const net::registry_catalog *registries{nullptr};
    /// Section range the packet carries. It defaults to the runtime world's
    /// served section range: a block outside it would never be sent, so the
    /// world refuses edits there instead of saving one no client can receive.
    std::int32_t min_section_y{sim::world::runtime_min_section_y};
    std::int32_t max_section_y{sim::world::runtime_max_section_y};
    /// Dense state-id encoding cache derived from `world->registry()` and
    /// `tables`. It belongs to the source, so it cannot outlive the registry
    /// it describes across server runs or tests.
    mutable std::shared_ptr<chunk_encode_table> encode_table{};
};

/// Precompute the dense runtime-state-id to wire-encoding table for the
/// source's registry and content tables. Returns the number of states in the
/// published snapshot. Encoding calls this automatically; calling it before
/// the first packet moves the one-time lookup out of that packet's latency.
[[nodiscard]] auto
prepare_chunk_encode_tables(const chunk_packet_source &source) -> std::size_t;

/// Encode one `level_chunk_with_light` packet body (packet id included).
[[nodiscard]] auto encode_full_chunk(const chunk_packet_source &source,
                                     sim::chunk_pos pos)
    -> result<std::vector<std::byte>>;

/// Encode one `light_update` packet body (packet id included) for the given
/// absolute light section Y values of one column.
[[nodiscard]] auto encode_light_update(const chunk_packet_source &source,
                                       sim::chunk_pos pos,
                                       std::span<const std::int8_t> sections)
    -> result<std::vector<std::byte>>;

/// Encode one `block_update` packet body (packet id included) for an applied
/// block mutation.
[[nodiscard]] auto encode_block_update(const chunk_packet_source &source,
                                       const sim::block_change &change)
    -> result<std::vector<std::byte>>;

} // namespace refrain::server
