// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: 978ef42b4c41252f

#ifndef REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_WORLD_HPP
#define REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_WORLD_HPP

#include <refrain/contracts/services/world_abi.h>
#include <refrain/contracts/abi.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <refrain/contracts/core.hpp>
#include <refrain/contracts/services/sim.hpp>
#include <refrain/contracts/services/storage.hpp>
#include <refrain/core/error.hpp>
#include <refrain/error.hpp>
#include <refrain/core/error_domain.hpp>
#include <refrain/core/schedule.hpp>

namespace refrain::services::world {

enum class world_error : std::uint32_t { // enum 'world_error'
    chunk_not_loaded = 1,
    out_of_bounds = 2,
    not_implemented = 3,
    internal = 4,
    already_open = 5,
    open_failed = 6,
    storage_unavailable = 7,
    already_exists = 8,
};

inline constexpr ::refrain::core::error_domain<world_error, 8, 5> world_error_domain{
    18U, {
        {world_error::chunk_not_loaded, "world_error::chunk_not_loaded"},
        {world_error::out_of_bounds, "world_error::out_of_bounds"},
        {world_error::not_implemented, "world_error::not_implemented"},
        {world_error::internal, "world_error::internal"},
        {world_error::already_open, "world_error::already_open"},
        {world_error::open_failed, "world_error::open_failed"},
        {world_error::storage_unavailable, "world_error::storage_unavailable"},
        {world_error::already_exists, "world_error::already_exists"},
    }, world_error::internal, {
        {::refrain::error_code::unknown, static_cast<::refrain_status>(world_error::internal)},
        {::refrain::error_code::not_found, static_cast<::refrain_status>(world_error::chunk_not_loaded)},
        {::refrain::error_code::invalid_argument, static_cast<::refrain_status>(world_error::out_of_bounds)},
        {::refrain::error_code::unsupported, static_cast<::refrain_status>(world_error::not_implemented)},
        {::refrain::error_code::already_exists, static_cast<::refrain_status>(world_error::already_exists)},
    }
};
[[nodiscard]] constexpr auto operator==(const ::refrain::error &failure, world_error value) noexcept -> bool {
    return failure.code == world_error_domain.code(value);
}
[[nodiscard]] constexpr auto operator==(world_error value, const ::refrain::error &failure) noexcept -> bool {
    return failure == value;
}

/// Kind of residency ticket held on a chunk column.
enum class ticket_kind : std::uint32_t { // enum 'ticket_kind'
    player = 0,
    spawn = 1,
    forced = 2,
    portal = 3,
};

using world_config = ::refrain_services_world_world_config;
/// Zero-initialized `world_config` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_world_config() noexcept -> world_config {
    world_config value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// What the world provider declares about how its state is served.
using world_capabilities = ::refrain_services_world_world_capabilities;
/// Zero-initialized `world_capabilities` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_world_capabilities() noexcept -> world_capabilities {
    world_capabilities value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Read-only projection of the world's level record. A provider resolves it
/// from the store it was handed; nothing here lets a provider open the level
/// directory itself.
using level_info = ::refrain_services_world_level_info;
/// Zero-initialized `level_info` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_level_info() noexcept -> level_info {
    level_info value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Boot projection of the world level. `has_chunks` is true once the store
/// holds a chunk, which tells the runtime that the spawn area does not need to
/// be filled.
using level_projection = ::refrain_services_world_level_projection;
/// Zero-initialized `level_projection` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_level_projection() noexcept -> level_projection {
    level_projection value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Distance-adaptive zstd settings a provider applies to the chunks it stores.
/// Levels are zstd compression levels; radii are horizontal chunk distances
/// from the player. A chunk inside `near_radius` is stored with `near_level`,
/// one inside `mid_radius` with `mid_level`, and everything beyond with
/// `far_level`.
using zstd_policy = ::refrain_services_world_zstd_policy;
/// Zero-initialized `zstd_policy` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_zstd_policy() noexcept -> zstd_policy {
    zstd_policy value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Result of checking the stored column that holds a position for a spawn
/// body. `stored` is false when no stored column holds the position.
using spawn_check = ::refrain_services_world_spawn_check;
/// Zero-initialized `spawn_check` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_spawn_check() noexcept -> spawn_check {
    spawn_check value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Surface spawn position selected from stored columns, or `found = false`
/// when no supported cell exists in the search square.
using surface_spawn = ::refrain_services_world_surface_spawn;
/// Zero-initialized `surface_spawn` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_surface_spawn() noexcept -> surface_spawn {
    surface_spawn value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// One loaded column that holds no ticket, as the residency sweep sees it.
using resident_column = ::refrain_services_world_resident_column;
/// Zero-initialized `resident_column` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_resident_column() noexcept -> resident_column {
    resident_column value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// One loaded column encoded for a consumer that keeps no in-process world.
/// The payload is the canonical RWF chunk TLV with inline palette keys; the
/// consumer resolves the palette keys to its runtime ids through `intern_block`.
using chunk_payload = ::refrain_services_world_chunk_payload;
/// Zero-initialized `chunk_payload` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_chunk_payload() noexcept -> chunk_payload {
    chunk_payload value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// One detached dirty column queued for the store writer. The payload is the
/// canonical RWF chunk TLV with inline palette keys.
using snapshot_payload = ::refrain_services_world_snapshot_payload;
/// Zero-initialized `snapshot_payload` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_snapshot_payload() noexcept -> snapshot_payload {
    snapshot_payload value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Borrowed batch of dirty columns; valid until the next snapshot call.
using snapshot_batch = ::refrain_services_world_snapshot_batch;
/// Zero-initialized `snapshot_batch` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_snapshot_batch() noexcept -> snapshot_batch {
    snapshot_batch value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Lightweight descriptor of one captured dirty column. The provider keeps
/// the detached copy behind `token` until `snapshot_encode` or
/// `snapshot_release` consumes it.
using snapshot_capture_entry = ::refrain_services_world_snapshot_capture_entry;
/// Zero-initialized `snapshot_capture_entry` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_snapshot_capture_entry() noexcept -> snapshot_capture_entry {
    snapshot_capture_entry value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Borrowed batch of dirty column descriptors; valid until the next snapshot
/// capture call.
using snapshot_capture_batch = ::refrain_services_world_snapshot_capture_batch;
/// Zero-initialized `snapshot_capture_batch` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_snapshot_capture_batch() noexcept -> snapshot_capture_batch {
    snapshot_capture_batch value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// One captured dirty column encoded for the store writer. The payload is the
/// canonical RWF chunk TLV with inline palette keys.
using snapshot_encoded = ::refrain_services_world_snapshot_encoded;
/// Zero-initialized `snapshot_encoded` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_snapshot_encoded() noexcept -> snapshot_encoded {
    snapshot_encoded value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Written snapshot ack: clears the dirty flag while the revision matches.
using snapshot_ack = ::refrain_services_world_snapshot_ack;
/// Zero-initialized `snapshot_ack` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_snapshot_ack() noexcept -> snapshot_ack {
    snapshot_ack value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Editable gameplay subset of the level record.
using gameplay_settings = ::refrain_services_world_gameplay_settings;
/// Zero-initialized `gameplay_settings` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_gameplay_settings() noexcept -> gameplay_settings {
    gameplay_settings value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Clock and weather projection of the overworld level.
using clock_state = ::refrain_services_world_clock_state;
/// Zero-initialized `clock_state` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_clock_state() noexcept -> clock_state {
    clock_state value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// One item rule passed by the runtime so a provider can apply the same stack
/// limits and durability the first-party item model uses.
using item_rule = ::refrain_services_world_item_rule;
/// Zero-initialized `item_rule` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_item_rule() noexcept -> item_rule {
    item_rule value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Statistics of one aux object store after compaction.
using object_store_stats = ::refrain_services_world_object_store_stats;
/// Zero-initialized `object_store_stats` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_object_store_stats() noexcept -> object_store_stats {
    object_store_stats value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
using world_compact = ::refrain_services_world_world_compact;
/// Zero-initialized `world_compact` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_world_compact() noexcept -> world_compact {
    world_compact value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Outcome of a completed in-place palette rebuild.
using palette_maintenance_report = ::refrain_services_world_palette_maintenance_report;
/// Zero-initialized `palette_maintenance_report` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_palette_maintenance_report() noexcept -> palette_maintenance_report {
    palette_maintenance_report value{};
    ::refrain::contracts::init_struct(value);
    return value;
}

