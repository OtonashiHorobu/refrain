// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/worldgen/chunk/chunk_region.hpp>

#include <cstdint>
#include <cstdlib>

namespace refrain::worldgen {

namespace {

constexpr auto floor_div16(jint value) -> jint {
    return value >= 0 ? value / 16 : -1 - ((-1 - value) / 16);
}

} // namespace

chunk_region::chunk_region(proto_chunk &center, jint write_radius)
    : center_{&center}, origin_x_{center.chunk_x()},
      origin_z_{center.chunk_z()},
      write_center_{.x = center.chunk_x(), .z = center.chunk_z()},
      write_radius_{write_radius} {
    chunks_[slot({.x = center.chunk_x(), .z = center.chunk_z()})] = &center;
}

void chunk_region::set_write_focus(const chunk_pos &center, jint radius) {
    write_center_ = center;
    write_radius_ = radius;
}

void chunk_region::attach(proto_chunk &chunk) {
    const auto at = slot({.x = chunk.chunk_x(), .z = chunk.chunk_z()});
    if (at == window_size) {
        return;
    }
    chunks_[at] = &chunk;
    read_only_[at] = 0;
}

void chunk_region::attach_read_only(proto_chunk &chunk) {
    const auto at = slot({.x = chunk.chunk_x(), .z = chunk.chunk_z()});
    if (at == window_size) {
        return;
    }
    chunks_[at] = &chunk;
    read_only_[at] = 1;
}

auto chunk_region::read_only(const chunk_pos &pos) const -> bool {
    const auto at = slot(pos);
    return at != window_size && read_only_[at] != 0;
}

auto chunk_region::slot(const chunk_pos &pos) const noexcept -> std::size_t {
    const auto dx = static_cast<std::int64_t>(pos.x) - origin_x_;
    const auto dz = static_cast<std::int64_t>(pos.z) - origin_z_;
    if (dx < -window_radius || dx > window_radius || dz < -window_radius ||
        dz > window_radius) {
        return window_size;
    }
    return static_cast<std::size_t>((dx + window_radius) * window_side +
                                    (dz + window_radius));
}

auto chunk_region::entry_at(const chunk_pos &pos) const noexcept
    -> window_entry {
    const auto at = slot(pos);
    if (at == window_size) {
        return {};
    }
    return {.chunk = chunks_[at], .read_only = read_only_[at] != 0};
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
    const chunk_pos pos{.x = floor_div16(x), .z = floor_div16(z)};
    const auto entry = entry_at(pos);
    if (entry.chunk == nullptr) {
        return center_->table().air();
    }
    return entry.chunk->state_at(x & 15, y, z & 15);
}

auto chunk_region::set_block_state(jint x, jint y, jint z, block_state_id state)
    -> bool {
    const chunk_pos pos{.x = floor_div16(x), .z = floor_div16(z)};
    const auto entry = entry_at(pos);
    if (entry.chunk == nullptr || entry.read_only || !within_write_zone(pos)) {
        ++dropped_writes_;
        return false;
    }
    return entry.chunk->set_state(x & 15, y, z & 15, state);
}

auto chunk_region::mark_post_processing(jint x, jint y, jint z) -> bool {
    const chunk_pos pos{.x = floor_div16(x), .z = floor_div16(z)};
    const auto entry = entry_at(pos);
    if (entry.chunk == nullptr || entry.read_only) {
        return false;
    }
    entry.chunk->mark_post_processing(x & 15, y, z & 15);
    return true;
}

auto chunk_region::set_block_entity(jint x, jint y, jint z,
                                    data::nbt::compound entity) -> bool {
    const chunk_pos pos{.x = floor_div16(x), .z = floor_div16(z)};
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
    const chunk_pos pos{.x = floor_div16(x), .z = floor_div16(z)};
    const auto *chunk = entry_at(pos).chunk;
    if (chunk == nullptr) {
        return center_->min_y();
    }
    return chunk->first_available(kind, x & 15, z & 15);
}

} // namespace refrain::worldgen
