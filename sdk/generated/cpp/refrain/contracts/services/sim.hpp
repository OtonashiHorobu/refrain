// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: 8d1fec304c2c9a5d

#ifndef REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_SIM_HPP
#define REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_SIM_HPP

#include <refrain/contracts/services/sim_abi.h>
#include <refrain/contracts/abi.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <refrain/contracts/core.hpp>
#include <refrain/contracts/services/storage.hpp>
#include <refrain/contracts/event.hpp>
#include <refrain/core/event.hpp>
#include <functional>
#include <refrain/core/error.hpp>
#include <refrain/error.hpp>
#include <refrain/core/error_domain.hpp>
#include <refrain/core/schedule.hpp>

namespace refrain::services::sim {

enum class sim_error : std::uint32_t { // enum 'sim_error'
    invalid_handle = 1,
    already_open = 2,
    not_found = 3,
    io_error = 4,
    internal = 5,
    out_of_bounds = 6,
    invalid_argument = 7,
    storage_unavailable = 8,
};

inline constexpr ::refrain::core::error_domain<sim_error, 8, 5> sim_error_domain{
    15U, {
        {sim_error::invalid_handle, "sim_error::invalid_handle"},
        {sim_error::already_open, "sim_error::already_open"},
        {sim_error::not_found, "sim_error::not_found"},
        {sim_error::io_error, "sim_error::io_error"},
        {sim_error::internal, "sim_error::internal"},
        {sim_error::out_of_bounds, "sim_error::out_of_bounds"},
        {sim_error::invalid_argument, "sim_error::invalid_argument"},
        {sim_error::storage_unavailable, "sim_error::storage_unavailable"},
    }, sim_error::internal, {
        {::refrain::error_code::unknown, static_cast<::refrain_status>(sim_error::internal)},
        {::refrain::error_code::already_exists, static_cast<::refrain_status>(sim_error::already_open)},
        {::refrain::error_code::invalid_argument, static_cast<::refrain_status>(sim_error::invalid_handle)},
        {::refrain::error_code::not_found, static_cast<::refrain_status>(sim_error::not_found)},
        {::refrain::error_code::io_error, static_cast<::refrain_status>(sim_error::io_error)},
    }
};
[[nodiscard]] constexpr auto operator==(const ::refrain::error &failure, sim_error value) noexcept -> bool {
    return failure.code == sim_error_domain.code(value);
}
[[nodiscard]] constexpr auto operator==(sim_error value, const ::refrain::error &failure) noexcept -> bool {
    return failure == value;
}

/// Outcome of one use of an inventory stack.
enum class damage_result : std::uint8_t { // enum 'damage_result'
    unchanged = 0,
    damaged = 1,
    broken = 2,
};

namespace detail {
struct sim_world_tag;
} // namespace detail

using sim_world = ::refrain::contracts::handle<detail::sim_world_tag>;

/// Notification callback for the events one sim world publishes. `payload`
/// points at the generated C ABI struct for `event_type` and is borrowed for
/// the duration of the callback. A null listener clears the previous one.
using sim_event_listener = void (*)(void * userdata, std::uint64_t event_type, void * payload, std::uint64_t size);

/// Published once per tick, after the player/RNG step.
struct tick_event {
    std::int64_t tick;
};

static_assert(sizeof(tick_event) == 8);
static_assert(alignof(tick_event) == 8);
static_assert(offsetof(tick_event, tick) == 0);
inline constexpr std::string_view tick_event_id =
    "refrain:event/refrain/services/sim/tick_event";
inline constexpr std::uint64_t tick_event_type = REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_TYPE;
inline constexpr ::refrain::contracts::event_dispatch_mode tick_event_dispatch =
    ::refrain::contracts::event_dispatch_mode::emit;

/// One block mutation that changed the world, published once per applied
/// position in ascending position order.
struct block_changed {
    std::int32_t x;
    std::int32_t y;
    std::int32_t z;
    std::uint32_t old_state;
    std::uint32_t new_state;
};

static_assert(sizeof(block_changed) == 20);
static_assert(alignof(block_changed) == 4);
static_assert(offsetof(block_changed, x) == 0);
static_assert(offsetof(block_changed, y) == 4);
static_assert(offsetof(block_changed, z) == 8);
static_assert(offsetof(block_changed, old_state) == 12);
static_assert(offsetof(block_changed, new_state) == 16);
inline constexpr std::string_view block_changed_id =
    "refrain:event/refrain/services/sim/block_changed";
inline constexpr std::uint64_t block_changed_type = REFRAIN_SERVICES_SIM_EVENT_BLOCK_CHANGED_TYPE;
inline constexpr ::refrain::contracts::event_dispatch_mode block_changed_dispatch =
    ::refrain::contracts::event_dispatch_mode::emit;

/// An entity was added to the world.
struct entity_spawned {
    /// Process-local entity id.
    std::uint64_t id;
    /// Namespaced entity type key, for example `minecraft:pig`.
    std::string_view type;
    double x;
    double y;
    double z;
};

static_assert(sizeof(entity_spawned) == 48);
static_assert(alignof(entity_spawned) == 8);
static_assert(offsetof(entity_spawned, id) == 0);
static_assert(offsetof(entity_spawned, type) == 8);
static_assert(offsetof(entity_spawned, x) == 24);
static_assert(offsetof(entity_spawned, y) == 32);
static_assert(offsetof(entity_spawned, z) == 40);
inline constexpr std::string_view entity_spawned_id =
    "refrain:event/refrain/services/sim/entity_spawned";
inline constexpr std::uint64_t entity_spawned_type = REFRAIN_SERVICES_SIM_EVENT_ENTITY_SPAWNED_TYPE;
inline constexpr ::refrain::contracts::event_dispatch_mode entity_spawned_dispatch =
    ::refrain::contracts::event_dispatch_mode::emit;

/// An entity was removed from the world.
struct entity_removed {
    /// Process-local entity id.
    std::uint64_t id;
};

static_assert(sizeof(entity_removed) == 8);
static_assert(alignof(entity_removed) == 8);
static_assert(offsetof(entity_removed, id) == 0);
inline constexpr std::string_view entity_removed_id =
    "refrain:event/refrain/services/sim/entity_removed";
inline constexpr std::uint64_t entity_removed_type = REFRAIN_SERVICES_SIM_EVENT_ENTITY_REMOVED_TYPE;
inline constexpr ::refrain::contracts::event_dispatch_mode entity_removed_dispatch =
    ::refrain::contracts::event_dispatch_mode::emit;

using sim_config = ::refrain_services_sim_sim_config;
/// Zero-initialized `sim_config` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_sim_config() noexcept -> sim_config {
    sim_config value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// What the simulation provider declares about the live aggregate it owns.
using sim_capabilities = ::refrain_services_sim_sim_capabilities;
/// Zero-initialized `sim_capabilities` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_sim_capabilities() noexcept -> sim_capabilities {
    sim_capabilities value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// A borrowed reference to the aggregate behind one open sim world.
/// 
/// The simulation provider owns the aggregate: it creates the world object in
/// `open_world` and destroys it in `close_world`. A consumer holds this struct
/// only while the sim world stays open, never frees it, and cannot use it
/// after the provider closed that world.
using sim_aggregate = ::refrain_services_sim_sim_aggregate;
/// Zero-initialized `sim_aggregate` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_sim_aggregate() noexcept -> sim_aggregate {
    sim_aggregate value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Read-only projection of one player record. A provider fills it from the
/// record it owns; the name and the profile uuid are borrowed for the duration
/// of the call, like the level projection's level name.
using player_info = ::refrain_services_sim_player_info;
/// Zero-initialized `player_info` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_player_info() noexcept -> player_info {
    player_info value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Everything needed to register one player. The provider allocates the
/// entity id and keeps the record; the caller reads it back through the
/// projection.
using player_registration = ::refrain_services_sim_player_registration;
/// Zero-initialized `player_registration` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_player_registration() noexcept -> player_registration {
    player_registration value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// One item rule passed by the runtime so a provider can apply the same stack
/// limits and durability the runtime content tables describe.
using item_rule = ::refrain_services_sim_item_rule;
/// Zero-initialized `item_rule` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_item_rule() noexcept -> item_rule {
    item_rule value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Outcome of one reported player movement.
using player_move_result = ::refrain_services_sim_player_move_result;
/// Zero-initialized `player_move_result` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_player_move_result() noexcept -> player_move_result {
    player_move_result value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Read-only projection of one runtime entity.
using entity_info = ::refrain_services_sim_entity_info;
/// Zero-initialized `entity_info` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_entity_info() noexcept -> entity_info {
    entity_info value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// One light section changed since the previous drain.
using light_section_change = ::refrain_services_sim_light_section_change;
/// Zero-initialized `light_section_change` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_light_section_change() noexcept -> light_section_change {
    light_section_change value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Borrowed batch of block mutations drained since the previous call, in
/// application order.
using block_edit_batch = ::refrain_services_sim_block_edit_batch;
/// Zero-initialized `block_edit_batch` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_block_edit_batch() noexcept -> block_edit_batch {
    block_edit_batch value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Borrowed batch of changed light sections, in ascending column position and
/// section order.
using light_change_batch = ::refrain_services_sim_light_change_batch;
/// Zero-initialized `light_change_batch` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_light_change_batch() noexcept -> light_change_batch {
    light_change_batch value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// One enchantment entry in an inventory stack projection.
using inventory_enchantment = ::refrain_services_sim_inventory_enchantment;
/// Zero-initialized `inventory_enchantment` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_inventory_enchantment() noexcept -> inventory_enchantment {
    inventory_enchantment value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Projection of one inventory stack. The item, custom name and enchantment
/// strings are borrowed for the duration of the call.
using inventory_item = ::refrain_services_sim_inventory_item;
/// Zero-initialized `inventory_item` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_inventory_item() noexcept -> inventory_item {
    inventory_item value{};
    ::refrain::contracts::init_struct(value);
    return value;
}

