// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// `refrain:sim` provider for the internal `refrain.sim.vanilla` mod.
//
// The simulation runs on a single sim thread, so this provider owns a table of
// open `sim::world` instances addressed by opaque handles. Lifecycle, tick and
// hash stay provider-internal; the block and entity mutations are exposed
// because a mod must be able to change the world, and every applied mutation is
// published as a contract event.
//
// A sim world is attached to the store the runtime opened once and handed down
// in `sim_config`; the provider never opens the level directory itself. The
// store object is reached through the handle's owning provider via
// `resolve_store`, so the contract — not a process-global registry — binds the
// handle to the object, and the aggregate is then owned by this provider and
// shared with the world provider through `acquire_aggregate`.
//
// Publication runs through the host kernel event bus (the stable C ABI a
// subscriber uses) and through the world's typed bus (the in-process C++ ABI).
// Both carry the same payload bytes: the generated C++ event is layout-checked
// against the generated C struct at compile time.

#include <refrain/contracts/services/sim.hpp>

#include <refrain/contracts/abi.h>
#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/host/kernel.hpp>
#include <refrain/contracts/services/sim_abi.h>
#include <refrain/contracts/services/storage_abi.h>
#include <refrain/core/error.hpp>
#include <refrain/data/checksum.hpp>
#include <refrain/host/abi_bridge.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/mod/static_mod.hpp>
#include <refrain/sim/light.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/store.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace abi = refrain::host::abi;
namespace sim = refrain::sim;
namespace sim_service = refrain::services::sim;

/// Status rows for the codes the `refrain:sim` contract distinguishes; every
/// other error is an internal failure.
constexpr abi::status_entry sim_statuses[]{
    {refrain::error_code::not_found, REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND},
    {refrain::error_code::already_exists,
     REFRAIN_SERVICES_SIM_SIM_ERROR_ALREADY_OPEN},
    {refrain::error_code::io_error, REFRAIN_SERVICES_SIM_SIM_ERROR_IO_ERROR},
    {refrain::error_code::invalid_argument,
     REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE},
};

/// Base sizes of the player records before the appended `client_driven` and
/// `dead` fields. A consumer built against the older minor layout may pass
/// these sizes, so the provider writes and reads appended fields only when the
/// caller's capacity covers them.
constexpr std::uint32_t player_info_base_size{static_cast<std::uint32_t>(
    offsetof(refrain_services_sim_player_info, client_driven))};
constexpr std::uint32_t player_info_survival_base_size{
    static_cast<std::uint32_t>(
        offsetof(refrain_services_sim_player_info, food_level))};
constexpr std::uint32_t player_registration_base_size{
    static_cast<std::uint32_t>(
        offsetof(refrain_services_sim_player_registration, client_driven))};

/// Error sink for the block mutation calls: an out-of-range position is the
/// only argument error the world reports, and the contract names it.
auto block_error(const refrain::error &error)
    -> refrain_services_sim_sim_error {
    if (error.code == refrain::error_code::invalid_argument) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_OUT_OF_BOUNDS;
    }
    return abi::to_status(error, sim_statuses,
                          REFRAIN_SERVICES_SIM_SIM_ERROR_INTERNAL);
}

auto entity_error(const refrain::error &error)
    -> refrain_services_sim_sim_error {
    if (error.code == refrain::error_code::invalid_argument) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    return abi::to_status(error, sim_statuses,
                          REFRAIN_SERVICES_SIM_SIM_ERROR_INTERNAL);
}

/// Center of the chunk column that contains `value` (floor division).
constexpr auto chunk_of(std::int32_t value) noexcept -> std::int32_t {
    const auto wide{static_cast<std::int64_t>(value)};
    const auto edge{static_cast<std::int64_t>(::refrain::world::section_edge)};
    return static_cast<std::int32_t>((wide - (wide < 0 ? edge - 1 : 0)) / edge);
}

struct sim_provider {
    struct opened_world {
        /// Owns the simulation aggregate for this open. The store it borrows
        /// belongs to the storage provider, so closing that storage handle
        /// while a simulation world is still open is a lifetime error the
        /// host must avoid; the contract orders shutdown storage-last.
        std::shared_ptr<sim::world> world{};
        /// The storage handle this aggregate was opened over. Two opens of the
        /// same live handle share one aggregate so block edits, chunk
        /// residency and the state hash observe one world; the identity of a
        /// handle is its minting provider instance plus its minted nonce.
        refrain_services_storage_storage_handle storage{};
        sim_service::sim_event_listener event_listener{nullptr};
        void *event_listener_userdata{nullptr};
    };

    std::map<std::uint64_t, opened_world> worlds{};
    std::uint64_t next_handle{1};
    std::string hash_hex{};
    std::string inventory_item_name{};
    std::string inventory_custom_name{};
    std::string entity_type{};
    std::vector<refrain_services_sim_inventory_enchantment>
        inventory_enchantments{};
    std::vector<refrain_core_block_change> block_edit_cache{};
    std::vector<refrain_services_sim_light_section_change> light_change_cache{};
    /// Sealed host kernel provider used to publish the C ABI payload. Empty
    /// when the composition registers no kernel service, in which case the
    /// typed in-process bus still carries the events.
    const refrain_host_kernel_vtable *kernel_vtable{nullptr};
    void *kernel_self{nullptr};

    [[nodiscard]] auto find_opened(std::uint64_t handle) noexcept
        -> opened_world * {
        const auto found{worlds.find(handle)};
        return found == worlds.end() ? nullptr : &found->second;
    }

    [[nodiscard]] auto find(std::uint64_t handle) noexcept -> sim::world * {
        auto *entry{find_opened(handle)};
        return entry == nullptr ? nullptr : entry->world.get();
    }

    /// Hand one generated C payload to the C ABI subscribers when the
    /// composition offers the host kernel. The typed C++ event is published
    /// separately on the world bus; the payload is converted field by field so
    /// no C++ layout crosses the boundary.
    void publish_bytes(std::uint64_t type, const void *payload,
                       std::size_t size) {
        if (kernel_vtable == nullptr || kernel_self == nullptr) {
            return;
        }
        const refrain::host::kernel::provider kernel{*kernel_vtable,
                                                     kernel_self};
        kernel.event_publish(type, const_cast<void *>(payload),
                             static_cast<std::uint64_t>(size));
    }

