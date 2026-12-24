// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/worldgen/chunk/chunk_region.hpp>

#include <refrain/core/math.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace refrain::worldgen {

chunk_region::chunk_region(proto_chunk &center, jint write_radius)
    : chunk_region{center,
                   write_radius,
                   {.min_x = center.chunk_x() - 2,
                    .max_x = center.chunk_x() + 2,
                    .min_z = center.chunk_z() - 2,
                    .max_z = center.chunk_z() + 2}} {}

chunk_region::chunk_region(proto_chunk &center, jint write_radius,
                           const window_rect &window)
    : center_{&center}, min_x_{window.min_x}, max_x_{window.max_x},
      min_z_{window.min_z}, max_z_{window.max_z},
      depth_{window.max_z - window.min_z + 1},
      write_center_{.x = center.chunk_x(), .z = center.chunk_z()},
      write_radius_{write_radius},
      chunks_(static_cast<std::size_t>(window.max_x - window.min_x + 1) *
                  static_cast<std::size_t>(depth_),
              nullptr),
      read_only_(static_cast<std::size_t>(window.max_x - window.min_x + 1) *
                     static_cast<std::size_t>(depth_),
                 0) {
    set({.x = center.chunk_x(), .z = center.chunk_z()}, &center, false);
}

void chunk_region::set_write_focus(const chunk_pos &center, jint radius) {
    write_center_ = center;
    write_radius_ = radius;
}

void chunk_region::attach(proto_chunk &chunk) {
    set({.x = chunk.chunk_x(), .z = chunk.chunk_z()}, &chunk, false);
}

void chunk_region::attach_read_only(proto_chunk &chunk) {
    set({.x = chunk.chunk_x(), .z = chunk.chunk_z()}, &chunk, true);
}

auto chunk_region::read_only(const chunk_pos &pos) const -> bool {
    const auto at = slot(pos);
    return at != out_of_window && read_only_[at] != 0;
}

auto chunk_region::contains(const chunk_pos &pos) const noexcept -> bool {
    return pos.x >= min_x_ && pos.x <= max_x_ && pos.z >= min_z_ &&
           pos.z <= max_z_;
}

auto chunk_region::slot(const chunk_pos &pos) const noexcept -> std::size_t {
    if (!contains(pos)) {
        return out_of_window;
    }
    return static_cast<std::size_t>(static_cast<std::int64_t>(pos.x) - min_x_) *
               static_cast<std::size_t>(depth_) +
           static_cast<std::size_t>(static_cast<std::int64_t>(pos.z) - min_z_);
}

auto chunk_region::entry_at(const chunk_pos &pos) const noexcept
    -> window_entry {
    const auto at = slot(pos);
    if (at == out_of_window) {
        return {};
    }
    return {.chunk = chunks_[at], .read_only = read_only_[at] != 0};
}

void chunk_region::include(const chunk_pos &pos) {
    if (contains(pos)) {
        return;
    }
    const jint new_min_x = std::min(min_x_, pos.x);
    const jint new_max_x = std::max(max_x_, pos.x);
    const jint new_min_z = std::min(min_z_, pos.z);
    const jint new_max_z = std::max(max_z_, pos.z);
    const auto new_depth = static_cast<std::int64_t>(new_max_z) - new_min_z + 1;
    const auto count =
        (static_cast<std::int64_t>(new_max_x) - new_min_x + 1) * new_depth;
    std::vector<proto_chunk *> new_chunks(static_cast<std::size_t>(count),
                                          nullptr);
    std::vector<std::uint8_t> new_read_only(static_cast<std::size_t>(count), 0);
    for (std::int64_t x = min_x_; x <= max_x_; ++x) {
        for (std::int64_t z = min_z_; z <= max_z_; ++z) {
            const auto from = static_cast<std::size_t>(x - min_x_) *
                                  static_cast<std::size_t>(depth_) +
                              static_cast<std::size_t>(z - min_z_);
            const auto to = static_cast<std::size_t>(x - new_min_x) *
                                static_cast<std::size_t>(new_depth) +
                            static_cast<std::size_t>(z - new_min_z);
            new_chunks[to] = chunks_[from];
            new_read_only[to] = read_only_[from];
        }
    }
    min_x_ = new_min_x;
    max_x_ = new_max_x;
    min_z_ = new_min_z;
    max_z_ = new_max_z;
    depth_ = static_cast<jint>(new_depth);
    chunks_ = std::move(new_chunks);
    read_only_ = std::move(new_read_only);
}

void chunk_region::set(const chunk_pos &pos, proto_chunk *chunk,
                       bool is_read_only) {
    include(pos);
    const auto at = slot(pos);
    chunks_[at] = chunk;
    read_only_[at] = is_read_only ? 1U : 0U;
}

auto chunk_region::find(const chunk_pos &pos) const -> proto_chunk * {
    return entry_at(pos).chunk;
}

auto chunk_region::within_write_zone(const chunk_pos &pos) const -> bool {
    const auto dx =
        std::abs(static_cast<std::int64_t>(pos.x) - write_center_.x);
    const auto dz =
        std::abs(static_cast<std::int64_t>(pos.z) - write_center_.z);
    return dx <= write_radius_ && dz <= write_radius_;
}

auto chunk_region::state_at(jint x, jint y, jint z) const -> block_state_id {
    const chunk_pos pos{.x = refrain::core::floor_div(x, 16),
                        .z = refrain::core::floor_div(z, 16)};
    const auto entry = entry_at(pos);
    if (entry.chunk == nullptr) {
        return center_->table().air();
    }
    return entry.chunk->state_at(x & 15, y, z & 15);
}

auto chunk_region::set_block_state(jint x, jint y, jint z, block_state_id state)
    -> bool {
    const chunk_pos pos{.x = core::floor_div(x, 16),
                        .z = core::floor_div(z, 16)};
    const auto entry = entry_at(pos);
    if (entry.chunk == nullptr || entry.read_only || !within_write_zone(pos)) {
        ++dropped_writes_;
        return false;
    }
    return entry.chunk->set_state(x & 15, y, z & 15, state);
}

auto chunk_region::mark_post_processing(jint x, jint y, jint z) -> bool {
    const chunk_pos pos{.x = core::floor_div(x, 16),
                        .z = core::floor_div(z, 16)};
    const auto entry = entry_at(pos);
    if (entry.chunk == nullptr || entry.read_only) {
        return false;
    }
    entry.chunk->mark_post_processing(x & 15, y, z & 15);
    return true;
}

auto chunk_region::set_block_entity(jint x, jint y, jint z,
                                    data::nbt::compound entity) -> bool {
    const chunk_pos pos{.x = core::floor_div(x, 16),
                        .z = core::floor_div(z, 16)};
    const auto entry = entry_at(pos);
    if (entry.chunk == nullptr || entry.read_only || !within_write_zone(pos)) {
        ++dropped_writes_;
        return false;
    }
    entry.chunk->set_block_entity(block_pos{.x = x & 15, .y = y, .z = z & 15},
                                  std::move(entity));
    return true;
}

auto chunk_region::first_available(heightmap_kind kind, jint x, jint z) const
    -> jint {
    return center_->first_available(kind, x, z);
}

auto chunk_region::height_at(heightmap_kind kind, jint x, jint z) const
    -> jint {
    const chunk_pos pos{.x = core::floor_div(x, 16),
                        .z = core::floor_div(z, 16)};
    const auto *chunk = entry_at(pos).chunk;
    if (chunk == nullptr) {
        return center_->min_y();
    }
    return chunk->first_available(kind, x & 15, z & 15);
}

} // namespace refrain::worldgen
