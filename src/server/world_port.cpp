// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/world_port.hpp>

#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/services/sim.hpp>
#include <refrain/contracts/services/storage.hpp>
#include <refrain/contracts/services/world.hpp>
#include <refrain/core/error.hpp>
#include <refrain/kernel/service_registry.hpp>
#include <refrain/server/world_bootstrap.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "world_port_impl.hpp"

namespace {

/// True when a provider table is long enough to carry `slot` and fills it.
///
/// A provider built against an earlier layout has a shorter table, so reading
/// its later slot would run past the provider's own memory; the length stamp is
/// checked first. A table that predates the capability slot is reported as not
/// answering, which sends the caller down the contract port instead of
/// pretending the probe succeeded.
[[nodiscard]] auto offers(const std::uint32_t table_size,
                          const std::uint32_t required_size,
                          const void *slot) noexcept -> bool {
    return table_size >= required_size && slot != nullptr;
}

} // namespace

namespace refrain::server {

// --- selection --------------------------------------------------------------

auto supports_direct_world_port(const server_service_handles &services) noexcept
    -> bool {
    if (services.world == nullptr || services.sim == nullptr ||
        services.storage == nullptr || services.world_self == nullptr ||
        services.sim_self == nullptr || services.storage_self == nullptr) {
        return false;
    }
    // The direct path serves world operations on the providers' own in-process
    // objects, so it is available only when all three declare that their state
    // is such an object. Each answer comes from the selected provider through
    // its contract table: nothing here compares a provider id, so a second
    // implementation of any of the three services can opt in or out by
    // declaring what it actually does.
    if (!offers(
            services.storage->struct_size, REFRAIN_SERVICES_STORAGE_VTABLE_SIZE,
            reinterpret_cast<const void *>(services.storage->capabilities))) {
        return false;
    }
    const refrain::services::storage::provider storage{*services.storage,
                                                       services.storage_self};
    auto store{storage.capabilities()};
    if (!store ||
        store->struct_size !=
            REFRAIN_SERVICES_STORAGE_STORAGE_CAPABILITIES_SIZE ||
        store->in_process_store == 0) {
        return false;
    }
    if (!offers(services.sim->struct_size, REFRAIN_SERVICES_SIM_VTABLE_SIZE,
                reinterpret_cast<const void *>(services.sim->capabilities))) {
        return false;
    }
    const refrain::services::sim::provider sim{*services.sim,
                                               services.sim_self};
    auto aggregate{sim.capabilities()};
    if (!aggregate ||
        aggregate->struct_size != REFRAIN_SERVICES_SIM_SIM_CAPABILITIES_SIZE ||
        aggregate->in_process_aggregate == 0) {
        return false;
    }
    if (!offers(services.world->struct_size, REFRAIN_SERVICES_WORLD_VTABLE_SIZE,
                reinterpret_cast<const void *>(services.world->capabilities))) {
        return false;
    }
    const refrain::services::world::provider world{*services.world,
                                                   services.world_self};
    auto served{world.capabilities()};
    return served &&
           served->struct_size ==
               REFRAIN_SERVICES_WORLD_WORLD_CAPABILITIES_SIZE &&
           served->in_process_world != 0;
}

auto select_world_port(const server_service_handles &services) noexcept
    -> world_port_choice {
    return supports_direct_world_port(services) ? world_port_choice::direct
                                                : world_port_choice::contract;
}

auto validate_cached_providers(const server_service_handles &services,
                               const kernel::service_registry &registry)
    -> status {
    struct cached_slot {
        std::string_view service;
        bool present;
        std::uint64_t generation;
    };
    const std::array<cached_slot, 3> slots{{
        {"refrain:world", services.world != nullptr, services.world_generation},
        {"refrain:sim", services.sim != nullptr, services.sim_generation},
        {"refrain:storage", services.storage != nullptr,
         services.storage_generation},
    }};
    for (const auto &slot : slots) {
        if (!slot.present || slot.generation == 0) {
            continue;
        }
        kernel::provider_handle handle{};
        handle.provider.service = std::string{slot.service};
        handle.generation = slot.generation;
        auto verdict{registry.validate(handle)};
        if (!verdict) {
            return std::unexpected{make_error(
                verdict.error().code,
                fmt::format("the tick loop cached {} generation {} but the "
                            "committed composition no longer holds it at "
                            "epoch {}; stopping instead of calling a retired "
                            "provider",
                            slot.service, slot.generation, registry.epoch()))};
        }
    }
    return status_ok();
}

// --- residency defaults -----------------------------------------------------

namespace {

/// A port whose provider exposes no residency calls cannot pin, release or
/// unload a column. Naming the gap here keeps the chunk pipeline's bounds
/// honest instead of pretending the operation succeeded.
[[nodiscard]] auto residency_gap(std::string_view operation) -> error {
    return make_error(error_code::unsupported,
                      fmt::format("the active world port cannot serve {}: it "
                                  "keeps no in-process column store",
                                  operation));
}

} // namespace

auto world_port::hold_ticket(sim::chunk_pos, sim::ticket_kind) -> status {
    return std::unexpected{residency_gap("hold_ticket")};
}

auto world_port::remove_ticket(sim::chunk_pos) -> status {
    return std::unexpected{residency_gap("remove_ticket")};
}

auto world_port::unload_chunks(std::span<const sim::chunk_pos>, bool /*commit*/)
    -> status {
    return std::unexpected{residency_gap("unload_chunks")};
}

auto world_port::resident_chunks() const -> std::vector<sim::chunk_pos> {
    return {};
}

auto world_port::unticketed_chunks() const
    -> std::vector<sim::resident_column> {
    return {};
}

auto world_port::controls_residency() const noexcept -> bool { return false; }

// --- direct port ------------------------------------------------------------

namespace {

/// Copy the fields of an in-process record into the value the port projects.
/// The runtime owns the table on this path, so the copy is a plain value copy:
/// a caller may keep the result after the next port call.
[[nodiscard]] auto project_player(const sim::player_state &record)
    -> player_projection {
    return player_projection{
        .connection = record.connection,
        .profile_id = record.profile_id,
        .name = record.name,
        .world = record.world,
        .entity_id = record.id,
        .x = record.x,
        .y = record.y,
        .z = record.z,
        .yaw = record.yaw,
        .pitch = record.pitch,
        .on_ground = record.on_ground,
        .game_mode = record.game_mode,
        .health = record.health,
        .view_distance = record.view_distance,
        .client_driven = record.client_driven,
        .dead = record.dead,
        .food_level = record.food_level,
        .saturation = record.saturation,
        .experience_progress = record.experience_progress,
        .experience_level = record.experience_level,
        .total_experience = record.total_experience,
        .last_attacker = record.last_attacker,
        .last_damage = static_cast<std::uint32_t>(record.last_damage),
        .selected_slot = record.selected_slot,
    };
}

/// The first-party path: the runtime owns the `sim::world` and every port call
/// lands on it unchanged. Also usable as a borrowed wrapper around a world a
/// test already opened.
class direct_world_port final : public world_port {
  public:
    direct_world_port() = default;
    explicit direct_world_port(sim::world &world) noexcept : world_{&world} {}