static_assert(sizeof(world_config) == 96);
static_assert(alignof(world_config) == 8);
static_assert(offsetof(world_config, struct_size) == 0);
static_assert(offsetof(world_config, storage) == 8);
static_assert(offsetof(world_config, seed) == 64);
static_assert(offsetof(world_config, aggregate) == 72);
static_assert(sizeof(world_capabilities) == 8);
static_assert(alignof(world_capabilities) == 4);
static_assert(offsetof(world_capabilities, struct_size) == 0);
static_assert(offsetof(world_capabilities, in_process_world) == 4);
static_assert(sizeof(level_info) == 72);
static_assert(alignof(level_info) == 8);
static_assert(offsetof(level_info, struct_size) == 0);
static_assert(offsetof(level_info, data_version) == 4);
static_assert(offsetof(level_info, seed) == 8);
static_assert(offsetof(level_info, spawn_x) == 16);
static_assert(offsetof(level_info, spawn_y) == 20);
static_assert(offsetof(level_info, spawn_z) == 24);
static_assert(offsetof(level_info, time) == 32);
static_assert(offsetof(level_info, level_name) == 40);
static_assert(offsetof(level_info, game_mode) == 56);
static_assert(offsetof(level_info, hardcore) == 60);
static_assert(offsetof(level_info, difficulty) == 64);
static_assert(offsetof(level_info, difficulty_locked) == 68);
static_assert(sizeof(level_projection) == 88);
static_assert(alignof(level_projection) == 8);
static_assert(offsetof(level_projection, struct_size) == 0);
static_assert(offsetof(level_projection, level) == 8);
static_assert(offsetof(level_projection, has_chunks) == 80);
static_assert(sizeof(zstd_policy) == 24);
static_assert(alignof(zstd_policy) == 4);
static_assert(offsetof(zstd_policy, struct_size) == 0);
static_assert(offsetof(zstd_policy, near_level) == 4);
static_assert(offsetof(zstd_policy, mid_level) == 8);
static_assert(offsetof(zstd_policy, far_level) == 12);
static_assert(offsetof(zstd_policy, near_radius) == 16);
static_assert(offsetof(zstd_policy, mid_radius) == 20);
static_assert(sizeof(spawn_check) == 8);
static_assert(alignof(spawn_check) == 4);
static_assert(offsetof(spawn_check, struct_size) == 0);
static_assert(offsetof(spawn_check, stored) == 4);
static_assert(offsetof(spawn_check, free) == 5);
static_assert(sizeof(surface_spawn) == 20);
static_assert(alignof(surface_spawn) == 4);
static_assert(offsetof(surface_spawn, struct_size) == 0);
static_assert(offsetof(surface_spawn, found) == 4);
static_assert(offsetof(surface_spawn, x) == 8);
static_assert(offsetof(surface_spawn, y) == 12);
static_assert(offsetof(surface_spawn, z) == 16);
static_assert(sizeof(resident_column) == 20);
static_assert(alignof(resident_column) == 4);
static_assert(offsetof(resident_column, struct_size) == 0);
static_assert(offsetof(resident_column, pos) == 4);
static_assert(offsetof(resident_column, dirty) == 16);
static_assert(sizeof(chunk_payload) == 48);
static_assert(alignof(chunk_payload) == 8);
static_assert(offsetof(chunk_payload, struct_size) == 0);
static_assert(offsetof(chunk_payload, pos) == 4);
static_assert(offsetof(chunk_payload, revision) == 16);
static_assert(offsetof(chunk_payload, dirty) == 24);
static_assert(offsetof(chunk_payload, payload) == 32);
static_assert(sizeof(snapshot_payload) == 48);
static_assert(alignof(snapshot_payload) == 8);
static_assert(offsetof(snapshot_payload, struct_size) == 0);
static_assert(offsetof(snapshot_payload, pos) == 4);
static_assert(offsetof(snapshot_payload, revision) == 16);
static_assert(offsetof(snapshot_payload, zstd_level) == 24);
static_assert(offsetof(snapshot_payload, payload) == 32);
static_assert(sizeof(snapshot_batch) == 24);
static_assert(alignof(snapshot_batch) == 8);
static_assert(offsetof(snapshot_batch, struct_size) == 0);
static_assert(offsetof(snapshot_batch, entries) == 8);
static_assert(sizeof(snapshot_capture_entry) == 40);
static_assert(alignof(snapshot_capture_entry) == 8);
static_assert(offsetof(snapshot_capture_entry, struct_size) == 0);
static_assert(offsetof(snapshot_capture_entry, pos) == 4);
static_assert(offsetof(snapshot_capture_entry, revision) == 16);
static_assert(offsetof(snapshot_capture_entry, zstd_level) == 24);
static_assert(offsetof(snapshot_capture_entry, token) == 32);
static_assert(sizeof(snapshot_capture_batch) == 24);
static_assert(alignof(snapshot_capture_batch) == 8);
static_assert(offsetof(snapshot_capture_batch, struct_size) == 0);
static_assert(offsetof(snapshot_capture_batch, entries) == 8);
static_assert(sizeof(snapshot_encoded) == 24);
static_assert(alignof(snapshot_encoded) == 8);
static_assert(offsetof(snapshot_encoded, struct_size) == 0);
static_assert(offsetof(snapshot_encoded, payload) == 8);
static_assert(sizeof(snapshot_ack) == 24);
static_assert(alignof(snapshot_ack) == 8);
static_assert(offsetof(snapshot_ack, struct_size) == 0);
static_assert(offsetof(snapshot_ack, pos) == 4);
static_assert(offsetof(snapshot_ack, revision) == 16);
static_assert(sizeof(gameplay_settings) == 20);
static_assert(alignof(gameplay_settings) == 4);
static_assert(offsetof(gameplay_settings, struct_size) == 0);
static_assert(offsetof(gameplay_settings, game_mode) == 4);
static_assert(offsetof(gameplay_settings, hardcore) == 8);
static_assert(offsetof(gameplay_settings, difficulty) == 12);
static_assert(offsetof(gameplay_settings, difficulty_locked) == 16);
static_assert(sizeof(clock_state) == 56);
static_assert(alignof(clock_state) == 8);
static_assert(offsetof(clock_state, struct_size) == 0);
static_assert(offsetof(clock_state, game_time) == 8);
static_assert(offsetof(clock_state, total_ticks) == 16);
static_assert(offsetof(clock_state, partial_tick) == 24);
static_assert(offsetof(clock_state, rate) == 28);
static_assert(offsetof(clock_state, paused) == 32);
static_assert(offsetof(clock_state, raining) == 33);
static_assert(offsetof(clock_state, thundering) == 34);
static_assert(offsetof(clock_state, rain_time) == 36);
static_assert(offsetof(clock_state, thunder_time) == 40);
static_assert(offsetof(clock_state, clear_weather_time) == 44);
static_assert(offsetof(clock_state, rain_level) == 48);
static_assert(offsetof(clock_state, thunder_level) == 52);
static_assert(sizeof(item_rule) == 32);
static_assert(alignof(item_rule) == 8);
static_assert(offsetof(item_rule, struct_size) == 0);
static_assert(offsetof(item_rule, name) == 8);
static_assert(offsetof(item_rule, max_stack_size) == 24);
static_assert(offsetof(item_rule, max_damage) == 28);
static_assert(sizeof(object_store_stats) == 40);
static_assert(alignof(object_store_stats) == 8);
static_assert(offsetof(object_store_stats, struct_size) == 0);
static_assert(offsetof(object_store_stats, objects) == 8);
static_assert(offsetof(object_store_stats, segments) == 16);
static_assert(offsetof(object_store_stats, live_bytes) == 24);
static_assert(offsetof(object_store_stats, garbage_bytes) == 32);
static_assert(sizeof(world_compact) == 96);
static_assert(alignof(world_compact) == 8);
static_assert(offsetof(world_compact, struct_size) == 0);
static_assert(offsetof(world_compact, objects) == 8);
static_assert(offsetof(world_compact, blobs) == 48);
static_assert(offsetof(world_compact, repaired) == 88);
static_assert(sizeof(palette_maintenance_report) == 64);
static_assert(alignof(palette_maintenance_report) == 8);
static_assert(offsetof(palette_maintenance_report, struct_size) == 0);
static_assert(offsetof(palette_maintenance_report, entries_before) == 8);
static_assert(offsetof(palette_maintenance_report, entries_after) == 16);
static_assert(offsetof(palette_maintenance_report, chunks) == 24);
static_assert(offsetof(palette_maintenance_report, regions) == 32);
static_assert(offsetof(palette_maintenance_report, bytes_before) == 40);
static_assert(offsetof(palette_maintenance_report, bytes_after) == 48);
static_assert(offsetof(palette_maintenance_report, recovered) == 56);