static_assert(sizeof(sim_config) == 72);
static_assert(alignof(sim_config) == 8);
static_assert(offsetof(sim_config, struct_size) == 0);
static_assert(offsetof(sim_config, storage) == 8);
static_assert(offsetof(sim_config, seed) == 64);
static_assert(sizeof(sim_capabilities) == 8);
static_assert(alignof(sim_capabilities) == 4);
static_assert(offsetof(sim_capabilities, struct_size) == 0);
static_assert(offsetof(sim_capabilities, in_process_aggregate) == 4);
static_assert(sizeof(sim_aggregate) == 24);
static_assert(alignof(sim_aggregate) == 8);
static_assert(offsetof(sim_aggregate, struct_size) == 0);
static_assert(offsetof(sim_aggregate, aggregate) == 8);
static_assert(offsetof(sim_aggregate, layout) == 16);
static_assert(sizeof(player_info) == 160);
static_assert(alignof(player_info) == 8);
static_assert(offsetof(player_info, struct_size) == 0);
static_assert(offsetof(player_info, connection) == 8);
static_assert(offsetof(player_info, profile_id) == 16);
static_assert(offsetof(player_info, name) == 32);
static_assert(offsetof(player_info, world) == 48);
static_assert(offsetof(player_info, entity_id) == 64);
static_assert(offsetof(player_info, x) == 72);
static_assert(offsetof(player_info, y) == 80);
static_assert(offsetof(player_info, z) == 88);
static_assert(offsetof(player_info, yaw) == 96);
static_assert(offsetof(player_info, pitch) == 100);
static_assert(offsetof(player_info, on_ground) == 104);
static_assert(offsetof(player_info, game_mode) == 108);
static_assert(offsetof(player_info, health) == 112);
static_assert(offsetof(player_info, view_distance) == 116);
static_assert(offsetof(player_info, client_driven) == 120);
static_assert(offsetof(player_info, dead) == 121);
static_assert(offsetof(player_info, food_level) == 124);
static_assert(offsetof(player_info, saturation) == 128);
static_assert(offsetof(player_info, experience_progress) == 132);
static_assert(offsetof(player_info, experience_level) == 136);
static_assert(offsetof(player_info, total_experience) == 140);
static_assert(offsetof(player_info, last_attacker) == 144);
static_assert(offsetof(player_info, last_damage) == 152);
static_assert(offsetof(player_info, selected_slot) == 156);
static_assert(sizeof(player_registration) == 104);
static_assert(alignof(player_registration) == 8);
static_assert(offsetof(player_registration, struct_size) == 0);
static_assert(offsetof(player_registration, connection) == 8);
static_assert(offsetof(player_registration, profile_id) == 16);
static_assert(offsetof(player_registration, name) == 32);
static_assert(offsetof(player_registration, world) == 48);
static_assert(offsetof(player_registration, x) == 64);
static_assert(offsetof(player_registration, y) == 72);
static_assert(offsetof(player_registration, z) == 80);
static_assert(offsetof(player_registration, game_mode) == 88);
static_assert(offsetof(player_registration, inventory_slots) == 92);
static_assert(offsetof(player_registration, client_driven) == 96);
static_assert(sizeof(item_rule) == 32);
static_assert(alignof(item_rule) == 8);
static_assert(offsetof(item_rule, struct_size) == 0);
static_assert(offsetof(item_rule, name) == 8);
static_assert(offsetof(item_rule, max_stack_size) == 24);
static_assert(offsetof(item_rule, max_damage) == 28);
static_assert(sizeof(player_move_result) == 48);
static_assert(alignof(player_move_result) == 8);
static_assert(offsetof(player_move_result, struct_size) == 0);
static_assert(offsetof(player_move_result, corrected) == 4);
static_assert(offsetof(player_move_result, x) == 8);
static_assert(offsetof(player_move_result, y) == 16);
static_assert(offsetof(player_move_result, z) == 24);
static_assert(offsetof(player_move_result, yaw) == 32);
static_assert(offsetof(player_move_result, pitch) == 36);
static_assert(offsetof(player_move_result, view_distance) == 40);
static_assert(sizeof(entity_info) == 56);
static_assert(alignof(entity_info) == 8);
static_assert(offsetof(entity_info, struct_size) == 0);
static_assert(offsetof(entity_info, id) == 8);
static_assert(offsetof(entity_info, type) == 16);
static_assert(offsetof(entity_info, x) == 32);
static_assert(offsetof(entity_info, y) == 40);
static_assert(offsetof(entity_info, z) == 48);
static_assert(sizeof(light_section_change) == 20);
static_assert(alignof(light_section_change) == 4);
static_assert(offsetof(light_section_change, struct_size) == 0);
static_assert(offsetof(light_section_change, pos) == 4);
static_assert(offsetof(light_section_change, section_y) == 16);
static_assert(sizeof(block_edit_batch) == 24);
static_assert(alignof(block_edit_batch) == 8);
static_assert(offsetof(block_edit_batch, struct_size) == 0);
static_assert(offsetof(block_edit_batch, entries) == 8);
static_assert(sizeof(light_change_batch) == 24);
static_assert(alignof(light_change_batch) == 8);
static_assert(offsetof(light_change_batch, struct_size) == 0);
static_assert(offsetof(light_change_batch, entries) == 8);
static_assert(sizeof(inventory_enchantment) == 32);
static_assert(alignof(inventory_enchantment) == 8);
static_assert(offsetof(inventory_enchantment, struct_size) == 0);
static_assert(offsetof(inventory_enchantment, name) == 8);
static_assert(offsetof(inventory_enchantment, level) == 24);
static_assert(sizeof(inventory_item) == 64);
static_assert(alignof(inventory_item) == 8);
static_assert(offsetof(inventory_item, struct_size) == 0);
static_assert(offsetof(inventory_item, item) == 8);
static_assert(offsetof(inventory_item, count) == 24);
static_assert(offsetof(inventory_item, damage) == 28);
static_assert(offsetof(inventory_item, custom_name) == 32);
static_assert(offsetof(inventory_item, enchantments) == 48);