    auto open(std::string_view path) -> status override {
        if (world_ != nullptr) {
            return std::unexpected{
                make_error(error_code::already_exists,
                           "direct world port already holds an open world")};
        }
        auto opened{sim::world::open(path)};
        if (!opened) {
            return std::unexpected{std::move(opened.error())};
        }
        owned_.emplace(std::move(*opened));
        world_ = &*owned_;
        return status_ok();
    }

    void close() noexcept override {
        world_ = nullptr;
        owned_.reset();
    }

    auto level() -> result<world::level_projection> override {
        return world().store().project_level();
    }

    auto loaded_chunks() const noexcept -> std::size_t override {
        return world().loaded_chunks();
    }

    auto set_zstd_level(int level) -> status override {
        return world().store().set_zstd_level(level);
    }

    auto set_zstd_policy(const sim::zstd_policy &policy) -> status override {
        return world().set_zstd_policy(policy);
    }

    auto zstd_level() const noexcept -> std::optional<int> override {
        return world_ == nullptr
                   ? std::nullopt
                   : std::optional<int>{world().store().zstd_level()};
    }

    void seed(std::uint64_t value) noexcept override { world().seed(value); }

    void set_item_table(sim::item_table table) override {
        world().set_item_table(std::move(table));
    }

    auto set_block_light_table(sim::block_light_table table)
        -> status override {
        world().set_block_light_table(std::move(table));
        return status_ok();
    }