    /// Hand one event payload to the listener installed through
    /// `set_event_listener`. The callback is consumer code: an exception it
    /// throws is contained so it never unwinds into simulation state.
    void notify(const opened_world &entry, std::uint64_t type,
                const void *payload, std::size_t size) noexcept {
        if (entry.event_listener == nullptr) {
            return;
        }
        try {
            entry.event_listener(entry.event_listener_userdata, type,
                                 const_cast<void *>(payload),
                                 static_cast<std::uint64_t>(size));
        } catch (...) {
            // cleanup-only: a listener exception is contained at the provider
            // callback boundary so simulation state stays committed.
        }
    }

    /// One `block_changed` event per applied change, in ascending position
    /// order so a replay subscriber sees the same sequence on every run.
    void publish_block_batch(opened_world &entry,
                             const sim::block_batch_event &batch) {
        auto &world{*entry.world};
        std::vector<sim::block_change> changes{batch.changes.begin(),
                                               batch.changes.end()};
        std::stable_sort(
            changes.begin(), changes.end(),
            [](const sim::block_change &left, const sim::block_change &right) {
                if (left.pos.x != right.pos.x) {
                    return left.pos.x < right.pos.x;
                }
                if (left.pos.y != right.pos.y) {
                    return left.pos.y < right.pos.y;
                }
                return left.pos.z < right.pos.z;
            });
        for (const auto &change : changes) {
            const sim_service::block_changed event{
                .x = static_cast<std::int32_t>(change.pos.x),
                .y = static_cast<std::int32_t>(change.pos.y),
                .z = static_cast<std::int32_t>(change.pos.z),
                .old_state = change.old_state,
                .new_state = change.new_state,
            };
            world.events().publish(event);
            refrain_services_sim_block_changed payload{};
            payload.x = event.x;
            payload.y = event.y;
            payload.z = event.z;
            payload.old_state = event.old_state;
            payload.new_state = event.new_state;
            publish_bytes(sim_service::block_changed_type, &payload,
                          sizeof(payload));
            notify(entry, sim_service::block_changed_type, &payload,
                   sizeof(payload));
        }
    }

    /// The store layout this provider accepts and answers for. 1 is the
    /// runtime `world_store` layout the `refrain:storage` contract describes.
    static constexpr std::uint32_t store_layout_world_store{1};
    static constexpr std::uint32_t aggregate_layout_sim_world{1};

    /// Name the store object behind a storage handle. The handle's owner
    /// reference is the only route: the owning provider validates it and names
    /// the object, so no process-global registry stands between the handle and
    /// the store. A provider that does not answer, or answers with an object of
    /// a layout this provider cannot use, reports `storage_unavailable`.
    [[nodiscard]] static auto resolve_storage(
        const refrain_services_storage_storage_handle &handle) noexcept
        -> std::expected<refrain::world::world_store *, refrain_status> {
        if (handle.owner.vtable == nullptr || handle.owner.self == nullptr ||
            handle.owner.struct_size < REFRAIN_HOST_CORE_PROVIDER_REF_SIZE ||
            handle.owner.abi_major != REFRAIN_SERVICES_STORAGE_ABI_MAJOR) {
            return std::unexpected(
                REFRAIN_SERVICES_SIM_SIM_ERROR_STORAGE_UNAVAILABLE);
        }
        auto *table{static_cast<const refrain_services_storage_vtable *>(
            handle.owner.vtable)};
        if (table->struct_size < REFRAIN_SERVICES_STORAGE_VTABLE_SIZE ||
            table->resolve_store == nullptr) {
            return std::unexpected(
                REFRAIN_SERVICES_SIM_SIM_ERROR_STORAGE_UNAVAILABLE);
        }
        auto resolved{
            refrain::services::storage::provider{*table, handle.owner.self}
                .resolve_store(handle)};
        if (!resolved) {
            return std::unexpected(
                REFRAIN_SERVICES_SIM_SIM_ERROR_STORAGE_UNAVAILABLE);
        }
        if (resolved->layout != store_layout_world_store ||
            resolved->store == nullptr) {
            return std::unexpected(
                REFRAIN_SERVICES_SIM_SIM_ERROR_STORAGE_UNAVAILABLE);
        }
        return static_cast<refrain::world::world_store *>(resolved->store);
    }

    /// Two handles name the same live store when the same provider instance
    /// minted them with the same nonce. Only a handle this provider can resolve
    /// is ever stored here, so identity is derived from contract-visible data.
    [[nodiscard]] static auto
    same_storage(const refrain_services_storage_storage_handle &left,
                 const refrain_services_storage_storage_handle &right) noexcept
        -> bool {
        return left.owner.self == right.owner.self &&
               left.world == right.world &&
               left.store_token == right.store_token;
    }

    /// The aggregate already open over `storage`, or null. Scanning in
    /// ascending handle order keeps the choice independent of insertion order.
    [[nodiscard]] auto shared_world(
        const refrain_services_storage_storage_handle &storage) noexcept
        -> std::shared_ptr<sim::world> {
        for (const auto &[handle, entry] : worlds) {
            static_cast<void>(handle);
            if (same_storage(entry.storage, storage)) {
                return entry.world;
            }
        }
        return nullptr;
    }

