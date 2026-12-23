// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// The neighbourhood a generation stage sees. Stages write through
// `set_block_state`, which applies the step's write radius; reads see every
// attached neighbour. Chunks are owned by the generator, not the region.

#pragma once

#include <refrain/worldgen/chunk/proto_chunk.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace refrain::worldgen {

struct chunk_pos {
    jint x{0};
    jint z{0};

    friend constexpr auto operator<=>(const chunk_pos &,
                                      const chunk_pos &) = default;
};

/// Hashes a chunk position for the containers keyed by it. The seed and the
/// mixing are fixed so iteration helpers that sort positions are the only
/// order that reaches generation; a hash-map bucket order never does.
struct chunk_pos_hash {
    [[nodiscard]] auto operator()(const chunk_pos &pos) const noexcept
        -> std::size_t {
        const auto x =
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(pos.x));
        const auto z =
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(pos.z));
        return static_cast<std::size_t>(
            (x * 0x9E3779B97F4A7C15ULL) ^
            (z + 0x165667B19E3779F9ULL + (x << 6U) + (x >> 2U)));
    }
};

class chunk_region {
  public:
    /// Inclusive rectangular extent of the attached chunks in chunk
    /// coordinates. The default five-by-five window covers a decorated
    /// three-by-three and its terrain ring, while a 32-chunk tile reaches
    /// from -2 to +33 around its origin and a boxed or ticket-sweep reference
    /// path attaches its whole expanded rectangle around a target at any edge.
    /// Callers declare the rectangle they attach; an attach outside the
    /// declared rectangle widens the contiguous index so no valid attachment
    /// is ever lost.
    struct window_rect {
        jint min_x{0};
        jint max_x{0};
        jint min_z{0};
        jint max_z{0};
    };

    /// Defaults to the five-by-five window a decoration reads: its own
    /// three-by-three plus the terrain ring its neighbours read.
    chunk_region(proto_chunk &center, jint write_radius);
    chunk_region(proto_chunk &center, jint write_radius,
                 const window_rect &window);

    /// Makes `chunk` readable (and writable when inside the write radius),
    /// widening the declared window when the position lies outside it.
    void attach(proto_chunk &chunk);

    /// Makes `chunk` readable and read-only. Writes and block-entity writes
    /// into it are dropped and counted like writes outside the write zone. A
    /// served chunk stays readable for the neighbours that decorate after it,
    /// but nothing changes it any more.
    void attach_read_only(proto_chunk &chunk);

    /// Whether `pos` was attached read-only.
    [[nodiscard]] auto read_only(const chunk_pos &pos) const -> bool;

    /// Moves the write zone to `center`. The zone starts at the region's
    /// centre chunk; a feature reference run sets it to the chunk it decorates
    /// so each decoration writes where the reference generation region allowed
    /// it. Writes outside the zone are dropped, so a smaller radius restricts
    /// the applied writes without detaching the readable chunks.
    void set_write_focus(const chunk_pos &center, jint radius);

    [[nodiscard]] auto center() -> proto_chunk & { return *center_; }
    [[nodiscard]] auto center() const -> const proto_chunk & {
        return *center_;
    }
    [[nodiscard]] auto window() const noexcept -> window_rect {
        return {
            .min_x = min_x_, .max_x = max_x_, .min_z = min_z_, .max_z = max_z_};
    }
    [[nodiscard]] auto write_radius() const noexcept -> jint {
        return write_radius_;
    }
    [[nodiscard]] auto dropped_writes() const noexcept -> std::uint64_t {
        return dropped_writes_;
    }

    [[nodiscard]] auto find(const chunk_pos &pos) const -> proto_chunk *;
    [[nodiscard]] auto find(jint chunk_x, jint chunk_z) const -> proto_chunk * {
        return find(chunk_pos{.x = chunk_x, .z = chunk_z});
    }
    [[nodiscard]] auto has_chunk(const chunk_pos &pos) const -> bool {
        return find(pos) != nullptr;
    }

    /// Reads a block by world position; an unattached or out-of-window chunk
    /// reads as air.
    [[nodiscard]] auto state_at(jint x, jint y, jint z) const -> block_state_id;

    /// Writes a block by world position; returns false and counts the write
    /// when the target is absent or outside the write radius.
    auto set_block_state(jint x, jint y, jint z, block_state_id state) -> bool;

    /// Marks a loaded chunk for post-processing, independent of the active
    /// write radius.
    auto mark_post_processing(jint x, jint y, jint z) -> bool;

    /// Writes a block entity by world position with the same write-zone rule
    /// as `set_block_state`.
    auto set_block_entity(jint x, jint y, jint z, data::nbt::compound entity)
        -> bool;

    /// Height of the centre chunk's heightmap at chunk-local coordinates.
    [[nodiscard]] auto first_available(heightmap_kind kind, jint x,
                                       jint z) const -> jint;

    /// Height of the heightmap of the chunk that owns the world column. An
    /// unattached or out-of-window chunk reads as `min_y`.
    [[nodiscard]] auto height_at(heightmap_kind kind, jint x, jint z) const
        -> jint;

  private:
    struct window_entry {
        proto_chunk *chunk{nullptr};
        bool read_only{false};
    };

    static constexpr std::size_t out_of_window = static_cast<std::size_t>(-1);

    [[nodiscard]] auto contains(const chunk_pos &pos) const noexcept -> bool;
    [[nodiscard]] auto slot(const chunk_pos &pos) const noexcept -> std::size_t;
    [[nodiscard]] auto entry_at(const chunk_pos &pos) const noexcept
        -> window_entry;
    void include(const chunk_pos &pos);
    void set(const chunk_pos &pos, proto_chunk *chunk, bool read_only);
    [[nodiscard]] auto within_write_zone(const chunk_pos &pos) const -> bool;

    proto_chunk *center_{nullptr};
    jint min_x_{0};
    jint max_x_{0};
    jint min_z_{0};
    jint max_z_{0};
    jint depth_{0};
    chunk_pos write_center_{};
    jint write_radius_{0};
    std::vector<proto_chunk *> chunks_{};
    std::vector<std::uint8_t> read_only_{};
    std::uint64_t dropped_writes_{0};
};

} // namespace refrain::worldgen