    auto players() noexcept -> sim::player_table * override {
        return world_ == nullptr ? nullptr : &world().players();
    }

    auto registry() noexcept -> sim::block_registry * override {
        return world_ == nullptr ? nullptr : &world().registry();
    }

    auto events() noexcept -> core::events::bus * override {
        return world_ == nullptr ? nullptr : &world().events();
    }

    auto items() const noexcept -> const sim::item_table * override {
        return world_ == nullptr ? nullptr : &world().items();
    }

    // The entity view is the authoritative read path; this accessor projects
    // it into the flat id-keyed map the interface returns. The projection is
    // rebuilt on every call instead of being kept in sync, so a pointer from an
    // earlier call is only valid until the next one.
    auto entities() const noexcept
        -> const std::map<sim::entity_id, sim::entity_state> * override {
        if (world_ == nullptr) {
            return nullptr;
        }
        entity_projection_.clear();
        world_->entities().each([this](const sim::entity_state &state) {
            entity_projection_.emplace(state.id, state);
        });
        return &entity_projection_;
    }

    auto sim_world() noexcept -> sim::world * override { return world_; }
    auto sim_world() const noexcept -> const sim::world * override {
        return world_;
    }

    auto add_ticket(sim::chunk_pos pos, sim::ticket_kind kind)
        -> status override {
        return world().add_ticket(pos, kind);
    }

    auto ticket_count(sim::chunk_pos pos) const noexcept
        -> std::size_t override {
        return world().ticket_count(pos);
    }

    auto hold_ticket(sim::chunk_pos pos, sim::ticket_kind kind)
        -> status override {
        return world().hold_ticket(pos, kind);
    }

    auto remove_ticket(sim::chunk_pos pos) -> status override {
        return world().remove_ticket(pos);
    }

    auto unload_chunks(std::span<const sim::chunk_pos> positions, bool commit)
        -> status override {
        return world().unload_chunks(positions, commit);
    }

    auto resident_chunks() const -> std::vector<sim::chunk_pos> override {
        return world().chunk_positions();
    }

    auto unticketed_chunks() const
        -> std::vector<sim::resident_column> override {
        return world().unticketed_chunks();
    }

    auto controls_residency() const noexcept -> bool override {
        return world_ != nullptr;
    }

    auto add_player(sim::player_table::registration record)
        -> result<sim::entity_id> override {
        return world().add_player(std::move(record));
    }

    auto remove_player(std::uint64_t connection) -> result<bool> override {
        return world().remove_player(connection);
    }

    auto player_count() -> result<std::uint32_t> override {
        return static_cast<std::uint32_t>(world().players().size());
    }

    auto player_at(std::uint32_t index) -> result<player_projection> override {
        const auto *record{world().players().nth(index)};
        if (record == nullptr) {
            return std::unexpected{
                make_error(error_code::not_found,
                           fmt::format("no player is at index {}", index))};
        }
        return project_player(*record);
    }

