// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Session-layer synchronization of free runtime entity metadata to players.
// The player broadcaster owns player entities and the column streamer owns
// column entities; this component projects the remaining simulation entities
// into protocol spawn, metadata and removal packets per viewer.

#pragma once

#include <refrain/error.hpp>
#include <refrain/server/entity_broadcaster.hpp>
#include <refrain/server/entity_metadata_projection.hpp>
#include <refrain/server/entity_type_table.hpp>
#include <refrain/server/play_gateway.hpp>
#include <refrain/server/player_visibility.hpp>
#include <refrain/session/play_session.hpp>
#include <refrain/sim/ecs.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace refrain::server {

/// Per-viewer entity synchronization for free, non-player entities.
///
/// Each viewer owns a cursor into a chunk-indexed candidate sweep of the
/// projected entities. A sweep checks at most the pair budget and creates at
/// most the spawn budget per tick; when a pass completes, a removal scan
/// compares the tracked set against the entities observed in that pass and
/// forgets and removes stale entries in ascending id order. For one viewer
/// the emitted order is still: one removal packet for entities that left view
/// (ascending id), then for every visible entity in ascending id either a
/// spawn packet immediately followed by its full metadata, or a metadata
/// update carrying only changed entries. Work that does not fit a tick stays
/// at the cursor for the next tick. Viewers are served from a rotating
/// connection cursor so a crowd cannot starve the ones behind it.
///
/// The sweep consumes `entity_broadcaster::budgets`:
/// - max_visibility_pairs_per_tick bounds candidate visibility checks and
///   removal-scan entries inspected by this component per tick;
/// - max_spawns_per_tick bounds spawns (one add-entity and one set-metadata
///   packet each) per tick;
/// - max_info_bytes_per_tick bounds encoded body bytes planned per tick, with
///   a single packet allowed to overrun an empty budget so work always makes
///   progress;
/// - max_queued_info_bytes does not apply because no packet is retained across
///   ticks: every encoded packet is sent before `tick()` returns.
///
/// Pinned column entities and player-typed entities are ignored because the
/// column streamer and player broadcaster own them. Thread ownership: the
/// simulation thread is the only caller, matching the play session and
/// gateway contract. Packet emission order is deterministic: viewers are
/// served in ascending connection order from the stored cursor, entities in
/// ascending entity id order, and the cursor only depends on prior budget
/// consumption.
class entity_metadata_sync {
  public:
    /// `limits` bounds one tick's work; values below one are raised to one.
    entity_metadata_sync(play_gateway &gateway, const entity_type_table &types,
                         std::int32_t tracking_chunks,
                         entity_broadcaster::budgets limits = {});

    /// Synchronize `states` to connected players in `players` for `world`.
    /// Fails before emitting packets for this tick when any candidate entity
    /// cannot be projected (unknown type, invalid name or non-finite position),
    /// when ids repeat, or when a packet body cannot be encoded. Candidates
    /// beyond a tick's budgets remain queued at their cursor.
    [[nodiscard]] auto tick(const session::play_session &players,
                            std::span<const sim::entity_state> states,
                            std::string_view world) -> status;

    /// Forget a connection's tracked set when the player leaves.
    void left(std::uint64_t connection);

    /// Reset a connection's tracked set after a respawn so the next tick sends
    /// the full spawn and metadata sequence again, matching the client's
    /// discarded entity state.
    void respawned(std::uint64_t connection);

    /// Forget all per-viewer state, for example when the world changes.
    void reset() noexcept;

  private:
    struct sent_entity {
        projected_entity entity{};
        std::uint64_t pass{0};
    };

    enum class pass_stage : std::uint8_t { scanning, removing };

    struct viewer_state {
        std::map<std::uint32_t, sent_entity> sent{};
        std::uint64_t pass{1};
        pass_stage stage{pass_stage::scanning};
        std::optional<std::uint32_t> scan_after{};
        std::optional<std::uint32_t> remove_after{};
    };

    struct viewer_snapshot {
        std::uint64_t connection{0};
        std::string world{};
        double x{0.0};
        double z{0.0};
        std::int32_t view_distance{10};
    };

    [[nodiscard]] auto sync_viewer(const viewer_snapshot &viewer,
                                   std::span<const projected_entity> projected,
                                   std::string_view world) -> status;
    [[nodiscard]] auto flush_viewer(std::uint64_t connection) -> status;

    play_gateway *gateway_{nullptr};
    const entity_type_table *types_{nullptr};
    std::int32_t tracking_chunks_{0};
    entity_broadcaster::budgets limits_{};
    player_visibility_index index_;
    std::map<std::uint64_t, viewer_state> viewers_{};
    std::uint64_t next_viewer_{0};
    std::size_t pair_work_{0};
    std::size_t spawn_work_{0};
    std::size_t bytes_planned_{0};
    std::vector<visibility_entity> entities_{};
    std::vector<std::size_t> candidates_{};
    std::vector<std::uint32_t> pending_removals_{};
    std::vector<std::vector<std::byte>> pending_packets_{};
};

} // namespace refrain::server