inline constexpr std::string_view service_id = "refrain:sim";
inline constexpr std::uint32_t abi_major = 1;
inline constexpr std::uint32_t abi_minor = 5;
inline constexpr std::uint32_t abi_patch = 0;
inline constexpr ::refrain::contracts::side_kind side = ::refrain::contracts::side_kind::server;
inline constexpr ::refrain::contracts::thread_kind thread = ::refrain::contracts::thread_kind::sim;
inline constexpr ::refrain::contracts::composition_kind composition = ::refrain::contracts::composition_kind::exclusive;
inline constexpr std::string_view scope = "global";
inline constexpr bool isolatable = true;
inline constexpr std::string_view capabilities = "tick,replay,deterministic-rng,block-events,entity-events,restart-required";
inline constexpr std::string_view required_services = "refrain:core>=1.0.0,refrain:world>=1.0.0,refrain:storage>=2.0.0";
inline constexpr std::string_view service_ids[] = {"refrain:sim"};

/// Type-safe wrapper around `refrain_services_sim_vtable`. The provider (host) owns the table and `self`; this class is a borrowed call surface.
class provider final {
  public:
    provider(const ::refrain_services_sim_vtable &table, void *self) noexcept
        : table_{&table}, self_{self} {}

    provider(const provider &) = delete;
    auto operator=(const provider &) -> provider & = delete;