    auto player(std::uint64_t connection)
        -> result<player_projection> override {
        const auto *record{world().players().find_by_connection(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        return project_player(*record);
    }

    auto player_by_entity(sim::entity_id id)
        -> result<player_projection> override {
        if (world_ == nullptr) {
            return std::unexpected{make_error(error_code::not_initialized,
                                              "the direct world is not open")};
        }
        const auto *record{world().players().find(id)};
        if (record == nullptr) {
            return std::unexpected{
                make_error(error_code::not_found,
                           fmt::format("entity {} owns no player", id))};
        }
        return project_player(*record);
    }

    auto set_player_transform(std::uint64_t connection, double x, double y,
                              double z, float yaw, float pitch)
        -> status override {
        auto *record{world().players().find_by_connection(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        record->x = x;
        record->y = y;
        record->z = z;
        record->yaw = yaw;
        record->pitch = pitch;
        return status_ok();
    }

    auto submit_player_move(std::uint64_t connection, double x, double y,
                            double z, float yaw, float pitch, bool on_ground)
        -> result<player_move_outcome> override {
        auto *record{world().players().find_by_connection(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        const auto verdict{
            world().submit_player_move(*record, sim::player_move_request{
                                                    .x = x,
                                                    .y = y,
                                                    .z = z,
                                                    .yaw = yaw,
                                                    .pitch = pitch,
                                                    .on_ground = on_ground,
                                                })};
        return player_move_outcome{
            .corrected = verdict == sim::player_move_verdict::corrected,
            .x = record->x,
            .y = record->y,
            .z = record->z,
            .yaw = record->yaw,
            .pitch = record->pitch,
            .view_distance = record->view_distance,
        };
    }

    auto set_player_position(std::uint64_t connection, double x, double y,
                             double z) -> status override {
        auto *record{world().players().find_by_connection(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        world().set_player_position(*record, x, y, z);
        return status_ok();
    }

    auto set_player_view_distance(std::uint64_t connection,
                                  std::int32_t distance) -> status override {
        if (distance < 0) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("view distance {} is negative", distance))};
        }
        auto *record{world().players().find_by_connection(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        record->view_distance = distance;
        return status_ok();
    }

    auto move_player(std::uint64_t connection, double dx, double dy, double dz)
        -> result<bool> override {
        auto *record{world().players().find_by_connection(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        return world().move_player(*record, dx, dy, dz);
    }

    auto jump(std::uint64_t connection) -> status override {
        auto *record{world().players().find_by_connection(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        world().jump(*record);
        return status_ok();
    }

    auto set_player_food(std::uint64_t connection, std::int32_t food_level)
        -> status override {
        if (food_level < 0 || food_level > 20) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("food level {} is outside 0..20", food_level))};
        }
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return player_missing(connection);
        }
        record->food_level = food_level;
        record->saturation =
            std::min(record->saturation, static_cast<float>(food_level));
        return status_ok();
    }

    auto add_player_experience(std::uint64_t connection, std::int32_t points)
        -> result<std::int32_t> override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        sim::add_experience(*record, points);
        return record->experience_level;
    }

    auto set_player_on_ground(std::uint64_t connection, bool value)
        -> status override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return player_missing(connection);
        }
        record->on_ground = value;
        return status_ok();
    }

    auto set_player_health(std::uint64_t connection, float health)
        -> status override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return player_missing(connection);
        }
        record->health = health;
        return status_ok();
    }

    auto set_player_game_mode(std::uint64_t connection, std::uint32_t mode)
        -> status override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return player_missing(connection);
        }
        sim::set_player_game_mode(world(), *record, mode);
        return status_ok();
    }

    auto set_player_input(std::uint64_t connection, std::uint8_t flags)
        -> status override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return player_missing(connection);
        }
        record->input = static_cast<sim::player_input>(flags);
        return status_ok();
    }