inline constexpr std::string_view service_id = "refrain:world";
inline constexpr std::uint32_t abi_major = 1;
inline constexpr std::uint32_t abi_minor = 7;
inline constexpr std::uint32_t abi_patch = 0;
inline constexpr ::refrain::contracts::side_kind side = ::refrain::contracts::side_kind::server;
inline constexpr ::refrain::contracts::thread_kind thread = ::refrain::contracts::thread_kind::sim;
inline constexpr ::refrain::contracts::composition_kind composition = ::refrain::contracts::composition_kind::exclusive;
inline constexpr std::string_view scope = "per_world";
inline constexpr bool isolatable = true;
inline constexpr std::string_view capabilities = "lighting,heightmaps,block_entities,restart-required";
inline constexpr std::string_view required_services = "refrain:core>=1.0.0,refrain:data.packs>=1.0.0,refrain:storage>=2.0.0,refrain:sim>=1.4.0";
inline constexpr std::string_view service_ids[] = {"refrain:world"};

/// Type-safe wrapper around `refrain_services_world_vtable`. The provider (host) owns the table and `self`; this class is a borrowed call surface.
class provider final {
  public:
    provider(const ::refrain_services_world_vtable &table, void *self) noexcept
        : table_{&table}, self_{self} {}

    provider(const provider &) = delete;
    auto operator=(const provider &) -> provider & = delete;