    [[nodiscard]] auto table() const noexcept
        -> const ::refrain_services_sim_vtable & {
        return *table_;
    }

    [[nodiscard]] auto self() const noexcept -> void * {
        return self_;
    }

    /// Open a sim world over the given store. The provider never opens the
    /// level directory itself; the store was opened once by the runtime.
    [[nodiscard]] auto open_world(const ::refrain::services::sim::sim_config &config) const -> ::refrain::result<::refrain::services::sim::sim_world> {
        const auto abi_config = ::refrain::contracts::with_struct_size(config);
        ::refrain_services_sim_handle_sim_world value{};
        if (const auto code = table_->open_world(self_, &abi_config, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return ::refrain::services::sim::sim_world{value};
    }

    [[nodiscard]] auto close_world(::refrain::services::sim::sim_world world) const -> ::refrain::result<void> {
        if (const auto code = table_->close_world(self_, world.raw()); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Advance exactly one tick.
    [[nodiscard]] auto tick(::refrain::services::sim::sim_world world) const -> ::refrain::result<void> {
        if (const auto code = table_->tick(self_, world.raw()); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    [[nodiscard]] auto ticks(::refrain::services::sim::sim_world world) const -> std::int64_t {
        return static_cast<std::int64_t>(table_->ticks(self_, world.raw()));
    }

    /// Lowercase hex BLAKE3 of the deterministic replay state.
    [[nodiscard]] auto state_hash(::refrain::services::sim::sim_world world) const -> std::string_view {
        return ::refrain::contracts::as_string_view(table_->state_hash(self_, world.raw()));
    }

    /// Apply a batch of block mutations and publish one `block_changed` event
    /// per applied change. Returns the number of changes that modified the
    /// world; a change that writes the current state is skipped.
    [[nodiscard]] auto set_blocks(::refrain::services::sim::sim_world world, std::span<const ::refrain::core::block_change> changes) const -> ::refrain::result<std::uint32_t> {
        ::uint32_t value{};
        if (const auto code = table_->set_blocks(self_, world.raw(), refrain_core_slice_block_change{changes.data(), static_cast<std::uint64_t>(changes.size())}, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return static_cast<std::uint32_t>(value);
    }

    /// Spawn an entity at the given feet position and publish
    /// `entity_spawned`. The id is allocated in ascending order.
    [[nodiscard]] auto spawn_entity(::refrain::services::sim::sim_world world, std::string_view type, double x, double y, double z) const -> ::refrain::result<std::uint64_t> {
        ::uint64_t value{};
        if (const auto code = table_->spawn_entity(self_, world.raw(), ::refrain::contracts::to_borrowed(type), x, y, z, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return static_cast<std::uint64_t>(value);
    }

    /// Remove one entity and publish `entity_removed`. Returns false when the
    /// id is unknown.
    [[nodiscard]] auto remove_entity(::refrain::services::sim::sim_world world, std::uint64_t id) const -> bool {
        return (table_->remove_entity(self_, world.raw(), id) != 0);
    }

    /// Number of player records. `player_at` enumerates them in ascending
    /// entity id order, which is the order the state hash covers.
    /// 
    /// A count plus an indexed accessor is the read shape because every field
    /// but the name and the profile uuid is a fixed-size value: a packed
    /// buffer would need either a per-call buffer whose size the consumer must
    /// guess or an allocation the provider owns, and neither carries a
    /// borrowed string without a second layout. A provider callback per player
    /// would put provider code on the runtime's call stack for a read the
    /// runtime already batches once per tick. The indexed form keeps one
    /// dispatch per record, lets a caller stop at the count it read, and
    /// leaves the string lifetime rule identical to the level projection.
    [[nodiscard]] auto player_count(::refrain::services::sim::sim_world world) const -> std::uint32_t {
        return static_cast<std::uint32_t>(table_->player_count(self_, world.raw()));
    }

    /// One player record by index, in ascending entity id order. The name and
    /// the profile uuid are borrowed for the duration of the call, like the
    /// level projection's level name.
    [[nodiscard]] auto player_at(::refrain::services::sim::sim_world world, std::uint32_t index) const -> ::refrain::result<::refrain::services::sim::player_info> {
        ::refrain_services_sim_player_info value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->player_at(self_, world.raw(), index, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// One player record by connection. The write calls are connection
    /// addressed because a packet names a connection, not a table index; this
    /// is the read a caller uses to refresh one record after a write.
    [[nodiscard]] auto player_by_connection(::refrain::services::sim::sim_world world, std::uint64_t connection) const -> ::refrain::result<::refrain::services::sim::player_info> {
        ::refrain_services_sim_player_info value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->player_by_connection(self_, world.raw(), connection, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Register a player record and allocate its entity id. Fails with
    /// `invalid_argument` for an empty name or a connection that already owns
    /// a player.
    [[nodiscard]] auto add_player(::refrain::services::sim::sim_world world, const ::refrain::services::sim::player_registration &record) const -> ::refrain::result<std::uint64_t> {
        const auto abi_record = ::refrain::contracts::with_struct_size(record);
        ::uint64_t value{};
        if (const auto code = table_->add_player(self_, world.raw(), &abi_record, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return static_cast<std::uint64_t>(value);
    }

    /// Remove the player owned by `connection`. Returns false when the
    /// connection owns no record.
    [[nodiscard]] auto remove_player(::refrain::services::sim::sim_world world, std::uint64_t connection) const -> bool {
        return (table_->remove_player(self_, world.raw(), connection) != 0);
    }

    /// Set position and rotation in one call, the way a movement packet
    /// updates both at once. Velocity is left untouched.
    [[nodiscard]] auto set_player_transform(::refrain::services::sim::sim_world world, std::uint64_t connection, double x, double y, double z, float yaw, float pitch) const -> ::refrain::result<void> {
        if (const auto code = table_->set_player_transform(self_, world.raw(), connection, x, y, z, yaw, pitch); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Set position and clear velocity and the ground flag, the teleport
    /// semantics the console move command uses.
    [[nodiscard]] auto set_player_position(::refrain::services::sim::sim_world world, std::uint64_t connection, double x, double y, double z) const -> ::refrain::result<void> {
        if (const auto code = table_->set_player_position(self_, world.raw(), connection, x, y, z); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Replace the view distance the provider keeps for the player.
    [[nodiscard]] auto set_player_view_distance(::refrain::services::sim::sim_world world, std::uint64_t connection, std::int32_t distance) const -> ::refrain::result<void> {
        if (const auto code = table_->set_player_view_distance(self_, world.raw(), connection, distance); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Move by a relative offset with the provider's collision response.
    /// Returns false when the move was fully blocked.
    [[nodiscard]] auto move_player(::refrain::services::sim::sim_world world, std::uint64_t connection, double dx, double dy, double dz) const -> ::refrain::result<bool> {
        ::uint8_t value{};
        if (const auto code = table_->move_player(self_, world.raw(), connection, dx, dy, dz, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return (value != 0);
    }

    /// Make the player jump when it stands on the ground.
    [[nodiscard]] auto jump(::refrain::services::sim::sim_world world, std::uint64_t connection) const -> ::refrain::result<void> {
        if (const auto code = table_->jump(self_, world.raw(), connection); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Reseed the provider's deterministic RNG stream.
    auto seed(::refrain::services::sim::sim_world world, std::uint64_t value) const -> void {
        table_->seed(self_, world.raw(), value);
    }

    /// Set the spawn point the provider respawns players at.
    [[nodiscard]] auto set_spawn_point(::refrain::services::sim::sim_world world, double x, double y, double z, float yaw, float pitch) const -> ::refrain::result<void> {
        if (const auto code = table_->set_spawn_point(self_, world.raw(), x, y, z, yaw, pitch); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Set the difficulty level (0 peaceful .. 3 hard).
    [[nodiscard]] auto set_difficulty(::refrain::services::sim::sim_world world, std::uint32_t value) const -> ::refrain::result<void> {
        if (const auto code = table_->set_difficulty(self_, world.raw(), value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    [[nodiscard]] auto set_hardcore(::refrain::services::sim::sim_world world, bool value) const -> ::refrain::result<void> {
        if (const auto code = table_->set_hardcore(self_, world.raw(), static_cast<std::uint8_t>(value)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    [[nodiscard]] auto set_player_on_ground(::refrain::services::sim::sim_world world, std::uint64_t connection, bool value) const -> ::refrain::result<void> {
        if (const auto code = table_->set_player_on_ground(self_, world.raw(), connection, static_cast<std::uint8_t>(value)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    [[nodiscard]] auto set_player_health(::refrain::services::sim::sim_world world, std::uint64_t connection, float health) const -> ::refrain::result<void> {
        if (const auto code = table_->set_player_health(self_, world.raw(), connection, health); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    [[nodiscard]] auto set_player_game_mode(::refrain::services::sim::sim_world world, std::uint64_t connection, std::uint32_t mode) const -> ::refrain::result<void> {
        if (const auto code = table_->set_player_game_mode(self_, world.raw(), connection, mode); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    [[nodiscard]] auto set_player_input(::refrain::services::sim::sim_world world, std::uint64_t connection, std::uint8_t flags) const -> ::refrain::result<void> {
        if (const auto code = table_->set_player_input(self_, world.raw(), connection, flags); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    [[nodiscard]] auto set_player_flying(::refrain::services::sim::sim_world world, std::uint64_t connection, bool value) const -> ::refrain::result<void> {
        if (const auto code = table_->set_player_flying(self_, world.raw(), connection, static_cast<std::uint8_t>(value)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    [[nodiscard]] auto set_player_selected_slot(::refrain::services::sim::sim_world world, std::uint64_t connection, std::uint8_t slot) const -> ::refrain::result<void> {
        if (const auto code = table_->set_player_selected_slot(self_, world.raw(), connection, slot); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Apply one damage hit and report whether it changed health.
    [[nodiscard]] auto damage_player(::refrain::services::sim::sim_world world, std::uint64_t connection, std::uint32_t source, float amount, std::uint64_t attacker) const -> ::refrain::result<bool> {
        ::uint8_t value{};
        if (const auto code = table_->damage_player(self_, world.raw(), connection, source, amount, attacker, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return (value != 0);
    }

    /// Respawn one dead player at the given position.
    [[nodiscard]] auto respawn_player(::refrain::services::sim::sim_world world, std::uint64_t connection, double x, double y, double z, float yaw, float pitch) const -> ::refrain::result<void> {
        if (const auto code = table_->respawn_player(self_, world.raw(), connection, x, y, z, yaw, pitch); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Number of inventory slots the player record holds.
    [[nodiscard]] auto player_inventory_count(::refrain::services::sim::sim_world world, std::uint64_t connection) const -> ::refrain::result<std::uint32_t> {
        ::uint32_t value{};
        if (const auto code = table_->player_inventory_count(self_, world.raw(), connection, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return static_cast<std::uint32_t>(value);
    }

    /// One inventory stack by slot index.
    [[nodiscard]] auto player_inventory_at(::refrain::services::sim::sim_world world, std::uint64_t connection, std::uint32_t index, ::refrain::services::sim::inventory_item &entry) const -> ::refrain::result<void> {
        ::refrain::contracts::init_struct(entry);
        if (const auto code = table_->player_inventory_at(self_, world.raw(), connection, index, &entry); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Replace one inventory stack by slot index.
    [[nodiscard]] auto set_player_inventory_at(::refrain::services::sim::sim_world world, std::uint64_t connection, std::uint32_t index, const ::refrain::services::sim::inventory_item &entry) const -> ::refrain::result<void> {
        const auto abi_entry = ::refrain::contracts::with_struct_size(entry);
        if (const auto code = table_->set_player_inventory_at(self_, world.raw(), connection, index, &abi_entry); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Add items to the player's inventory.
    [[nodiscard]] auto add_item(::refrain::services::sim::sim_world world, std::uint64_t connection, std::string_view item, std::uint32_t count) const -> ::refrain::result<void> {
        if (const auto code = table_->add_item(self_, world.raw(), connection, ::refrain::contracts::to_borrowed(item), count); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Remove plain items from the player's inventory; returns false when the
    /// inventory cannot supply the whole count.
    [[nodiscard]] auto remove_item(::refrain::services::sim::sim_world world, std::uint64_t connection, std::string_view item, std::uint32_t count) const -> ::refrain::result<bool> {
        ::uint8_t value{};
        if (const auto code = table_->remove_item(self_, world.raw(), connection, ::refrain::contracts::to_borrowed(item), count, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return (value != 0);
    }

    /// Apply one use to the stack in `index` and report the damage outcome.
    [[nodiscard]] auto damage_item(::refrain::services::sim::sim_world world, std::uint64_t connection, std::uint32_t index, std::uint32_t amount) const -> ::refrain::result<::refrain::services::sim::damage_result> {
        ::refrain_services_sim_damage_result value{};
        if (const auto code = table_->damage_item(self_, world.raw(), connection, index, amount, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return static_cast<::refrain::services::sim::damage_result>(value);
    }

    /// Optional. Apply the runtime's item rules to this world so stack limits
    /// and durability match the content tables. A provider that owns its item
    /// model leaves the slot empty, which means the call does not apply to it
    /// rather than that the call failed.
    [[nodiscard]] auto set_item_table(::refrain::services::sim::sim_world world, std::span<const ::refrain::services::sim::item_rule> entries) const -> ::refrain::result<void> {
        if (const auto code = table_->set_item_table(self_, world.raw(), refrain_services_sim_slice_item_rule{entries.data(), static_cast<std::uint64_t>(entries.size())}); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Optional. Install a serialized block-light table for this world. The
    /// payload is the provider-independent form produced by the simulation's
    /// light table serializer.
    [[nodiscard]] auto set_block_light_table(::refrain::services::sim::sim_world world, std::span<const std::uint8_t> payload) const -> ::refrain::result<void> {
        if (const auto code = table_->set_block_light_table(self_, world.raw(), ::refrain::contracts::to_borrowed(payload)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Validate one reported movement and return the authoritative pose.
    [[nodiscard]] auto submit_player_move(::refrain::services::sim::sim_world world, std::uint64_t connection, double x, double y, double z, float yaw, float pitch, bool on_ground) const -> ::refrain::result<::refrain::services::sim::player_move_result> {
        ::refrain_services_sim_player_move_result value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->submit_player_move(self_, world.raw(), connection, x, y, z, yaw, pitch, static_cast<std::uint8_t>(on_ground), &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// One player record by entity id.
    [[nodiscard]] auto player_by_entity(::refrain::services::sim::sim_world world, std::uint64_t entity_id) const -> ::refrain::result<::refrain::services::sim::player_info> {
        ::refrain_services_sim_player_info value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->player_by_entity(self_, world.raw(), entity_id, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Set hunger points and clamp saturation to the new level. Fails with
    /// `invalid_argument` outside 0..20 and `not_found` when the connection
    /// owns no player.
    [[nodiscard]] auto set_player_food(::refrain::services::sim::sim_world world, std::uint64_t connection, std::int32_t food_level) const -> ::refrain::result<void> {
        if (const auto code = table_->set_player_food(self_, world.raw(), connection, food_level); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Add experience points and return the resulting experience level.
    [[nodiscard]] auto add_player_experience(::refrain::services::sim::sim_world world, std::uint64_t connection, std::int32_t points) const -> ::refrain::result<std::int32_t> {
        ::int32_t value{};
        if (const auto code = table_->add_player_experience(self_, world.raw(), connection, points, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return static_cast<std::int32_t>(value);
    }

    /// Number of live runtime entities.
    [[nodiscard]] auto entity_count(::refrain::services::sim::sim_world world) const -> std::uint32_t {
        return static_cast<std::uint32_t>(table_->entity_count(self_, world.raw()));
    }

    /// One live entity by index in ascending entity id order. The type string
    /// is borrowed for the duration of the call.
    [[nodiscard]] auto entity_at(::refrain::services::sim::sim_world world, std::uint32_t index) const -> ::refrain::result<::refrain::services::sim::entity_info> {
        ::refrain_services_sim_entity_info value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->entity_at(self_, world.raw(), index, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Block mutations applied since the previous call, in application order.
    [[nodiscard]] auto take_block_edits(::refrain::services::sim::sim_world world) const -> ::refrain::result<::refrain::services::sim::block_edit_batch> {
        ::refrain_services_sim_block_edit_batch value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->take_block_edits(self_, world.raw(), &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Light sections changed since the previous call, in ascending column
    /// position and section order.
    [[nodiscard]] auto take_light_changes(::refrain::services::sim::sim_world world) const -> ::refrain::result<::refrain::services::sim::light_change_batch> {
        ::refrain_services_sim_light_change_batch value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->take_light_changes(self_, world.raw(), &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Optional. Install the listener receiving the events this world
    /// publishes: tick, block change, entity spawn and entity removal. A null
    /// listener clears the previous one.
    [[nodiscard]] auto set_event_listener(::refrain::services::sim::sim_world world, ::refrain::services::sim::sim_event_listener listener, void * userdata) const -> ::refrain::result<void> {
        if (const auto code = table_->set_event_listener(self_, world.raw(), static_cast<refrain_services_sim_sim_event_listener>(listener), userdata); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// What this provider declares about the live aggregate behind its open
    /// worlds. The runtime asks the provider instead of inferring the answer
    /// from a provider id; the answer is stable for the provider's lifetime.
    [[nodiscard]] auto capabilities() const -> ::refrain::result<::refrain::services::sim::sim_capabilities> {
        ::refrain_services_sim_sim_capabilities value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->capabilities(self_, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Optional. Name the in-process aggregate behind one open world of this
    /// provider. The provider validates the handle against its own instance
    /// and its live worlds: `invalid_handle` for a closed or foreign handle.
    /// The aggregate stays alive until `close_world` returns for that handle,
    /// and the provider keeps sole ownership of it. A provider whose state is
    /// private or out of process leaves this slot empty.
    [[nodiscard]] auto acquire_aggregate(::refrain::services::sim::sim_world world) const -> ::refrain::result<::refrain::services::sim::sim_aggregate> {
        ::refrain_services_sim_sim_aggregate value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->acquire_aggregate(self_, world.raw(), &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::sim::sim_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

  private:
    const ::refrain_services_sim_vtable *table_;
    void *self_;
};

inline constexpr std::array<::refrain::core::schedule::task_descriptor, 0>
    schedule_tasks{};

} // namespace refrain::services::sim

namespace refrain::contracts {

template <> struct event_traits<::refrain::services::sim::tick_event> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id =
        ::refrain::services::sim::tick_event_id;
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr ::refrain::contracts::event_dispatch_mode dispatch =
        ::refrain::contracts::event_dispatch_mode::emit;
    static constexpr std::uint32_t dispatch_code = 0u;
    static constexpr std::string_view dispatch_name = "emit";
};

template <> struct event_traits<::refrain::services::sim::block_changed> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id =
        ::refrain::services::sim::block_changed_id;
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr ::refrain::contracts::event_dispatch_mode dispatch =
        ::refrain::contracts::event_dispatch_mode::emit;
    static constexpr std::uint32_t dispatch_code = 0u;
    static constexpr std::string_view dispatch_name = "emit";
};

template <> struct event_traits<::refrain::services::sim::entity_spawned> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id =
        ::refrain::services::sim::entity_spawned_id;
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr ::refrain::contracts::event_dispatch_mode dispatch =
        ::refrain::contracts::event_dispatch_mode::emit;
    static constexpr std::uint32_t dispatch_code = 0u;
    static constexpr std::string_view dispatch_name = "emit";
};

template <> struct event_traits<::refrain::services::sim::entity_removed> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id =
        ::refrain::services::sim::entity_removed_id;
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr ::refrain::contracts::event_dispatch_mode dispatch =
        ::refrain::contracts::event_dispatch_mode::emit;
    static constexpr std::uint32_t dispatch_code = 0u;
    static constexpr std::string_view dispatch_name = "emit";
};

} // namespace refrain::contracts

namespace refrain::services::sim {
namespace event_dispatch {

/// Dispatch one `tick_event` with its declared `emit` mode. Calling a dispatch function for another mode is a compile-time error.
template <typename DispatchEvent = tick_event>
[[nodiscard]] inline auto emit(const tick_event &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::emit)
{
    return target.dispatch_emit<DispatchEvent>(event);
}

template <typename DispatchEvent = tick_event>
[[nodiscard]] inline auto decide(const tick_event &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<::refrain::contracts::event_decision>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::decide)
{
    return target.dispatch_decide<DispatchEvent>(event);
}

template <typename DispatchEvent = tick_event>
[[nodiscard]] inline auto around(tick_event &event, ::refrain::core::events::typed_bus &target,
    const std::function<::refrain::status()> &terminal = {})
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::around)
{
    return target.dispatch_around<DispatchEvent>(event, terminal);
}

template <typename DispatchEvent = tick_event>
[[nodiscard]] inline auto pipeline(const tick_event &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<tick_event>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::pipeline)
{
    return target.dispatch_pipeline<DispatchEvent>(event);
}

template <typename DispatchEvent = tick_event>
[[nodiscard]] inline auto parallel(const tick_event &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::parallel)
{
    return target.dispatch_parallel<DispatchEvent>(event);
}

/// Dispatch one `block_changed` with its declared `emit` mode. Calling a dispatch function for another mode is a compile-time error.
template <typename DispatchEvent = block_changed>
[[nodiscard]] inline auto emit(const block_changed &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::emit)
{
    return target.dispatch_emit<DispatchEvent>(event);
}

template <typename DispatchEvent = block_changed>
[[nodiscard]] inline auto decide(const block_changed &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<::refrain::contracts::event_decision>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::decide)
{
    return target.dispatch_decide<DispatchEvent>(event);
}

template <typename DispatchEvent = block_changed>
[[nodiscard]] inline auto around(block_changed &event, ::refrain::core::events::typed_bus &target,
    const std::function<::refrain::status()> &terminal = {})
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::around)
{
    return target.dispatch_around<DispatchEvent>(event, terminal);
}

template <typename DispatchEvent = block_changed>
[[nodiscard]] inline auto pipeline(const block_changed &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<block_changed>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::pipeline)
{
    return target.dispatch_pipeline<DispatchEvent>(event);
}

template <typename DispatchEvent = block_changed>
[[nodiscard]] inline auto parallel(const block_changed &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::parallel)
{
    return target.dispatch_parallel<DispatchEvent>(event);
}

/// Dispatch one `entity_spawned` with its declared `emit` mode. Calling a dispatch function for another mode is a compile-time error.
template <typename DispatchEvent = entity_spawned>
[[nodiscard]] inline auto emit(const entity_spawned &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::emit)
{
    return target.dispatch_emit<DispatchEvent>(event);
}

template <typename DispatchEvent = entity_spawned>
[[nodiscard]] inline auto decide(const entity_spawned &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<::refrain::contracts::event_decision>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::decide)
{
    return target.dispatch_decide<DispatchEvent>(event);
}

template <typename DispatchEvent = entity_spawned>
[[nodiscard]] inline auto around(entity_spawned &event, ::refrain::core::events::typed_bus &target,
    const std::function<::refrain::status()> &terminal = {})
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::around)
{
    return target.dispatch_around<DispatchEvent>(event, terminal);
}

template <typename DispatchEvent = entity_spawned>
[[nodiscard]] inline auto pipeline(const entity_spawned &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<entity_spawned>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::pipeline)
{
    return target.dispatch_pipeline<DispatchEvent>(event);
}

template <typename DispatchEvent = entity_spawned>
[[nodiscard]] inline auto parallel(const entity_spawned &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::parallel)
{
    return target.dispatch_parallel<DispatchEvent>(event);
}

/// Dispatch one `entity_removed` with its declared `emit` mode. Calling a dispatch function for another mode is a compile-time error.
template <typename DispatchEvent = entity_removed>
[[nodiscard]] inline auto emit(const entity_removed &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::emit)
{
    return target.dispatch_emit<DispatchEvent>(event);
}

template <typename DispatchEvent = entity_removed>
[[nodiscard]] inline auto decide(const entity_removed &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<::refrain::contracts::event_decision>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::decide)
{
    return target.dispatch_decide<DispatchEvent>(event);
}

template <typename DispatchEvent = entity_removed>
[[nodiscard]] inline auto around(entity_removed &event, ::refrain::core::events::typed_bus &target,
    const std::function<::refrain::status()> &terminal = {})
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::around)
{
    return target.dispatch_around<DispatchEvent>(event, terminal);
}

template <typename DispatchEvent = entity_removed>
[[nodiscard]] inline auto pipeline(const entity_removed &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<entity_removed>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::pipeline)
{
    return target.dispatch_pipeline<DispatchEvent>(event);
}

template <typename DispatchEvent = entity_removed>
[[nodiscard]] inline auto parallel(const entity_removed &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::parallel)
{
    return target.dispatch_parallel<DispatchEvent>(event);
}

} // namespace event_dispatch
} // namespace refrain::services::sim

#endif // REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_SIM_HPP
