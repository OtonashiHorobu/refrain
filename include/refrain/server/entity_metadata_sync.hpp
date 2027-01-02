// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Session-layer synchronization of free runtime entity metadata to players.
// The player broadcaster owns player entities and the column streamer owns
// column entities; this component projects the remaining simulation entities
// into protocol spawn, metadata and removal packets per viewer.

#pragma once

#include <refrain/error.hpp>
#include <refrain/server/entity_metadata_projection.hpp>
#include <refrain/server/entity_type_table.hpp>
#include <refrain/server/play_gateway.hpp>
#include <refrain/session/play_session.hpp>
#include <refrain/sim/ecs.hpp>

#include <cstdint>
#include <map>
#include <span>
#include <string_view>

namespace refrain::server {

/// Per-viewer entity synchronization for free, non-player entities.
///
/// Each tick computes the visible entity set for every connected player from
/// the observation radius and chunk viewport. For one viewer the emitted
/// order is: one removal packet for entities that left view (ascending id),
/// then for every visible entity in ascending id either a spawn packet
/// immediately followed by its full metadata, or a metadata update carrying
/// only changed entries. A late joiner starts with no tracked entities and
/// receives the full spawn sequence on its first tick.
///
/// Pinned column entities and player-typed entities are ignored because the
/// column streamer and player broadcaster own them. Thread ownership: the
/// simulation thread is the only caller, matching the play session and
/// gateway contract.
class entity_metadata_sync {
  public:
    entity_metadata_sync(play_gateway &gateway, const entity_type_table &types,
                         std::int32_t tracking_chunks);

    /// Synchronize `states` to all connected players in `players` for `world`.
    /// Fails before emitting packets when any candidate entity cannot be
    /// projected (unknown type, invalid name or non-finite position).
    [[nodiscard]] auto tick(const session::play_session &players,
                            std::span<const sim::entity_state> states,
                            std::string_view world) -> status;

    /// Forget a connection's tracked set when the player leaves.
    void left(std::uint64_t connection);

    /// Forget all per-viewer state, for example when the world changes.
    void reset() noexcept;

  private:
    struct viewer_state {
        std::map<std::uint32_t, projected_entity> sent{};
    };

    play_gateway *gateway_{nullptr};
    const entity_type_table *types_{nullptr};
    std::int32_t tracking_chunks_{0};
    std::map<std::uint64_t, viewer_state> viewers_{};
};

} // namespace refrain::server