    [[nodiscard]] auto table() const noexcept
        -> const ::refrain_services_world_vtable & {
        return *table_;
    }

    [[nodiscard]] auto self() const noexcept -> void * {
        return self_;
    }

    /// Open the singleton world over the given store. The provider owns the
    /// world until `close_world`; the server hosts exactly one world.
    [[nodiscard]] auto open_world(const ::refrain::services::world::world_config &config) const -> ::refrain::result<void> {
        const auto abi_config = ::refrain::contracts::with_struct_size(config);
        if (const auto code = table_->open_world(self_, &abi_config); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    [[nodiscard]] auto close_world() const -> ::refrain::result<void> {
        if (const auto code = table_->close_world(self_); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Borrowed view of a loaded chunk; invalid after the chunk unloads.
    [[nodiscard]] auto chunk_at(const ::refrain::core::chunk_pos &pos) const -> ::refrain::result<::refrain::core::chunk_view> {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        ::refrain_core_chunk_view value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->chunk_at(self_, &abi_pos, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Block state id at `pos`; 0 is the provider's air id.
    [[nodiscard]] auto block_at(const ::refrain::core::block_pos &pos) const -> std::uint32_t {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        return static_cast<std::uint32_t>(table_->block_at(self_, &abi_pos));
    }

    /// Maximum motion-blocking height at the column, in world Y coordinates.
    [[nodiscard]] auto height_at(const ::refrain::core::block_pos &pos) const -> std::int32_t {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        return static_cast<std::int32_t>(table_->height_at(self_, &abi_pos));
    }

    /// True once the chunk reached the provider's "full" status.
    [[nodiscard]] auto is_chunk_loaded(const ::refrain::core::chunk_pos &pos) const -> bool {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        return (table_->is_chunk_loaded(self_, &abi_pos) != 0);
    }

    /// Batched block mutation; returns the number of applied changes. Changes
    /// are committed at the next tick boundary, not immediately.
    [[nodiscard]] auto apply_block_changes(std::span<const ::refrain::core::block_change> changes) const -> ::refrain::result<std::uint32_t> {
        ::uint32_t value{};
        if (const auto code = table_->apply_block_changes(self_, refrain_core_slice_block_change{changes.data(), static_cast<std::uint64_t>(changes.size())}, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return static_cast<std::uint32_t>(value);
    }

    /// World tick counter (monotonic, survives save/load).
    [[nodiscard]] auto world_tick() const -> std::int64_t {
        return static_cast<std::int64_t>(table_->world_tick(self_));
    }

    /// Read-only boot projection: the level record and whether the world
    /// already holds a chunk. The provider answers from the store it was
    /// opened over; the level directory stays private to the storage provider.
    [[nodiscard]] auto level() const -> ::refrain::result<::refrain::services::world::level_projection> {
        ::refrain_services_world_level_projection value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->level(self_, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Optional. Effective zstd level the provider stores chunks with; a
    /// provider that does not apply compression settings leaves the slot
    /// empty.
    [[nodiscard]] auto zstd_level() const -> std::int32_t {
        return static_cast<std::int32_t>(table_->zstd_level(self_));
    }

    /// Optional. Replace the zstd level chunks are stored with. A provider
    /// that does not apply compression settings leaves the slot empty, which
    /// means the setting does not apply to it rather than that the call
    /// failed.
    [[nodiscard]] auto set_zstd_level(std::int32_t level) const -> ::refrain::result<void> {
        if (const auto code = table_->set_zstd_level(self_, level); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Optional. Replace the distance-adaptive zstd policy. A provider that
    /// does not apply compression settings leaves the slot empty, which means
    /// the setting does not apply to it rather than that the call failed.
    [[nodiscard]] auto set_zstd_policy(const ::refrain::services::world::zstd_policy &policy) const -> ::refrain::result<void> {
        const auto abi_policy = ::refrain::contracts::with_struct_size(policy);
        if (const auto code = table_->set_zstd_policy(self_, &abi_policy); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Number of chunks the provider keeps resident.
    [[nodiscard]] auto loaded_chunks() const -> std::uint64_t {
        return static_cast<std::uint64_t>(table_->loaded_chunks(self_));
    }

    /// True when the column is resident in the provider's live world.
    [[nodiscard]] auto column_loaded(const ::refrain::core::chunk_pos &pos) const -> bool {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        return (table_->column_loaded(self_, &abi_pos) != 0);
    }

    /// True when the store holds a saved column at `pos`.
    [[nodiscard]] auto chunk_stored(const ::refrain::core::chunk_pos &pos) const -> bool {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        return (table_->chunk_stored(self_, &abi_pos) != 0);
    }

    /// Add one residency ticket and load the column.
    [[nodiscard]] auto add_ticket(const ::refrain::core::chunk_pos &pos, ::refrain::services::world::ticket_kind kind) const -> ::refrain::result<void> {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        if (const auto code = table_->add_ticket(self_, &abi_pos, static_cast<refrain_services_world_ticket_kind>(kind)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    [[nodiscard]] auto ticket_count(const ::refrain::core::chunk_pos &pos) const -> std::uint32_t {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        return static_cast<std::uint32_t>(table_->ticket_count(self_, &abi_pos));
    }

    /// Record one residency ticket without requiring the column to exist.
    [[nodiscard]] auto hold_ticket(const ::refrain::core::chunk_pos &pos, ::refrain::services::world::ticket_kind kind) const -> ::refrain::result<void> {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        if (const auto code = table_->hold_ticket(self_, &abi_pos, static_cast<refrain_services_world_ticket_kind>(kind)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Release one residency ticket.
    [[nodiscard]] auto remove_ticket(const ::refrain::core::chunk_pos &pos) const -> ::refrain::result<void> {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        if (const auto code = table_->remove_ticket(self_, &abi_pos); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Flush every dirty column of `positions` and drop it from memory.
    [[nodiscard]] auto unload_chunks(std::span<const ::refrain::core::chunk_pos> positions, bool commit) const -> ::refrain::result<void> {
        if (const auto code = table_->unload_chunks(self_, refrain_core_slice_chunk_pos{positions.data(), static_cast<std::uint64_t>(positions.size())}, static_cast<std::uint8_t>(commit)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Loaded column count in ascending position order.
    [[nodiscard]] auto resident_count() const -> std::uint64_t {
        return static_cast<std::uint64_t>(table_->resident_count(self_));
    }

    /// Loaded column at `index` in ascending position order.
    [[nodiscard]] auto resident_at(std::uint64_t index, ::refrain::core::chunk_pos &pos) const -> ::refrain::result<void> {
        ::refrain::contracts::init_struct(pos);
        if (const auto code = table_->resident_at(self_, index, &pos); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Loaded column count with no ticket, in ascending position order.
    [[nodiscard]] auto unticketed_count() const -> std::uint64_t {
        return static_cast<std::uint64_t>(table_->unticketed_count(self_));
    }

    /// Unticketed column at `index` in ascending position order.
    [[nodiscard]] auto unticketed_at(std::uint64_t index, ::refrain::services::world::resident_column &column) const -> ::refrain::result<void> {
        ::refrain::contracts::init_struct(column);
        if (const auto code = table_->unticketed_at(self_, index, &column); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Load or adopt one column and encode its current runtime state as a
    /// self-contained payload for a consumer without an in-process world.
    [[nodiscard]] auto chunk_payload(const ::refrain::core::chunk_pos &pos) const -> ::refrain::result<::refrain::services::world::chunk_payload> {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        ::refrain_services_world_chunk_payload value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->chunk_payload(self_, &abi_pos, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Adopt a generated column encoded by the runtime. Fails with
    /// `already_exists` when the column is already loaded.
    [[nodiscard]] auto chunk_insert(const ::refrain::core::chunk_pos &pos, std::span<const std::uint8_t> payload) const -> ::refrain::result<void> {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        if (const auto code = table_->chunk_insert(self_, &abi_pos, ::refrain::contracts::to_borrowed(payload)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Canonical state key for a runtime block-state id; empty when unknown.
    [[nodiscard]] auto block_key(std::uint32_t state) const -> std::string_view {
        return ::refrain::contracts::as_string_view(table_->block_key(self_, state));
    }

    /// Intern a canonical state key and return its runtime block-state id.
    [[nodiscard]] auto intern_block(std::string_view key) const -> ::refrain::result<std::uint32_t> {
        ::uint32_t value{};
        if (const auto code = table_->intern_block(self_, ::refrain::contracts::to_borrowed(key), &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return static_cast<std::uint32_t>(value);
    }

    /// Number of block-state ids in the provider's registry.
    [[nodiscard]] auto block_state_count() const -> std::uint32_t {
        return static_cast<std::uint32_t>(table_->block_state_count(self_));
    }

    /// Detached encoded snapshot of every dirty column.
    [[nodiscard]] auto snapshot_pending() const -> ::refrain::result<::refrain::services::world::snapshot_batch> {
        ::refrain_services_world_snapshot_batch value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->snapshot_pending(self_, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Clear the dirty flag of each acknowledged column whose revision still
    /// matches.
    auto mark_clean(std::span<const ::refrain::services::world::snapshot_ack> entries) const -> void {
        table_->mark_clean(self_, refrain_services_world_slice_snapshot_ack{entries.data(), static_cast<std::uint64_t>(entries.size())});
    }

    /// Compact the auxiliary object and blob stores.
    [[nodiscard]] auto compact_stores() const -> ::refrain::result<::refrain::services::world::world_compact> {
        ::refrain_services_world_world_compact value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->compact_stores(self_, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Compact region files reaching the garbage thresholds.
    [[nodiscard]] auto compact_regions(std::uint64_t min_bytes, std::uint32_t min_percent) const -> ::refrain::result<std::uint64_t> {
        ::uint64_t value{};
        if (const auto code = table_->compact_regions(self_, min_bytes, min_percent, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return static_cast<std::uint64_t>(value);
    }

    /// Rebuild the world palette in place and return the report.
    [[nodiscard]] auto rebuild_palette(std::uint32_t threads) const -> ::refrain::result<::refrain::services::world::palette_maintenance_report> {
        ::refrain_services_world_palette_maintenance_report value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->rebuild_palette(self_, threads, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Read the editable gameplay subset of the level record.
    [[nodiscard]] auto read_gameplay() const -> ::refrain::result<::refrain::services::world::gameplay_settings> {
        ::refrain_services_world_gameplay_settings value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->read_gameplay(self_, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Write the editable gameplay subset of the level record.
    [[nodiscard]] auto write_gameplay(const ::refrain::services::world::gameplay_settings &settings) const -> ::refrain::result<void> {
        const auto abi_settings = ::refrain::contracts::with_struct_size(settings);
        if (const auto code = table_->write_gameplay(self_, &abi_settings); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Reseed the provider's deterministic RNG and weather streams.
    auto seed(std::uint64_t value) const -> void {
        table_->seed(self_, value);
    }

    /// Optional. Apply the runtime's item rules so the provider's stack
    /// limits and durability match the content tables. A provider that owns
    /// its item model leaves the slot empty, which means the call does not
    /// apply to it rather than that the call failed.
    [[nodiscard]] auto set_item_table(std::span<const ::refrain::services::world::item_rule> entries) const -> ::refrain::result<void> {
        if (const auto code = table_->set_item_table(self_, refrain_services_world_slice_item_rule{entries.data(), static_cast<std::uint64_t>(entries.size())}); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// True while the level record carries an unfinished fresh-world surface
    /// spawn resolution.
    [[nodiscard]] auto spawn_resolution_pending() const -> ::refrain::result<bool> {
        ::uint8_t value{};
        if (const auto code = table_->spawn_resolution_pending(self_, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return (value != 0);
    }

    /// Set or clear the pending fresh-world spawn resolution marker.
    [[nodiscard]] auto set_spawn_resolution_pending(bool pending) const -> ::refrain::result<void> {
        if (const auto code = table_->set_spawn_resolution_pending(self_, static_cast<std::uint8_t>(pending)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Check the stored column for a spawn body at `pos`.
    [[nodiscard]] auto stored_spawn_free(const ::refrain::core::block_pos &pos) const -> ::refrain::result<::refrain::services::world::spawn_check> {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        ::refrain_services_world_spawn_check value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->stored_spawn_free(self_, &abi_pos, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Select a safe surface spawn around `center` from stored columns.
    [[nodiscard]] auto locate_surface_spawn(const ::refrain::core::chunk_pos &center, std::int32_t chunk_radius) const -> ::refrain::result<::refrain::services::world::surface_spawn> {
        const auto abi_center = ::refrain::contracts::with_struct_size(center);
        ::refrain_services_world_surface_spawn value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->locate_surface_spawn(self_, &abi_center, chunk_radius, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Replace the persisted spawn position.
    [[nodiscard]] auto write_spawn(std::int32_t x, std::int32_t y, std::int32_t z) const -> ::refrain::result<void> {
        if (const auto code = table_->write_spawn(self_, x, y, z); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Replace the persisted spawn position and clear the pending resolution
    /// marker in one rewrite.
    [[nodiscard]] auto write_resolved_spawn(std::int32_t x, std::int32_t y, std::int32_t z) const -> ::refrain::result<void> {
        if (const auto code = table_->write_resolved_spawn(self_, x, y, z); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Lightweight revision query for one loaded or stored column. Resolves
    /// the column when necessary without encoding its payload.
    [[nodiscard]] auto chunk_revision(const ::refrain::core::chunk_pos &pos) const -> ::refrain::result<std::uint64_t> {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        ::uint64_t value{};
        if (const auto code = table_->chunk_revision(self_, &abi_pos, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return static_cast<std::uint64_t>(value);
    }

    /// Detach a copy of every dirty column on the simulation thread and return
    /// descriptors that the store writer can encode later.
    [[nodiscard]] auto snapshot_capture() const -> ::refrain::result<::refrain::services::world::snapshot_capture_batch> {
        ::refrain_services_world_snapshot_capture_batch value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->snapshot_capture(self_, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Encode and consume one captured dirty column on the calling thread.
    [[nodiscard]] auto snapshot_encode(std::uint64_t token) const -> ::refrain::result<::refrain::services::world::snapshot_encoded> {
        ::refrain_services_world_snapshot_encoded value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->snapshot_encode(self_, token, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Drop one captured dirty column without encoding it.
    auto snapshot_release(std::uint64_t token) const -> void {
        table_->snapshot_release(self_, token);
    }

    /// Persist the world clock and weather saved data and commit the store.
    [[nodiscard]] auto store_clock_state() const -> ::refrain::result<void> {
        if (const auto code = table_->store_clock_state(self_); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Install a serialized block-light table in the world provider's chunk
    /// and light state. The payload is the provider-independent form produced
    /// by the simulation's light table serializer.
    [[nodiscard]] auto set_block_light_table(std::span<const std::uint8_t> payload) const -> ::refrain::result<void> {
        if (const auto code = table_->set_block_light_table(self_, ::refrain::contracts::to_borrowed(payload)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// True when the loaded or stored column at `pos` has unsaved edits.
    [[nodiscard]] auto chunk_dirty(const ::refrain::core::chunk_pos &pos) const -> ::refrain::result<bool> {
        const auto abi_pos = ::refrain::contracts::with_struct_size(pos);
        ::uint8_t value{};
        if (const auto code = table_->chunk_dirty(self_, &abi_pos, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return (value != 0);
    }

    /// Read the overworld clock and weather snapshot.
    [[nodiscard]] auto clock_state() const -> ::refrain::result<::refrain::services::world::clock_state> {
        ::refrain_services_world_clock_state value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->clock_state(self_, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Move the daylight clock to `ticks` and reset its fractional carry.
    [[nodiscard]] auto set_clock_ticks(std::int64_t ticks) const -> ::refrain::result<void> {
        if (const auto code = table_->set_clock_ticks(self_, ticks); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Advance the daylight clock by `ticks` and reset its fractional carry.
    /// The total never drops below zero.
    [[nodiscard]] auto add_clock_ticks(std::int64_t ticks) const -> ::refrain::result<void> {
        if (const auto code = table_->add_clock_ticks(self_, ticks); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Pause or resume the daylight clock.
    [[nodiscard]] auto set_clock_paused(bool paused) const -> ::refrain::result<void> {
        if (const auto code = table_->set_clock_paused(self_, static_cast<std::uint8_t>(paused)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Set the weather flags and transition timers. A negative duration is
    /// stored as zero so the state machine resamples that timer.
    [[nodiscard]] auto set_weather(bool raining, bool thundering, std::int32_t clear_time, std::int32_t rain_duration, std::int32_t thunder_duration) const -> ::refrain::result<void> {
        if (const auto code = table_->set_weather(self_, static_cast<std::uint8_t>(raining), static_cast<std::uint8_t>(thundering), clear_time, rain_duration, thunder_duration); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// What this provider declares about how its world state is served. The
    /// runtime asks the provider instead of inferring the answer from a
    /// provider id; the answer is stable for the provider's lifetime.
    /// Appended after the 1.5.0 slots: a consumer built against the older
    /// layout keeps dispatching every slot at its recorded offset, and the
    /// probe is offered only when `struct_size` reaches this declaration.
    [[nodiscard]] auto capabilities() const -> ::refrain::result<::refrain::services::world::world_capabilities> {
        ::refrain_services_world_world_capabilities value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->capabilities(self_, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::world::world_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

  private:
    const ::refrain_services_world_vtable *table_;
    void *self_;
};

inline constexpr std::array<::refrain::core::schedule::task_descriptor, 0>
    schedule_tasks{};

} // namespace refrain::services::world

#endif // REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_WORLD_HPP