    static auto open_world(void *self,
                           const refrain_services_sim_sim_config *config,
                           refrain_services_sim_handle_sim_world *out_value)
        -> refrain_status {
        if (self == nullptr || config == nullptr || out_value == nullptr ||
            config->struct_size != REFRAIN_SERVICES_SIM_SIM_CONFIG_SIZE) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto resolved{resolve_storage(config->storage)};
        if (!resolved) {
            return resolved.error();
        }
        auto &provider{*static_cast<sim_provider *>(self)};
        auto shared{provider.shared_world(config->storage)};
        if (!shared) {
            shared =
                std::make_shared<sim::world>(sim::world::attach(**resolved));
            shared->seed(static_cast<std::uint64_t>(config->seed));
        }
        const auto handle{provider.next_handle++};
        auto inserted{provider.worlds.emplace(
            handle, opened_world{.world = std::move(shared),
                                 .storage = config->storage})};
        // Subscribe after the move: the world's event bus is not movable, so a
        // listener registered on the temporary would be lost.
        static_cast<void>(
            inserted.first->second.world->events()
                .subscribe<sim::block_batch_event>(
                    [&provider, handle](const sim::block_batch_event &batch) {
                        if (auto *opened{provider.find_opened(handle)};
                            opened != nullptr) {
                            provider.publish_block_batch(*opened, batch);
                        }
                    }));
        static_cast<void>(
            inserted.first->second.world->events().subscribe<sim::tick_event>(
                [&provider, handle](const sim::tick_event &event) {
                    if (auto *opened{provider.find_opened(handle)};
                        opened != nullptr) {
                        refrain_services_sim_tick_event payload{};
                        payload.tick = event.tick;
                        provider.notify(*opened, sim_service::tick_event_type,
                                        &payload, sizeof(payload));
                    }
                }));
        *out_value = handle;
        return REFRAIN_STATUS_OK;
    }

    static auto close_world(void *self,
                            refrain_services_sim_handle_sim_world handle)
        -> refrain_status {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        const auto found{provider->worlds.find(handle)};
        if (found == provider->worlds.end()) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        auto flushed{found->second.world->flush()};
        // Erasing drops this open's share of the aggregate; the aggregate lives
        // until the last open over its store closes.
        provider->worlds.erase(found);
        return flushed
                   ? REFRAIN_STATUS_OK
                   : abi::to_status(flushed.error(), sim_statuses,
                                    REFRAIN_SERVICES_SIM_SIM_ERROR_INTERNAL);
    }

    static auto tick(void *self, refrain_services_sim_handle_sim_world handle)
        -> refrain_status {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        world->tick();
        return REFRAIN_STATUS_OK;
    }