    auto set_player_flying(std::uint64_t connection, bool value)
        -> status override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return player_missing(connection);
        }
        record->flying = value;
        return status_ok();
    }

    auto set_player_selected_slot(std::uint64_t connection, std::uint8_t slot)
        -> status override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return player_missing(connection);
        }
        record->selected_slot = slot;
        return status_ok();
    }

    auto damage_player(std::uint64_t connection, std::uint32_t source,
                       float amount, std::uint64_t attacker)
        -> result<bool> override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        if (record->dead) {
            return false;
        }
        if (source >
            static_cast<std::uint32_t>(sim::damage_source::mob_attack)) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           fmt::format("damage source {} is unknown", source))};
        }
        return world().damage_player(
            *record, static_cast<sim::damage_source>(source), amount, attacker);
    }

    auto respawn_player(std::uint64_t connection, double x, double y, double z,
                        float yaw, float pitch) -> status override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return player_missing(connection);
        }
        world().respawn_player(*record, x, y, z, yaw, pitch);
        return status_ok();
    }

    auto set_spawn_point(const sim::world::spawn_point &point)
        -> status override {
        world().set_spawn_point(point);
        return status_ok();
    }

    auto set_difficulty(std::uint32_t value) -> status override {
        world().set_difficulty(value);
        return status_ok();
    }

    auto set_hardcore(bool value) -> status override {
        world().set_hardcore(value);
        return status_ok();
    }

    auto add_item(std::uint64_t connection, std::string_view item,
                  std::uint32_t count) -> status override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return player_missing(connection);
        }
        return world().add_item(*record, item, count);
    }

    auto remove_item(std::uint64_t connection, std::string_view item,
                     std::uint32_t count) -> result<bool> override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        return world().remove_item(*record, item, count);
    }

    auto damage_item(std::uint64_t connection, std::size_t index,
                     std::uint32_t amount)
        -> result<sim::damage_result> override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        return world().damage_item(*record, index, amount);
    }

    auto player_inventory(std::uint64_t connection)
        -> result<std::vector<sim::item_stack>> override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        return record->inventory;
    }

    auto player_inventory_at(std::uint64_t connection, std::size_t index)
        -> result<sim::item_stack> override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("connection {} owns no player", connection))};
        }
        if (index >= record->inventory.size()) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("inventory slot {} is outside the {} slots of "
                            "connection {}",
                            index, record->inventory.size(), connection))};
        }
        return record->inventory[index];
    }

    auto set_player_inventory_slot(std::uint64_t connection, std::size_t index,
                                   const sim::item_stack &stack)
        -> status override {
        auto *record{player_record(connection)};
        if (record == nullptr) {
            return player_missing(connection);
        }
        if (index >= record->inventory.size()) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("inventory slot {} is outside the {} slots of "
                            "connection {}",
                            index, record->inventory.size(), connection))};
        }
        record->inventory[index] = stack;
        return status_ok();
    }

    auto spawn_entity(std::string_view type, double x, double y, double z)
        -> result<sim::entity_id> override {
        auto spawned{world().spawn_entity(type, x, y, z)};
        if (!spawned) {
            return std::unexpected{std::move(spawned.error())};
        }
        publish_event(services::sim::entity_spawned{
            .id = *spawned,
            .type = type,
            .x = x,
            .y = y,
            .z = z,
        });
        return *spawned;
    }

    auto remove_entity(sim::entity_id id) -> bool override {
        if (!world().remove_entity(id)) {
            return false;
        }
        publish_event(services::sim::entity_removed{.id = id});
        return true;
    }

    auto entity_count() -> result<std::uint32_t> override {
        if (world_ == nullptr) {
            return std::unexpected{make_error(error_code::not_initialized,
                                              "the direct world is not open")};
        }
        return static_cast<std::uint32_t>(world().entities().size());
    }

    auto entity_at(std::uint32_t index) -> result<entity_projection> override {
        if (world_ == nullptr) {
            return std::unexpected{make_error(error_code::not_initialized,
                                              "the direct world is not open")};
        }
        auto state{world().entities().at(index)};
        if (!state) {
            return std::unexpected{
                make_error(error_code::not_found,
                           fmt::format("no entity is at index {}", index))};
        }
        return entity_projection{
            .id = state->id,
            .type = std::move(state->type),
            .x = state->x,
            .y = state->y,
            .z = state->z,
        };
    }

    auto block_at(const sim::block_pos &pos) const noexcept
        -> sim::block_state_id override {
        return world().block_at(pos);
    }

    auto set_block(const sim::block_pos &pos, sim::block_state_id value)
        -> status override {
        const sim::block_change change{
            .pos = pos, .old_state = world().block_at(pos), .new_state = value};
        auto applied{set_blocks(std::span{&change, 1})};
        if (!applied) {
            return std::unexpected{std::move(applied.error())};
        }
        return status_ok();
    }

    auto set_blocks(std::span<const sim::block_change> changes)
        -> result<std::size_t> override {
        std::vector<sim::block_change> published{};
        auto subscription{world().events().subscribe<sim::block_batch_event>(
            [&published](const sim::block_batch_event &batch) {
                published.assign(batch.changes.begin(), batch.changes.end());
            })};
        auto applied{world().set_blocks(changes)};
        world().events().unsubscribe(subscription);
        if (!applied) {
            return std::unexpected{std::move(applied.error())};
        }
        // Publish one typed event per applied change in ascending position
        // order, matching the sequence the sim provider emits over the
        // contract, so a subscriber observes the same stream on both paths.
        std::stable_sort(
            published.begin(), published.end(),
            [](const sim::block_change &left, const sim::block_change &right) {
                if (left.pos.x != right.pos.x) {
                    return left.pos.x < right.pos.x;
                }
                if (left.pos.y != right.pos.y) {
                    return left.pos.y < right.pos.y;
                }
                return left.pos.z < right.pos.z;
            });
        for (const auto &change : published) {
            publish_event(services::sim::block_changed{
                .x = static_cast<std::int32_t>(change.pos.x),
                .y = static_cast<std::int32_t>(change.pos.y),
                .z = static_cast<std::int32_t>(change.pos.z),
                .old_state = change.old_state,
                .new_state = change.new_state,
            });
        }
        return *applied;
    }

    auto read_clock() -> result<clock_projection> override {
        if (world_ == nullptr) {
            return std::unexpected{make_error(error_code::not_initialized,
                                              "the direct world is not open")};
        }
        const auto &clock{world().clock()};
        return clock_projection{
            .clock = clock.snapshot(),
            .weather = clock.weather(),
        };
    }

    auto set_clock_ticks(std::int64_t ticks) -> status override {
        if (world_ == nullptr) {
            return std::unexpected{make_error(error_code::not_initialized,
                                              "the direct world is not open")};
        }
        world().clock().set_total_ticks(ticks);
        return status_ok();
    }

    auto add_clock_ticks(std::int64_t ticks) -> status override {
        if (world_ == nullptr) {
            return std::unexpected{make_error(error_code::not_initialized,
                                              "the direct world is not open")};
        }
        world().clock().add_total_ticks(ticks);
        return status_ok();
    }

    auto set_clock_paused(bool paused) -> status override {
        if (world_ == nullptr) {
            return std::unexpected{make_error(error_code::not_initialized,
                                              "the direct world is not open")};
        }
        world().clock().set_paused(paused);
        return status_ok();
    }

    auto set_weather(bool raining, bool thundering, std::int32_t clear_time,
                     std::int32_t rain_duration, std::int32_t thunder_duration)
        -> status override {
        if (world_ == nullptr) {
            return std::unexpected{make_error(error_code::not_initialized,
                                              "the direct world is not open")};
        }
        world().clock().set_weather(raining, thundering, clear_time,
                                    rain_duration, thunder_duration);
        return status_ok();
    }

    auto block_key(sim::block_state_id id) const -> std::string_view override {
        return world().registry().key(id);
    }

    auto intern_block(std::string key) -> result<sim::block_state_id> override {
        return world().registry().intern(std::move(key));
    }

    auto block_state_count() const noexcept -> std::size_t override {
        return world_ == nullptr ? 0 : world().registry().size();
    }

    auto column_loaded(const sim::chunk_pos &pos) const noexcept
        -> bool override {
        return world().find_chunk(pos) != nullptr;
    }

    auto chunk_load(const sim::chunk_pos &pos)
        -> result<sim::chunk *> override {
        auto loaded{world().ensure_chunk(pos)};
        if (!loaded) {
            return std::unexpected{std::move(loaded.error())};
        }
        return *loaded;
    }

    auto clock() noexcept -> sim::world_clock * override {
        return world_ == nullptr ? nullptr : &world().clock();
    }
    auto clock() const noexcept -> const sim::world_clock * override {
        return world_ == nullptr ? nullptr : &world().clock();
    }
    auto take_light_changes()
        -> std::vector<sim::light_section_change> override {
        return world().take_light_changes();
    }
    auto take_block_edits() -> std::vector<sim::block_change> override {
        return world().take_block_edits();
    }

    auto chunk_insert(const sim::chunk_pos &pos, sim::storage_chunk column)
        -> result<sim::chunk *> override {
        auto inserted{world().insert_chunk(pos, std::move(column))};
        if (!inserted) {
            return std::unexpected{std::move(inserted.error())};
        }
        return *inserted;
    }

    auto write_chunk(const sim::chunk_pos &pos,
                     const sim::storage_chunk &column) -> status override {
        return world().store().write_chunk(pos, column);
    }

    auto commit() -> status override { return world().store().commit(); }

    auto chunk_stored(const sim::chunk_pos &pos) -> result<bool> override {
        if (world_ == nullptr) {
            return std::unexpected{make_error(error_code::not_initialized,
                                              "the direct world is not open")};
        }
        return world().store().contains(pos);
    }

    auto snapshot_pending()
        -> result<std::vector<sim::pending_snapshot>> override {
        return world().snapshot_pending();
    }

    auto write_pending(std::span<const sim::pending_snapshot> pending)
        -> result<std::vector<sim::snapshot_entry>> override {
        return world().write_pending(pending);
    }

    void mark_clean(
        std::span<const sim::snapshot_entry> snapshot) noexcept override {
        world().mark_clean(snapshot);
    }

    auto flush() -> status override { return world().flush(); }

    auto compact_stores() -> result<world::world_compact> override {
        return world().compact_stores();
    }

    auto compact_regions(std::uint64_t min_bytes, std::uint32_t garbage_percent)
        -> result<std::size_t> override {
        return world().compact_regions(min_bytes, garbage_percent);
    }

    auto rebuild_palette(unsigned threads)
        -> result<world::palette_maintenance_report> override {
        return world().rebuild_palette_in_place(threads,
                                                world().store().zstd_level());
    }

    auto store_valid() const noexcept -> bool override {
        return world_ != nullptr && world().store().valid();
    }

    void tick() noexcept override { world().tick(); }

    auto ticks() const noexcept -> std::int64_t override {
        return world().ticks();
    }

    auto state_hash() const -> data::digest32 override {
        return world().state_hash();
    }

    auto read_gameplay() -> result<world::gameplay_settings> override {
        return world().store().read_gameplay();
    }

    auto write_gameplay(const world::gameplay_settings &settings)
        -> status override {
        return world().store().write_gameplay(settings);
    }

    auto spawn_resolution_pending() -> result<bool> override {
        return world().store().spawn_resolution_pending();
    }

    auto set_spawn_resolution_pending(bool pending) -> status override {
        return world().store().set_spawn_resolution_pending(pending);
    }

    auto stored_spawn_free(const sim::block_pos &pos)
        -> result<std::optional<bool>> override {
        return world().stored_spawn_free(pos);
    }

    auto locate_surface_spawn(const sim::chunk_pos &center,
                              std::int32_t chunk_radius)
        -> result<std::optional<sim::world::surface_spawn>> override {
        return world().locate_surface_spawn(center, chunk_radius);
    }

    auto write_spawn(std::int32_t x, std::int32_t y, std::int32_t z)
        -> status override {
        return world().store().write_spawn(x, y, z);
    }

    auto write_resolved_spawn(std::int32_t x, std::int32_t y, std::int32_t z)
        -> status override {
        return world().store().write_resolved_spawn(x, y, z);
    }

    auto fill_spawn_area(const world_bootstrap_config &config,
                         world::chunk_pos center)
        -> result<std::size_t> override {
        return generate_spawn_area(*this, config, center);
    }

  private:
    [[nodiscard]] auto world() -> sim::world & { return *world_; }
    [[nodiscard]] auto world() const -> const sim::world & { return *world_; }
    [[nodiscard]] auto player_record(std::uint64_t connection)
        -> sim::player_state * {
        return world_ == nullptr
                   ? nullptr
                   : world().players().find_by_connection(connection);
    }
    [[nodiscard]] static auto player_missing(std::uint64_t connection)
        -> status {
        return std::unexpected{make_error(
            error_code::not_found,
            fmt::format("connection {} owns no player", connection))};
    }

    /// Publish one typed contract event on the world bus, containing a
    /// listener exception the same way the world's own tick and block batch
    /// dispatch do: the bus already logged the failing listener and an applied
    /// change must not be rolled back by it.
    template <typename Event> void publish_event(const Event &event) noexcept {
        if (world_ == nullptr) {
            return;
        }
        // cleanup-only: the typed bus already logged the failing listener and
        // an applied change must not be rolled back.
        try {
            world().events().publish(event);
        } catch (...) {
        }
    }

    std::optional<sim::world> owned_{};
    sim::world *world_{nullptr};
    /// Flat projection of the entity view, rebuilt when the legacy accessor is
    /// called. Mutable because the accessor is `const` and the projection is a
    /// read cache, not world state.
    mutable std::map<sim::entity_id, sim::entity_state> entity_projection_{};
};

} // namespace

auto make_borrowed_world_port(sim::world &world)
    -> std::unique_ptr<world_port> {
    return std::make_unique<direct_world_port>(world);
}

auto make_world_port(const server_service_handles &services)
    -> std::unique_ptr<world_port> {
    if (select_world_port(services) == world_port_choice::direct) {
        return std::make_unique<direct_world_port>();
    }
    return detail::make_contract_world_port(services);
}

auto make_contract_world_port(const server_service_handles &services)
    -> std::unique_ptr<world_port> {
    return detail::make_contract_world_port(services);
}

auto make_direct_world_port() -> std::unique_ptr<world_port> {
    return std::make_unique<direct_world_port>();
}

} // namespace refrain::server