    static auto ticks(void *self, refrain_services_sim_handle_sim_world handle)
        -> std::int64_t {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return -1;
        }
        auto *world{provider->find(handle)};
        return world == nullptr ? -1 : world->ticks();
    }

    static auto
    state_hash(void *self,
               refrain_services_sim_handle_sim_world handle) noexcept
        -> refrain_str {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return {};
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return {};
        }
        provider->hash_hex = refrain::data::to_hex(world->state_hash());
        return abi::to_borrowed(provider->hash_hex);
    }

    static auto set_blocks(void *self,
                           refrain_services_sim_handle_sim_world handle,
                           refrain_core_slice_block_change changes,
                           std::uint32_t *out_value) -> refrain_status {
        if (out_value == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        if (changes.data == nullptr && changes.len != 0) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        // The contract carries `block_pos` as three 32-bit words; the runtime
        // keeps Y as a signed 16-bit coordinate. Convert field by field instead
        // of reinterpreting the slice.
        std::vector<sim::block_change> batch{};
        // `world::set_blocks` reads the previous state without loading a
        // column, so an unloaded column would look like air and the change
        // would be dropped. Load every touched column first.
        std::set<sim::chunk_pos> columns{};
        for (std::uint64_t index{0}; index < changes.len; ++index) {
            const auto &change{changes.data[index]};
            columns.insert(
                sim::chunk_pos{chunk_of(change.pos.x), chunk_of(change.pos.z)});
        }
        for (const auto &column : columns) {
            if (auto loaded{world->ensure_chunk(column)}; !loaded) {
                return block_error(loaded.error());
            }
        }
        batch.reserve(static_cast<std::size_t>(changes.len));
        for (std::uint64_t index{0}; index < changes.len; ++index) {
            const auto &change{changes.data[index]};
            batch.push_back(sim::block_change{
                .pos = sim::block_pos{change.pos.x,
                                      static_cast<std::int16_t>(change.pos.y),
                                      change.pos.z},
                .old_state = change.old_state,
                .new_state = change.new_state});
        }
        const auto applied{world->set_blocks(batch)};
        if (!applied) {
            return block_error(applied.error());
        }
        *out_value = static_cast<std::uint32_t>(*applied);
        return REFRAIN_STATUS_OK;
    }

    static auto spawn_entity(void *self,
                             refrain_services_sim_handle_sim_world handle,
                             refrain_str type, double x, double y, double z,
                             std::uint64_t *out_value) -> refrain_status {
        if (out_value == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        const auto type_view{abi::to_view(type)};
        auto id{world->spawn_entity(type_view, x, y, z)};
        if (!id) {
            return entity_error(id.error());
        }
        const sim_service::entity_spawned event{
            .id = *id, .type = type_view, .x = x, .y = y, .z = z};
        world->events().publish(event);
        refrain_services_sim_entity_spawned payload{};
        payload.id = *id;
        payload.type = refrain::contracts::to_borrowed(type_view);
        payload.x = x;
        payload.y = y;
        payload.z = z;
        provider->publish_bytes(sim_service::entity_spawned_type, &payload,
                                sizeof(payload));
        if (auto *entry{provider->find_opened(handle)}; entry != nullptr) {
            provider->notify(*entry, sim_service::entity_spawned_type, &payload,
                             sizeof(payload));
        }
        *out_value = *id;
        return REFRAIN_STATUS_OK;
    }

    static auto remove_entity(void *self,
                              refrain_services_sim_handle_sim_world handle,
                              std::uint64_t id) -> std::uint8_t {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return 0;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr || !world->remove_entity(id)) {
            return 0;
        }
        world->events().publish(sim_service::entity_removed{.id = id});
        refrain_services_sim_entity_removed payload{};
        payload.id = id;
        provider->publish_bytes(sim_service::entity_removed_type, &payload,
                                sizeof(payload));
        if (auto *entry{provider->find_opened(handle)}; entry != nullptr) {
            provider->notify(*entry, sim_service::entity_removed_type, &payload,
                             sizeof(payload));
        }
        return 1;
    }

    static auto entity_count(void *self,
                             refrain_services_sim_handle_sim_world handle)
        -> std::uint32_t {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return 0;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return 0;
        }
        return static_cast<std::uint32_t>(world->entities().size());
    }

    static auto
    entity_at(void *self, refrain_services_sim_handle_sim_world handle,
              std::uint32_t index, refrain_services_sim_entity_info *out)
        -> refrain_status {
        if (out == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        auto state{world->entities().at(index)};
        if (!state) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        provider->entity_type = state->type;
        out->struct_size = REFRAIN_SERVICES_SIM_ENTITY_INFO_SIZE;
        out->id = state->id;
        out->type = abi::to_borrowed(provider->entity_type);
        out->x = state->x;
        out->y = state->y;
        out->z = state->z;
        return REFRAIN_STATUS_OK;
    }

    /// Fill the contract projection from one record the provider owns. The
    /// name, the world and the profile uuid are borrowed from the record and
    /// stay valid for the duration of the call because the record lives in the
    /// provider's table.
    static void project_player(const sim::player_state &record,
                               refrain_services_sim_player_info &out) {
        out.connection = record.connection;
        out.profile_id = abi::to_bytes(std::span<const std::uint8_t>{
            record.profile_id.data(), record.profile_id.size()});
        out.name = abi::to_borrowed(std::string_view{record.name});
        out.world = abi::to_borrowed(std::string_view{record.world});
        out.entity_id = record.id;
        out.x = record.x;
        out.y = record.y;
        out.z = record.z;
        out.yaw = record.yaw;
        out.pitch = record.pitch;
        out.on_ground = record.on_ground ? 1 : 0;
        out.game_mode = record.game_mode;
        out.health = record.health;
        out.view_distance = record.view_distance;
        if (out.struct_size >= player_info_survival_base_size) {
            out.client_driven = record.client_driven ? 1 : 0;
            out.dead = record.dead ? 1 : 0;
        }
        if (out.struct_size >= REFRAIN_SERVICES_SIM_PLAYER_INFO_SIZE) {
            out.food_level = record.food_level;
            out.saturation = record.saturation;
            out.experience_progress = record.experience_progress;
            out.experience_level = record.experience_level;
            out.total_experience = record.total_experience;
            out.last_attacker = record.last_attacker;
            out.last_damage = static_cast<std::uint32_t>(record.last_damage);
            out.selected_slot = record.selected_slot;
        }
    }

    static auto player_count(void *self,
                             refrain_services_sim_handle_sim_world handle)
        -> std::uint32_t {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return 0;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return 0;
        }
        return static_cast<std::uint32_t>(world->players().size());
    }

    static auto
    player_at(void *self, refrain_services_sim_handle_sim_world handle,
              std::uint32_t index, refrain_services_sim_player_info *out)
        -> refrain_status {
        if (out == nullptr || out->struct_size < player_info_base_size) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        const auto *record{world->players().nth(index)};
        if (record == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_OUT_OF_BOUNDS;
        }
        project_player(*record, *out);
        return REFRAIN_STATUS_OK;
    }

    static auto player_by_connection(
        void *self, refrain_services_sim_handle_sim_world handle,
        std::uint64_t connection, refrain_services_sim_player_info *out)
        -> refrain_status {
        if (out == nullptr || out->struct_size < player_info_base_size) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        const auto *record{world->players().find_by_connection(connection)};
        if (record == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        project_player(*record, *out);
        return REFRAIN_STATUS_OK;
    }

    static auto player_by_entity(void *self,
                                 refrain_services_sim_handle_sim_world handle,
                                 std::uint64_t entity_id,
                                 refrain_services_sim_player_info *out)
        -> refrain_status {
        if (out == nullptr || out->struct_size < player_info_base_size) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        const auto *record{world->players().find(entity_id)};
        if (record == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        project_player(*record, *out);
        return REFRAIN_STATUS_OK;
    }

    static auto
    add_player(void *self, refrain_services_sim_handle_sim_world handle,
               const refrain_services_sim_player_registration *registration,
               std::uint64_t *out_value) -> refrain_status {
        if (registration == nullptr || out_value == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        if (registration->struct_size < player_registration_base_size) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        const auto profile{abi::to_span(registration->profile_id)};
        if (!profile.empty() && profile.size() != sim::profile_uuid_size) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        sim::player_table::registration record{};
        record.connection = registration->connection;
        std::copy(profile.begin(), profile.end(), record.profile_id.begin());
        record.name = abi::to_string(registration->name);
        record.world = abi::to_string(registration->world);
        record.x = registration->x;
        record.y = registration->y;
        record.z = registration->z;
        record.game_mode = registration->game_mode;
        record.inventory_slots = registration->inventory_slots;
        record.client_driven =
            registration->struct_size >
                offsetof(refrain_services_sim_player_registration,
                         client_driven) &&
            registration->client_driven != 0;
        auto added{world->add_player(std::move(record))};
        if (!added) {
            return entity_error(added.error());
        }
        *out_value = *added;
        return REFRAIN_STATUS_OK;
    }

    static auto remove_player(void *self,
                              refrain_services_sim_handle_sim_world handle,
                              std::uint64_t connection) -> std::uint8_t {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return 0;
        }
        auto *world{provider->find(handle)};
        return world != nullptr && world->remove_player(connection) ? 1 : 0;
    }

    static auto
    set_player_transform(void *self,
                         refrain_services_sim_handle_sim_world handle,
                         std::uint64_t connection, double x, double y, double z,
                         float yaw, float pitch) -> refrain_status {
        auto *player{find_player(self, handle, connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        player->x = x;
        player->y = y;
        player->z = z;
        player->yaw = yaw;
        player->pitch = pitch;
        return REFRAIN_STATUS_OK;
    }

    static auto
    set_player_position(void *self,
                        refrain_services_sim_handle_sim_world handle,
                        std::uint64_t connection, double x, double y, double z)
        -> refrain_status {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        auto *player{world->players().find_by_connection(connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        world->set_player_position(*player, x, y, z);
        return REFRAIN_STATUS_OK;
    }

    static auto set_player_view_distance(
        void *self, refrain_services_sim_handle_sim_world handle,
        std::uint64_t connection, std::int32_t distance) -> refrain_status {
        if (distance < 0) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *player{find_player(self, handle, connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        player->view_distance = distance;
        return REFRAIN_STATUS_OK;
    }

    static auto move_player(void *self,
                            refrain_services_sim_handle_sim_world handle,
                            std::uint64_t connection, double dx, double dy,
                            double dz, std::uint8_t *out_value)
        -> refrain_status {
        if (out_value == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        auto *player{world->players().find_by_connection(connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        *out_value = world->move_player(*player, dx, dy, dz) ? 1 : 0;
        return REFRAIN_STATUS_OK;
    }

    static auto jump(void *self, refrain_services_sim_handle_sim_world handle,
                     std::uint64_t connection) -> refrain_status {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        auto *player{world->players().find_by_connection(connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        world->jump(*player);
        return REFRAIN_STATUS_OK;
    }

    static auto set_player_food(void *self,
                                refrain_services_sim_handle_sim_world handle,
                                std::uint64_t connection,
                                std::int32_t food_level) -> refrain_status {
        if (food_level < 0 || food_level > 20) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *player{find_player(self, handle, connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        player->food_level = food_level;
        player->saturation =
            std::min(player->saturation, static_cast<float>(food_level));
        return REFRAIN_STATUS_OK;
    }

    static auto
    add_player_experience(void *self,
                          refrain_services_sim_handle_sim_world handle,
                          std::uint64_t connection, std::int32_t points,
                          std::int32_t *out_value) -> refrain_status {
        if (out_value == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *player{find_player(self, handle, connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        sim::add_experience(*player, points);
        *out_value = player->experience_level;
        return REFRAIN_STATUS_OK;
    }

    static auto seed(void *self, refrain_services_sim_handle_sim_world handle,
                     std::uint64_t value) -> void {
        auto *provider{static_cast<sim_provider *>(self)};
        if (auto *world{provider != nullptr ? provider->find(handle) : nullptr};
            world != nullptr) {
            world->seed(value);
        }
    }

    static auto set_spawn_point(void *self,
                                refrain_services_sim_handle_sim_world handle,
                                double x, double y, double z, float yaw,
                                float pitch) -> refrain_status {
        auto *world{find_world(self, handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        world->set_spawn_point(sim::world::spawn_point{
            .x = x, .y = y, .z = z, .yaw = yaw, .pitch = pitch});
        return REFRAIN_STATUS_OK;
    }

    static auto set_difficulty(void *self,
                               refrain_services_sim_handle_sim_world handle,
                               std::uint32_t value) -> refrain_status {
        auto *world{find_world(self, handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        world->set_difficulty(value);
        return REFRAIN_STATUS_OK;
    }

    static auto set_hardcore(void *self,
                             refrain_services_sim_handle_sim_world handle,
                             std::uint8_t value) -> refrain_status {
        auto *world{find_world(self, handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        world->set_hardcore(value != 0);
        return REFRAIN_STATUS_OK;
    }

    static auto set_player_on_ground(
        void *self, refrain_services_sim_handle_sim_world handle,
        std::uint64_t connection, std::uint8_t value) -> refrain_status {
        auto *player{find_player(self, handle, connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        player->on_ground = value != 0;
        return REFRAIN_STATUS_OK;
    }

    static auto set_player_health(void *self,
                                  refrain_services_sim_handle_sim_world handle,
                                  std::uint64_t connection, float health)
        -> refrain_status {
        auto *player{find_player(self, handle, connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        player->health = health;
        return REFRAIN_STATUS_OK;
    }

    static auto set_player_game_mode(
        void *self, refrain_services_sim_handle_sim_world handle,
        std::uint64_t connection, std::uint32_t mode) -> refrain_status {
        auto *world{find_world(self, handle)};
        auto *player{find_player(self, handle, connection)};
        if (world == nullptr || player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        sim::set_player_game_mode(*world, *player, mode);
        return REFRAIN_STATUS_OK;
    }

    static auto set_player_input(void *self,
                                 refrain_services_sim_handle_sim_world handle,
                                 std::uint64_t connection, std::uint8_t flags)
        -> refrain_status {
        auto *player{find_player(self, handle, connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        player->input = static_cast<sim::player_input>(flags);
        return REFRAIN_STATUS_OK;
    }

    static auto set_player_flying(void *self,
                                  refrain_services_sim_handle_sim_world handle,
                                  std::uint64_t connection, std::uint8_t value)
        -> refrain_status {
        auto *player{find_player(self, handle, connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        player->flying = value != 0;
        return REFRAIN_STATUS_OK;
    }

    static auto set_player_selected_slot(
        void *self, refrain_services_sim_handle_sim_world handle,
        std::uint64_t connection, std::uint8_t slot) -> refrain_status {
        auto *player{find_player(self, handle, connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        player->selected_slot = slot;
        return REFRAIN_STATUS_OK;
    }

    static auto damage_player(void *self,
                              refrain_services_sim_handle_sim_world handle,
                              std::uint64_t connection, std::uint32_t source,
                              float amount, std::uint64_t attacker,
                              std::uint8_t *out_value) -> refrain_status {
        if (out_value == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *world{find_world(self, handle)};
        auto *player{find_player(self, handle, connection)};
        if (world == nullptr || player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        if (source >
            static_cast<std::uint32_t>(sim::damage_source::mob_attack)) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        if (player->dead) {
            *out_value = 0;
            return REFRAIN_STATUS_OK;
        }
        *out_value = world->damage_player(
                         *player, static_cast<sim::damage_source>(source),
                         amount, attacker)
                         ? 1
                         : 0;
        return REFRAIN_STATUS_OK;
    }

    static auto respawn_player(void *self,
                               refrain_services_sim_handle_sim_world handle,
                               std::uint64_t connection, double x, double y,
                               double z, float yaw, float pitch)
        -> refrain_status {
        auto *world{find_world(self, handle)};
        auto *player{find_player(self, handle, connection)};
        if (world == nullptr || player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        world->respawn_player(*player, x, y, z, yaw, pitch);
        return REFRAIN_STATUS_OK;
    }

    /// Fill one inventory projection. Strings and the enchantment slice are
    /// borrowed from provider-owned storage for the duration of the call.
    static void
    project_inventory_item(sim_provider &provider, const sim::item_stack &stack,
                           refrain_services_sim_inventory_item &out) {
        provider.inventory_item_name = stack.item;
        const auto *custom{sim::stack_custom_name(stack)};
        provider.inventory_custom_name =
            custom != nullptr ? *custom : std::string{};
        provider.inventory_enchantments.clear();
        if (const auto *enchantments{sim::stack_enchantments(stack)};
            enchantments != nullptr) {
            provider.inventory_enchantments.reserve(enchantments->size());
            for (const auto &entry : *enchantments) {
                auto projected{refrain_services_sim_inventory_enchantment{}};
                projected.struct_size =
                    REFRAIN_SERVICES_SIM_INVENTORY_ENCHANTMENT_SIZE;
                projected.name = abi::to_borrowed(entry.enchantment);
                projected.level = entry.level;
                provider.inventory_enchantments.push_back(projected);
            }
        }
        out.struct_size = REFRAIN_SERVICES_SIM_INVENTORY_ITEM_SIZE;
        out.item = abi::to_borrowed(provider.inventory_item_name);
        out.count = stack.count;
        out.damage = sim::stack_damage(stack);
        out.custom_name = abi::to_borrowed(provider.inventory_custom_name);
        out.enchantments.data = provider.inventory_enchantments.data();
        out.enchantments.len = provider.inventory_enchantments.size();
    }

    [[nodiscard]] static auto
    parse_inventory_item(const refrain_services_sim_inventory_item &entry)
        -> refrain::result<sim::item_stack> {
        if (entry.struct_size != REFRAIN_SERVICES_SIM_INVENTORY_ITEM_SIZE ||
            (entry.enchantments.data == nullptr &&
             entry.enchantments.len != 0)) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::invalid_argument,
                "inventory stack struct_size or slice is invalid")};
        }
        sim::item_stack stack{
            .item = abi::to_string(entry.item),
            .count = entry.count,
        };
        if (entry.damage != 0) {
            sim::set_stack_damage(stack, entry.damage);
        }
        if (entry.custom_name.len != 0) {
            sim::set_stack_custom_name(stack,
                                       abi::to_string(entry.custom_name));
        }
        if (entry.enchantments.len != 0) {
            std::vector<sim::item_enchantment> enchantments{};
            enchantments.reserve(
                static_cast<std::size_t>(entry.enchantments.len));
            for (std::uint64_t index{0}; index < entry.enchantments.len;
                 ++index) {
                const auto &element{entry.enchantments.data[index]};
                if (element.struct_size !=
                    REFRAIN_SERVICES_SIM_INVENTORY_ENCHANTMENT_SIZE) {
                    return std::unexpected{refrain::make_error(
                        refrain::error_code::invalid_argument,
                        "inventory enchantment struct_size is invalid")};
                }
                enchantments.push_back(sim::item_enchantment{
                    .enchantment = abi::to_string(element.name),
                    .level = element.level,
                });
            }
            auto applied{
                sim::set_stack_enchantments(stack, std::move(enchantments))};
            if (!applied) {
                return std::unexpected{std::move(applied.error())};
            }
        }
        return stack;
    }

    static auto player_inventory_count(
        void *self, refrain_services_sim_handle_sim_world handle,
        std::uint64_t connection, std::uint32_t *out_value) -> refrain_status {
        if (out_value == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *player{find_player(self, handle, connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        *out_value = static_cast<std::uint32_t>(player->inventory.size());
        return REFRAIN_STATUS_OK;
    }

    static auto player_inventory_at(
        void *self, refrain_services_sim_handle_sim_world handle,
        std::uint64_t connection, std::uint32_t index,
        refrain_services_sim_inventory_item *entry) -> refrain_status {
        if (entry == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *provider{static_cast<sim_provider *>(self)};
        auto *player{find_player(self, handle, connection)};
        if (provider == nullptr || player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        if (index >= player->inventory.size()) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_OUT_OF_BOUNDS;
        }
        project_inventory_item(*provider, player->inventory[index], *entry);
        return REFRAIN_STATUS_OK;
    }

    static auto set_player_inventory_at(
        void *self, refrain_services_sim_handle_sim_world handle,
        std::uint64_t connection, std::uint32_t index,
        const refrain_services_sim_inventory_item *entry) -> refrain_status {
        if (entry == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *player{find_player(self, handle, connection)};
        if (player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        if (index >= player->inventory.size()) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_OUT_OF_BOUNDS;
        }
        auto parsed{parse_inventory_item(*entry)};
        if (!parsed) {
            return entity_error(parsed.error());
        }
        player->inventory[index] = std::move(*parsed);
        return REFRAIN_STATUS_OK;
    }

    static auto add_item(void *self,
                         refrain_services_sim_handle_sim_world handle,
                         std::uint64_t connection, refrain_str item,
                         std::uint32_t count) -> refrain_status {
        auto *world{find_world(self, handle)};
        auto *player{find_player(self, handle, connection)};
        if (world == nullptr || player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        auto added{world->add_item(*player, abi::to_view(item), count)};
        return added ? REFRAIN_STATUS_OK : entity_error(added.error());
    }

    static auto remove_item(void *self,
                            refrain_services_sim_handle_sim_world handle,
                            std::uint64_t connection, refrain_str item,
                            std::uint32_t count, std::uint8_t *out_value)
        -> refrain_status {
        if (out_value == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *world{find_world(self, handle)};
        auto *player{find_player(self, handle, connection)};
        if (world == nullptr || player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        *out_value =
            world->remove_item(*player, abi::to_view(item), count) ? 1 : 0;
        return REFRAIN_STATUS_OK;
    }

    static auto damage_item(void *self,
                            refrain_services_sim_handle_sim_world handle,
                            std::uint64_t connection, std::uint32_t index,
                            std::uint32_t amount,
                            refrain_services_sim_damage_result *out_value)
        -> refrain_status {
        if (out_value == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *world{find_world(self, handle)};
        auto *player{find_player(self, handle, connection)};
        if (world == nullptr || player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        const auto result{world->damage_item(*player, index, amount)};
        switch (result) {
        case sim::damage_result::unchanged:
            *out_value = REFRAIN_SERVICES_SIM_DAMAGE_RESULT_UNCHANGED;
            break;
        case sim::damage_result::damaged:
            *out_value = REFRAIN_SERVICES_SIM_DAMAGE_RESULT_DAMAGED;
            break;
        case sim::damage_result::broken:
            *out_value = REFRAIN_SERVICES_SIM_DAMAGE_RESULT_BROKEN;
            break;
        }
        return REFRAIN_STATUS_OK;
    }

    static auto set_item_table(void *self,
                               refrain_services_sim_handle_sim_world handle,
                               refrain_services_sim_slice_item_rule entries)
        -> refrain_status {
        auto *world{find_world(self, handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        if (entries.len != 0 && entries.data == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        sim::item_table table{};
        for (std::uint64_t index{0}; index < entries.len; ++index) {
            const auto &rule{entries.data[index]};
            if (rule.struct_size != REFRAIN_SERVICES_SIM_ITEM_RULE_SIZE) {
                return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
            }
            table.insert(abi::to_string(rule.name),
                         sim::item_definition{
                             .max_stack_size = rule.max_stack_size,
                             .max_damage = rule.max_damage,
                         });
        }
        world->set_item_table(std::move(table));
        return REFRAIN_STATUS_OK;
    }

    static auto
    set_block_light_table(void *self,
                          refrain_services_sim_handle_sim_world handle,
                          refrain_bytes payload) -> refrain_status {
        auto *world{find_world(self, handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        const auto bytes{abi::to_span(payload)};
        auto parsed{
            sim::block_light_table::deserialize(std::span<const std::byte>{
                reinterpret_cast<const std::byte *>(bytes.data()),
                bytes.size()})};
        if (!parsed) {
            return entity_error(parsed.error());
        }
        world->set_block_light_table(std::move(*parsed));
        return REFRAIN_STATUS_OK;
    }

    static auto
    submit_player_move(void *self, refrain_services_sim_handle_sim_world handle,
                       std::uint64_t connection, double x, double y, double z,
                       float yaw, float pitch, std::uint8_t on_ground,
                       refrain_services_sim_player_move_result *out_value)
        -> refrain_status {
        if (out_value == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *player{find_player(self, handle, connection)};
        auto *world{find_world(self, handle)};
        if (world == nullptr || player == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        const auto verdict{
            world->submit_player_move(*player, sim::player_move_request{
                                                   .x = x,
                                                   .y = y,
                                                   .z = z,
                                                   .yaw = yaw,
                                                   .pitch = pitch,
                                                   .on_ground = on_ground != 0,
                                               })};
        *out_value = {};
        out_value->struct_size = REFRAIN_SERVICES_SIM_PLAYER_MOVE_RESULT_SIZE;
        out_value->corrected =
            verdict == sim::player_move_verdict::corrected ? 1 : 0;
        out_value->x = player->x;
        out_value->y = player->y;
        out_value->z = player->z;
        out_value->yaw = player->yaw;
        out_value->pitch = player->pitch;
        out_value->view_distance = player->view_distance;
        return REFRAIN_STATUS_OK;
    }

    static auto take_block_edits(void *self,
                                 refrain_services_sim_handle_sim_world handle,
                                 refrain_services_sim_block_edit_batch *out)
        -> refrain_status {
        if (out == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        const auto edits{world->take_block_edits()};
        provider->block_edit_cache.clear();
        provider->block_edit_cache.reserve(edits.size());
        for (const auto &change : edits) {
            refrain_core_block_change entry{};
            entry.struct_size = REFRAIN_CORE_BLOCK_CHANGE_SIZE;
            entry.pos.struct_size = REFRAIN_CORE_BLOCK_POS_SIZE;
            entry.pos.x = change.pos.x;
            entry.pos.y = change.pos.y;
            entry.pos.z = change.pos.z;
            entry.old_state = change.old_state;
            entry.new_state = change.new_state;
            provider->block_edit_cache.push_back(entry);
        }
        out->struct_size = REFRAIN_SERVICES_SIM_BLOCK_EDIT_BATCH_SIZE;
        out->entries.data = provider->block_edit_cache.data();
        out->entries.len = provider->block_edit_cache.size();
        return REFRAIN_STATUS_OK;
    }

    static auto take_light_changes(void *self,
                                   refrain_services_sim_handle_sim_world handle,
                                   refrain_services_sim_light_change_batch *out)
        -> refrain_status {
        if (out == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *world{provider->find(handle)};
        if (world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        const auto changes{world->take_light_changes()};
        provider->light_change_cache.clear();
        provider->light_change_cache.reserve(changes.size());
        for (const auto &change : changes) {
            refrain_services_sim_light_section_change entry{};
            entry.struct_size = REFRAIN_SERVICES_SIM_LIGHT_SECTION_CHANGE_SIZE;
            entry.pos.struct_size = REFRAIN_CORE_CHUNK_POS_SIZE;
            entry.pos.x = change.pos.x;
            entry.pos.z = change.pos.z;
            entry.section_y = change.section_y;
            provider->light_change_cache.push_back(entry);
        }
        out->struct_size = REFRAIN_SERVICES_SIM_LIGHT_CHANGE_BATCH_SIZE;
        out->entries.data = provider->light_change_cache.data();
        out->entries.len = provider->light_change_cache.size();
        return REFRAIN_STATUS_OK;
    }

    static auto
    set_event_listener(void *self, refrain_services_sim_handle_sim_world handle,
                       refrain_services_sim_sim_event_listener listener,
                       void *userdata) -> refrain_status {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *entry{provider->find_opened(handle)};
        if (entry == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        entry->event_listener = listener;
        entry->event_listener_userdata =
            listener == nullptr ? nullptr : userdata;
        return REFRAIN_STATUS_OK;
    }

    [[nodiscard]] static auto
    find_world(void *self, refrain_services_sim_handle_sim_world handle)
        -> sim::world * {
        auto *provider{static_cast<sim_provider *>(self)};
        return provider == nullptr ? nullptr : provider->find(handle);
    }

    /// Resolve one player record by connection for the write calls.
    [[nodiscard]] static auto
    find_player(void *self, refrain_services_sim_handle_sim_world handle,
                std::uint64_t connection) -> sim::player_state * {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr) {
            return nullptr;
        }
        auto *world{provider->find(handle)};
        return world == nullptr
                   ? nullptr
                   : world->players().find_by_connection(connection);
    }

    /// What this provider declares: every open world of this instance is one
    /// in-process aggregate that `acquire_aggregate` can name.
    static auto capabilities(void *self,
                             refrain_services_sim_sim_capabilities *out)
        -> refrain_status {
        if (self == nullptr || out == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        refrain::contracts::init_struct(*out);
        out->in_process_aggregate = 1;
        return REFRAIN_STATUS_OK;
    }

    /// Name the aggregate behind one open world. The handle is validated
    /// against this instance's live worlds, so a closed or foreign handle names
    /// nothing. The returned reference is borrowed: this provider owns the
    /// object and keeps it alive until `close_world` returns for the handle.
    static auto acquire_aggregate(void *self,
                                  refrain_services_sim_handle_sim_world handle,
                                  refrain_services_sim_sim_aggregate *out)
        -> refrain_status {
        auto *provider{static_cast<sim_provider *>(self)};
        if (provider == nullptr || out == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
        }
        auto *entry{provider->find_opened(handle)};
        if (entry == nullptr || entry->world == nullptr) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
        }
        refrain::contracts::init_struct(*out);
        out->aggregate = entry->world.get();
        out->layout = aggregate_layout_sim_world;
        return REFRAIN_STATUS_OK;
    }
};

auto sim_vtable() -> const refrain_services_sim_vtable & {
    static const refrain_services_sim_vtable table{
        .struct_size = REFRAIN_SERVICES_SIM_VTABLE_SIZE,
        .abi_major = REFRAIN_SERVICES_SIM_ABI_MAJOR,
        .abi_minor = REFRAIN_SERVICES_SIM_ABI_MINOR,
        .abi_patch = REFRAIN_SERVICES_SIM_ABI_PATCH,
        .open_world = &sim_provider::open_world,
        .close_world = &sim_provider::close_world,
        .tick = &sim_provider::tick,
        .ticks = &sim_provider::ticks,
        .state_hash = &sim_provider::state_hash,
        .set_blocks = &sim_provider::set_blocks,
        .spawn_entity = &sim_provider::spawn_entity,
        .remove_entity = &sim_provider::remove_entity,
        .player_count = &sim_provider::player_count,
        .player_at = &sim_provider::player_at,
        .player_by_connection = &sim_provider::player_by_connection,
        .add_player = &sim_provider::add_player,
        .remove_player = &sim_provider::remove_player,
        .set_player_transform = &sim_provider::set_player_transform,
        .set_player_position = &sim_provider::set_player_position,
        .set_player_view_distance = &sim_provider::set_player_view_distance,
        .move_player = &sim_provider::move_player,
        .jump = &sim_provider::jump,
        .seed = &sim_provider::seed,
        .set_spawn_point = &sim_provider::set_spawn_point,
        .set_difficulty = &sim_provider::set_difficulty,
        .set_hardcore = &sim_provider::set_hardcore,
        .set_player_on_ground = &sim_provider::set_player_on_ground,
        .set_player_health = &sim_provider::set_player_health,
        .set_player_game_mode = &sim_provider::set_player_game_mode,
        .set_player_input = &sim_provider::set_player_input,
        .set_player_flying = &sim_provider::set_player_flying,
        .set_player_selected_slot = &sim_provider::set_player_selected_slot,
        .damage_player = &sim_provider::damage_player,
        .respawn_player = &sim_provider::respawn_player,
        .player_inventory_count = &sim_provider::player_inventory_count,
        .player_inventory_at = &sim_provider::player_inventory_at,
        .set_player_inventory_at = &sim_provider::set_player_inventory_at,
        .add_item = &sim_provider::add_item,
        .remove_item = &sim_provider::remove_item,
        .damage_item = &sim_provider::damage_item,
        .set_item_table = &sim_provider::set_item_table,
        .set_block_light_table = &sim_provider::set_block_light_table,
        .submit_player_move = &sim_provider::submit_player_move,
        .player_by_entity = &sim_provider::player_by_entity,
        .set_player_food = &sim_provider::set_player_food,
        .add_player_experience = &sim_provider::add_player_experience,
        .entity_count = &sim_provider::entity_count,
        .entity_at = &sim_provider::entity_at,
        .take_block_edits = &sim_provider::take_block_edits,
        .take_light_changes = &sim_provider::take_light_changes,
        .set_event_listener = &sim_provider::set_event_listener,
        .capabilities = &sim_provider::capabilities,
        .acquire_aggregate = &sim_provider::acquire_aggregate,
    };
    return table;
}

auto make_sim_vanilla(refrain::mod::host &host) -> refrain::status {
    static std::unique_ptr<sim_provider> provider{};
    provider = std::make_unique<sim_provider>();
    // The kernel service is sealed and registered before any mod factory runs;
    // when the embedding registers it, events also reach C ABI subscribers.
    if (const auto kernel{
            host.services().active_provider("refrain:host.kernel")};
        kernel && kernel->instance != nullptr) {
        const auto *api{
            static_cast<const refrain::mod::provider_api *>(kernel->instance)};
        if (api->vtable != nullptr) {
            const auto *vtable{
                static_cast<const refrain_host_kernel_vtable *>(api->vtable)};
            if (vtable->struct_size >= REFRAIN_HOST_KERNEL_VTABLE_SIZE) {
                provider->kernel_vtable = vtable;
                provider->kernel_self = api->self;
            }
        }
    }
    const refrain::mod::provider_api api{
        .vtable = &sim_vtable(),
        .self = provider.get(),
        .abi_major = REFRAIN_SERVICES_SIM_ABI_MAJOR,
    };
    auto status{host.register_provider("refrain:sim", api, "1.0.0")};
    if (!status) {
        provider.reset();
        return status;
    }
    return refrain::status_ok();
}

} // namespace

REFR_MOD_STATIC("refrain.sim.vanilla", "1.0.0", 1, make_sim_vanilla);
