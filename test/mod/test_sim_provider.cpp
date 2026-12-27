// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/builtin/image.hpp>
#include <refrain/contracts/abi.h>
#include <refrain/contracts/services/sim.hpp>
#include <refrain/contracts/services/storage.hpp>
#include <refrain/mod/discovery.hpp>
#include <refrain/mod/gamepack.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/sim/light.hpp>
#include <refrain/sim/player.hpp>
#include <refrain/world/create.hpp>
#include <refrain/world/model.hpp>
#include <refrain/world/store.hpp>

#include <boost/ut.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <system_error>
#include <tuple>
#include <vector>

namespace {
using namespace boost::ut;

namespace mod = refrain::mod;

namespace sim = refrain::services::sim;
namespace storage_service = refrain::services::storage;
namespace world = refrain::world;

[[nodiscard]] auto builtin_bytes() -> std::span<const std::byte> {
    return std::span<const std::byte>{refrain::builtin::image_data(),
                                      refrain::builtin::image_size()};
}

[[nodiscard]] auto load_plan() -> refrain::result<refrain::mod::composition> {
    auto spec{refrain::mod::load_gamepack_spec(
        std::string{REFRAIN_SOURCE_DIR} + "/gamepack/gamepack.toml", "server")};
    if (!spec) {
        return std::unexpected{spec.error()};
    }
    return refrain::mod::preview_composition(*spec);
}

/// Events one test listener captured. Strings are copied because the payload
/// views are only valid during the callback.
struct captured_sim_events {
    std::vector<std::int64_t> ticks{};
    std::vector<std::tuple<std::uint64_t, std::string, double, double, double>>
        spawns{};
    std::vector<std::uint64_t> removals{};
    std::vector<std::tuple<std::int32_t, std::int32_t, std::int32_t,
                           std::uint32_t, std::uint32_t>>
        blocks{};
};

void capture_sim_event(void *userdata, std::uint64_t event_type, void *payload,
                       std::uint64_t size) {
    auto *captured{static_cast<captured_sim_events *>(userdata)};
    if (captured == nullptr || payload == nullptr) {
        return;
    }
    if (event_type == REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_TYPE &&
        size == REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_SIZE) {
        const auto *event{
            static_cast<const refrain_services_sim_tick_event *>(payload)};
        captured->ticks.push_back(event->tick);
        return;
    }
    if (event_type == REFRAIN_SERVICES_SIM_EVENT_BLOCK_CHANGED_TYPE &&
        size == REFRAIN_SERVICES_SIM_EVENT_BLOCK_CHANGED_SIZE) {
        const auto *event{
            static_cast<const refrain_services_sim_block_changed *>(payload)};
        captured->blocks.emplace_back(event->x, event->y, event->z,
                                      event->old_state, event->new_state);
        return;
    }
    if (event_type == REFRAIN_SERVICES_SIM_EVENT_ENTITY_SPAWNED_TYPE &&
        size == REFRAIN_SERVICES_SIM_EVENT_ENTITY_SPAWNED_SIZE) {
        const auto *event{
            static_cast<const refrain_services_sim_entity_spawned *>(payload)};
        captured->spawns.emplace_back(
            event->id,
            std::string{refrain::contracts::as_string_view(event->type)},
            event->x, event->y, event->z);
        return;
    }
    if (event_type == REFRAIN_SERVICES_SIM_EVENT_ENTITY_REMOVED_TYPE &&
        size == REFRAIN_SERVICES_SIM_EVENT_ENTITY_REMOVED_SIZE) {
        const auto *event{
            static_cast<const refrain_services_sim_entity_removed *>(payload)};
        captured->removals.push_back(event->id);
    }
}

[[maybe_unused]] const suite tests = [] {
    "sim/refrain.sim.vanilla registers and serves tick/hash"_test = [] {
        auto plan{load_plan()};
        expect(static_cast<bool>(plan));
        if (!plan) {
            return;
        }
        refrain::mod::host host{};
        expect(static_cast<bool>(host.load(*plan, builtin_bytes())));
        const auto info{host.services().active_provider("refrain:sim")};
        expect(info.has_value());
        if (!info) {
            return;
        }
        expect(info->id == "refrain.sim.vanilla");
        const auto *api{
            static_cast<const refrain::mod::provider_api *>(info->instance)};
        expect(api != nullptr);
        if (api == nullptr) {
            return;
        }
        expect(api->abi_major == REFRAIN_SERVICES_SIM_ABI_MAJOR);
        const sim::provider provider{
            *static_cast<const refrain_services_sim_vtable *>(api->vtable),
            api->self};

        const auto stamp{
            std::chrono::steady_clock::now().time_since_epoch().count()};
        const auto directory{std::filesystem::temp_directory_path() /
                             ("refrain-sim-provider-" + std::to_string(stamp))};
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        {
            auto created{world::create_world(directory.string(), 42, "world")};
            expect(created.has_value());
            if (!created) {
                std::filesystem::remove_all(directory, error);
                return;
            }
        }
        {
            auto store{world::world_store::open(directory.string())};
            expect(store.has_value());
            if (!store) {
                std::filesystem::remove_all(directory, error);
                return;
            }
            world::chunk chunk{};
            chunk.format_version = world::chunk_format_version;
            chunk.status = refrain::storage::chunk_status::full;
            chunk.y_pos = 0;
            refrain::storage::section_record section{};
            section.y = 0;
            section.kind = refrain::storage::section_kind::single_value;
            section.block_count = 4096;
            section.palette.push_back(refrain::storage::palette_entry{
                .key = "minecraft:stone", .count = 4096, .state = 0});
            section.biome_kind = refrain::storage::section_kind::single_value;
            section.biome_palette.push_back("minecraft:plains");
            chunk.sections.push_back(std::move(section));
            expect(store->write_chunk({0, 0}, chunk).has_value());
            expect(store->commit().has_value());
        }
        // The runtime opens the level directory through `refrain:storage` and
        // hands the handle to the sim; the sim never opens it itself.
        const auto storage_info{
            host.services().active_provider("refrain:storage")};
        expect(storage_info.has_value());
        if (!storage_info) {
            std::filesystem::remove_all(directory, error);
            return;
        }
        const auto *storage_api{static_cast<const refrain::mod::provider_api *>(
            storage_info->instance)};
        expect(storage_api != nullptr);
        if (storage_api == nullptr) {
            std::filesystem::remove_all(directory, error);
            return;
        }
        const storage_service::provider storage{
            *static_cast<const refrain_services_storage_vtable *>(
                storage_api->vtable),
            storage_api->self};
        auto storage_config{storage_service::make_world_open_config()};
        const std::string path{directory.string()};
        storage_config.world_path = refrain_str{
            .data = reinterpret_cast<const std::uint8_t *>(path.data()),
            .len = path.size(),
        };
        storage_config.gamepack_id = refrain_str{};
        storage_config.flags = 0;
        auto store{storage.open_world(storage_config)};
        expect(store.has_value());
        if (!store) {
            std::filesystem::remove_all(directory, error);
            return;
        }

        auto config{sim::make_sim_config()};
        config.storage = *store;
        config.seed = 42;
        auto handle{provider.open_world(config)};
        expect(handle.has_value());
        if (!handle) {
            std::filesystem::remove_all(directory, error);
            return;
        }
        expect(provider.ticks(*handle) == 0);
        expect(provider.tick(*handle).has_value());
        expect(provider.tick(*handle).has_value());
        expect(provider.ticks(*handle) == 2);
        const auto hash{provider.state_hash(*handle)};
        expect(!hash.empty());
        expect(provider.close_world(*handle).has_value());
        expect(!provider.tick(*handle).has_value());
        expect(storage.close_world(refrain::core::storage_world{store->world})
                   .has_value());
        std::filesystem::remove_all(directory, error);
    };

    "sim/refrain.sim.vanilla serves the player table over the ABI"_test = [] {
        auto plan{load_plan()};
        expect(static_cast<bool>(plan));
        if (!plan) {
            return;
        }
        refrain::mod::host host{};
        expect(static_cast<bool>(host.load(*plan, builtin_bytes())));
        const auto sim_info{host.services().active_provider("refrain:sim")};
        const auto storage_info{
            host.services().active_provider("refrain:storage")};
        expect(sim_info.has_value());
        expect(storage_info.has_value());
        if (!sim_info || !storage_info || sim_info->instance == nullptr ||
            storage_info->instance == nullptr) {
            return;
        }
        const auto *sim_api{static_cast<const refrain::mod::provider_api *>(
            sim_info->instance)};
        const auto *storage_api{static_cast<const refrain::mod::provider_api *>(
            storage_info->instance)};
        expect(sim_api != nullptr);
        expect(storage_api != nullptr);
        if (sim_api == nullptr || storage_api == nullptr) {
            return;
        }
        const sim::provider provider{
            *static_cast<const refrain_services_sim_vtable *>(sim_api->vtable),
            sim_api->self};
        const auto &raw_table{
            *static_cast<const refrain_services_sim_vtable *>(sim_api->vtable)};
        const storage_service::provider storage{
            *static_cast<const refrain_services_storage_vtable *>(
                storage_api->vtable),
            storage_api->self};

        const auto stamp{
            std::chrono::steady_clock::now().time_since_epoch().count()};
        const auto directory{std::filesystem::temp_directory_path() /
                             ("refrain-sim-players-" + std::to_string(stamp))};
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        {
            auto created{world::create_world(directory.string(), 42, "world")};
            expect(created.has_value());
            if (!created) {
                std::filesystem::remove_all(directory, error);
                return;
            }
        }
        {
            auto store{world::world_store::open(directory.string())};
            expect(store.has_value());
            if (!store) {
                std::filesystem::remove_all(directory, error);
                return;
            }
            world::chunk chunk{};
            chunk.format_version = world::chunk_format_version;
            chunk.status = refrain::storage::chunk_status::full;
            chunk.y_pos = 0;
            refrain::storage::section_record section{};
            section.y = 0;
            section.kind = refrain::storage::section_kind::single_value;
            section.block_count = 4096;
            section.palette.push_back(refrain::storage::palette_entry{
                .key = "minecraft:stone", .count = 4096, .state = 0});
            section.biome_kind = refrain::storage::section_kind::single_value;
            section.biome_palette.push_back("minecraft:plains");
            chunk.sections.push_back(std::move(section));
            expect(store->write_chunk({0, 0}, chunk).has_value());
            expect(store->commit().has_value());
        }
        auto storage_config{storage_service::make_world_open_config()};
        const std::string path{directory.string()};
        storage_config.world_path = refrain_str{
            .data = reinterpret_cast<const std::uint8_t *>(path.data()),
            .len = path.size(),
        };
        auto store{storage.open_world(storage_config)};
        expect(store.has_value());
        if (!store) {
            std::filesystem::remove_all(directory, error);
            return;
        }
        auto config{sim::make_sim_config()};
        config.storage = *store;
        config.seed = 42;
        auto handle{provider.open_world(config)};
        expect(handle.has_value());
        if (!handle) {
            std::filesystem::remove_all(directory, error);
            return;
        }

        expect(provider.player_count(*handle) == 0U);

        const auto register_player = [&provider,
                                      &handle](std::uint64_t connection,
                                               std::string_view name,
                                               std::uint32_t slots) {
            const std::array<std::uint8_t, 16> profile{
                static_cast<std::uint8_t>(connection),
                1,
                2,
                3,
                4,
                5,
                6,
                7,
                8,
                9,
                10,
                11,
                12,
                13,
                14,
                15};
            auto registration{sim::make_player_registration()};
            registration.connection = connection;
            registration.profile_id = refrain::contracts::to_borrowed(
                std::span<const std::uint8_t>{profile.data(), profile.size()});
            registration.name = refrain::contracts::to_borrowed(name);
            registration.world = refrain::contracts::to_borrowed("overworld");
            registration.x = 1.5;
            registration.y = 64.0;
            registration.z = -2.5;
            registration.game_mode = 1;
            registration.inventory_slots = slots;
            registration.client_driven =
                connection == ::refrain::sim::synthetic_connection ? 0 : 1;
            return provider.add_player(*handle, registration);
        };
        const auto console{register_player(::refrain::sim::synthetic_connection,
                                           "@console", 0)};
        const auto alice{register_player(7, "Alice", 36)};
        expect(console.has_value());
        expect(alice.has_value());
        if (!console || !alice) {
            static_cast<void>(provider.close_world(*handle));
            std::filesystem::remove_all(directory, error);
            return;
        }
        expect(*console == 1U);
        expect(*alice == 2U);
        expect(provider.player_count(*handle) == 2U);

        // The indexed accessor follows the state hash's ascending entity id
        // order.
        const auto first{provider.player_at(*handle, 0U)};
        expect(first.has_value());
        if (first) {
            expect(first->connection == ::refrain::sim::synthetic_connection);
            expect(refrain::contracts::as_string_view(first->name) ==
                   "@console");
            expect(refrain::contracts::as_string_view(first->world) ==
                   "overworld");
            expect(first->entity_id == *console);
            expect(first->x == 1.5);
            expect(first->y == 64.0);
            expect(first->z == -2.5);
            expect(first->game_mode == 1U);
            expect(first->health == 20.0F);
            expect(first->view_distance == 10);
            expect(refrain::contracts::as_bytes(first->profile_id).size() ==
                   16U);
        }
        const auto second{provider.player_at(*handle, 1U)};
        expect(second.has_value());
        if (second) {
            expect(second->connection == 7U);
            expect(refrain::contracts::as_string_view(second->name) == "Alice");
            expect(second->client_driven != 0);
            expect(second->dead == 0);
            expect(second->food_level == 20);
            expect(second->saturation == 5.0F);
            expect(second->experience_progress == 0.0F);
            expect(second->experience_level == 0);
            expect(second->total_experience == 0);
            expect(second->last_attacker == 0U);
            expect(second->last_damage == 0U);
            expect(second->selected_slot == 0U);
        }
        expect(!provider.player_at(*handle, 2U).has_value());

        const auto by_connection{provider.player_by_connection(*handle, 7U)};
        expect(by_connection.has_value());
        if (by_connection) {
            expect(by_connection->entity_id == *alice);
        }
        expect(!provider.player_by_connection(*handle, 8U).has_value());
        const auto by_entity{provider.player_by_entity(*handle, *alice)};
        expect(by_entity.has_value());
        if (by_entity) {
            expect(by_entity->connection == 7U);
            expect(by_entity->entity_id == *alice);
        }
        const auto missing_entity{provider.player_by_entity(*handle, 9999U)};
        expect(!missing_entity.has_value());
        if (!missing_entity) {
            expect(missing_entity.error() == sim::sim_error::not_found);
        }

        // An old consumer's 120-byte player projection and 96-byte
        // registration remain safe: appended fields are written only when the
        // caller's capacity covers them, and an old registration defaults
        // `client_driven` to false without reading past its buffer.
        constexpr auto legacy_info_size{
            offsetof(refrain_services_sim_player_info, client_driven)};
        constexpr auto legacy_registration_size{
            offsetof(refrain_services_sim_player_registration, client_driven)};
        alignas(refrain_services_sim_player_info)
            std::array<std::uint8_t, REFRAIN_SERVICES_SIM_PLAYER_INFO_SIZE>
                legacy_info_bytes{};
        legacy_info_bytes.fill(0xA5U);
        auto *legacy_info{reinterpret_cast<refrain_services_sim_player_info *>(
            legacy_info_bytes.data())};
        legacy_info->struct_size = static_cast<std::uint32_t>(legacy_info_size);
        expect(raw_table.player_by_connection(sim_api->self, handle->raw(), 7U,
                                              legacy_info) ==
               REFRAIN_STATUS_OK);
        expect(legacy_info->struct_size == legacy_info_size);
        expect(legacy_info->connection == 7U);
        for (auto index{legacy_info_size}; index < legacy_info_bytes.size();
             ++index) {
            expect(legacy_info_bytes[index] == 0xA5U);
        }
        legacy_info_bytes.fill(0xA5U);
        legacy_info->struct_size = static_cast<std::uint32_t>(legacy_info_size);
        expect(raw_table.player_at(sim_api->self, handle->raw(), 0U,
                                   legacy_info) == REFRAIN_STATUS_OK);
        expect(legacy_info->struct_size == legacy_info_size);
        for (auto index{legacy_info_size}; index < legacy_info_bytes.size();
             ++index) {
            expect(legacy_info_bytes[index] == 0xA5U);
        }
        legacy_info_bytes.fill(0xA5U);
        legacy_info->struct_size =
            static_cast<std::uint32_t>(legacy_info_size - 8U);
        expect(raw_table.player_by_connection(sim_api->self, handle->raw(), 7U,
                                              legacy_info) ==
               REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT);
        expect(legacy_info->struct_size ==
               static_cast<std::uint32_t>(legacy_info_size - 8U));
        for (auto index{sizeof(std::uint32_t)};
             index < legacy_info_bytes.size(); ++index) {
            expect(legacy_info_bytes[index] == 0xA5U);
        }
        // A 1.2 consumer passes the capacity through the survival fields but
        // not the newly appended ones; it still receives `client_driven` and
        // `dead` while the bytes past its capacity stay untouched.
        constexpr auto legacy_survival_size{
            offsetof(refrain_services_sim_player_info, food_level)};
        legacy_info_bytes.fill(0xA5U);
        legacy_info->struct_size =
            static_cast<std::uint32_t>(legacy_survival_size);
        expect(raw_table.player_by_connection(sim_api->self, handle->raw(), 7U,
                                              legacy_info) ==
               REFRAIN_STATUS_OK);
        expect(legacy_info->client_driven != 0);
        expect(legacy_info->dead == 0);
        for (auto index{legacy_survival_size}; index < legacy_info_bytes.size();
             ++index) {
            expect(legacy_info_bytes[index] == 0xA5U);
        }
        legacy_info_bytes.fill(0);
        legacy_info->struct_size = REFRAIN_SERVICES_SIM_PLAYER_INFO_SIZE;
        expect(raw_table.player_at(sim_api->self, handle->raw(), 1U,
                                   legacy_info) == REFRAIN_STATUS_OK);
        expect(legacy_info->struct_size ==
               REFRAIN_SERVICES_SIM_PLAYER_INFO_SIZE);
        expect(legacy_info->client_driven != 0);
        expect(legacy_info->dead == 0);

        auto legacy_registration{sim::make_player_registration()};
        legacy_registration.struct_size =
            static_cast<std::uint32_t>(legacy_registration_size);
        legacy_registration.connection = 9;
        legacy_registration.client_driven = 1;
        legacy_registration.profile_id =
            refrain::contracts::to_borrowed(std::span<const std::uint8_t>{});
        legacy_registration.name = refrain::contracts::to_borrowed("Legacy");
        legacy_registration.world =
            refrain::contracts::to_borrowed("overworld");
        legacy_registration.x = 0.5;
        legacy_registration.y = 64.0;
        legacy_registration.z = 0.5;
        legacy_registration.game_mode = 0;
        legacy_registration.inventory_slots = 4;
        std::uint64_t legacy_id{0};
        expect(raw_table.add_player(sim_api->self, handle->raw(),
                                    &legacy_registration,
                                    &legacy_id) == REFRAIN_STATUS_OK);
        const auto legacy_player{provider.player_by_connection(*handle, 9U)};
        expect(legacy_player.has_value());
        if (legacy_player) {
            expect(legacy_player->client_driven == 0);
            expect(legacy_player->dead == 0);
            expect(refrain::contracts::as_string_view(legacy_player->name) ==
                   "Legacy");
        }
        legacy_registration.struct_size =
            static_cast<std::uint32_t>(legacy_registration_size - 8U);
        legacy_registration.connection = 10;
        std::uint64_t rejected_id{0};
        expect(raw_table.add_player(sim_api->self, handle->raw(),
                                    &legacy_registration, &rejected_id) ==
               REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT);
        expect(raw_table.remove_player(sim_api->self, handle->raw(), 9U) == 1U);

        // Two connections cannot share a player, and a player needs a name.
        const auto duplicate{register_player(7, "Dup", 0)};
        expect(!duplicate.has_value());
        if (!duplicate) {
            expect(duplicate.error() == sim::sim_error::invalid_argument);
        }
        expect(provider.add_player(*handle, sim::make_player_registration())
                   .has_value() == false);

        // The connection-addressed writes reach the record the projection
        // reads back.
        expect(
            provider
                .set_player_transform(*handle, 7U, 4.0, 65.0, 6.0, 90.0F, -5.0F)
                .has_value());
        const auto turned{provider.player_by_connection(*handle, 7U)};
        expect(turned.has_value());
        if (turned) {
            expect(turned->x == 4.0);
            expect(turned->yaw == 90.0F);
        }
        expect(provider.set_player_position(*handle, 7U, 0.5, 70.0, 0.5)
                   .has_value());
        expect(provider.set_player_view_distance(*handle, 7U, 6).has_value());
        const auto moved{provider.move_player(*handle, 7U, 1.0, 0.0, 0.0)};
        expect(moved.has_value());
        if (moved) {
            expect(*moved);
        }
        const auto after_move{provider.player_by_connection(*handle, 7U)};
        expect(after_move.has_value());
        if (after_move) {
            expect(after_move->x == 1.5);
            expect(after_move->view_distance == 6);
        }
        expect(provider.jump(*handle, 7U).has_value());
        expect(
            !provider
                 .set_player_transform(*handle, 8U, 0.0, 0.0, 0.0, 0.0F, 0.0F)
                 .has_value());

        expect(provider.set_player_on_ground(*handle, 7U, true).has_value());
        expect(provider.set_player_health(*handle, 7U, 13.5F).has_value());
        expect(provider.set_player_game_mode(*handle, 7U, 2U).has_value());
        expect(provider.set_player_input(*handle, 7U, 5U).has_value());
        expect(provider.set_player_flying(*handle, 7U, true).has_value());
        expect(provider.set_player_selected_slot(*handle, 7U, 2U).has_value());
        const auto stated{provider.player_by_connection(*handle, 7U)};
        expect(stated.has_value());
        if (stated) {
            expect(stated->on_ground != 0);
            expect(stated->health == 13.5F);
            expect(stated->game_mode == 2U);
        }

        const auto hurt{provider.damage_player(*handle, 7U, 0, 3.0F, 0)};
        expect(hurt.has_value());
        if (hurt) {
            expect(*hurt);
        }
        const auto dead{provider.damage_player(*handle, 7U, 0, 100.0F, 0)};
        expect(dead.has_value());
        if (dead) {
            expect(*dead);
        }
        const auto dead_hit{provider.damage_player(*handle, 7U, 0, 1.0F, 0)};
        expect(dead_hit.has_value());
        if (dead_hit) {
            expect(!*dead_hit);
        }
        expect(provider.respawn_player(*handle, 7U, 3.5, 66.0, 4.5, 90.0F, 5.0F)
                   .has_value());
        const auto respawned{provider.player_by_connection(*handle, 7U)};
        expect(respawned.has_value());
        if (respawned) {
            expect(respawned->health == 20.0F);
            expect(respawned->x == 3.5);
            expect(respawned->y == 66.0);
            expect(respawned->z == 4.5);
            expect(respawned->yaw == 90.0F);
            expect(respawned->pitch == 5.0F);
        }

        expect(provider.set_player_food(*handle, 7U, 3).has_value());
        const auto fed{provider.player_by_connection(*handle, 7U)};
        expect(fed.has_value());
        if (fed) {
            expect(fed->food_level == 3);
            expect(fed->saturation == 3.0F);
        }
        expect(provider.set_player_food(*handle, 7U, 12).has_value());
        const auto fed_again{provider.player_by_connection(*handle, 7U)};
        expect(fed_again.has_value());
        if (fed_again) {
            expect(fed_again->food_level == 12);
            expect(fed_again->saturation == 3.0F);
        }
        const auto invalid_food{provider.set_player_food(*handle, 7U, 21)};
        expect(!invalid_food.has_value());
        if (!invalid_food) {
            expect(invalid_food.error() == sim::sim_error::invalid_argument);
        }
        const auto missing_food{provider.set_player_food(*handle, 8U, 10)};
        expect(!missing_food.has_value());
        if (!missing_food) {
            expect(missing_food.error() == sim::sim_error::not_found);
        }
        const auto level{provider.add_player_experience(*handle, 7U, 16)};
        expect(level.has_value());
        if (level) {
            expect(*level == 2);
        }
        const auto experienced{provider.player_by_connection(*handle, 7U)};
        expect(experienced.has_value());
        if (experienced) {
            expect(experienced->experience_level == 2);
            expect(experienced->total_experience == 16);
            expect(experienced->experience_progress == 0.0F);
        }
        const auto missing_experience{
            provider.add_player_experience(*handle, 8U, 5)};
        expect(!missing_experience.has_value());
        if (!missing_experience) {
            expect(missing_experience.error() == sim::sim_error::not_found);
        }
        const auto hurt_attack{
            provider.damage_player(*handle, 7U, 6U, 1.0F, 99U)};
        expect(hurt_attack.has_value());
        if (hurt_attack) {
            expect(*hurt_attack);
        }
        const auto wounded{provider.player_by_connection(*handle, 7U)};
        expect(wounded.has_value());
        if (wounded) {
            expect(wounded->health == 19.0F);
            expect(wounded->last_damage == 6U);
            expect(wounded->last_attacker == 99U);
        }

        captured_sim_events captured{};
        expect(
            provider.set_event_listener(*handle, &capture_sim_event, &captured)
                .has_value());
        const auto spawned{
            provider.spawn_entity(*handle, "minecraft:pig", 1.0, 2.0, 3.0)};
        expect(spawned.has_value());
        if (spawned) {
            expect(provider.entity_count(*handle) == 1U);
            const auto entity{provider.entity_at(*handle, 0U)};
            expect(entity.has_value());
            if (entity) {
                expect(entity->id == *spawned);
                expect(refrain::contracts::as_string_view(entity->type) ==
                       "minecraft:pig");
                expect(entity->x == 1.0);
                expect(entity->y == 2.0);
                expect(entity->z == 3.0);
            }
            const auto past{provider.entity_at(*handle, 1U)};
            expect(!past.has_value());
            if (!past) {
                expect(past.error() == sim::sim_error::not_found);
            }
            expect(provider.remove_entity(*handle, *spawned) == 1U);
            expect(provider.entity_count(*handle) == 0U);
            expect(provider.remove_entity(*handle, *spawned) == 0U);
        }
        auto change{refrain::core::block_change{}};
        refrain::contracts::init_struct(change);
        change.pos.struct_size = REFRAIN_CORE_BLOCK_POS_SIZE;
        change.pos.x = 0;
        change.pos.y = 2;
        change.pos.z = 0;
        change.old_state = 0;
        change.new_state = 0;
        const std::array<refrain::core::block_change, 1> changes{change};
        const auto applied{provider.set_blocks(*handle, changes)};
        expect(applied.has_value());
        if (applied) {
            expect(*applied == 1U);
        }
        const auto edits{provider.take_block_edits(*handle)};
        expect(edits.has_value());
        if (edits) {
            expect(edits->entries.len == 1U);
            if (edits->entries.len == 1U) {
                const auto &entry{edits->entries.data[0]};
                expect(entry.pos.x == 0);
                expect(entry.pos.y == 2);
                expect(entry.pos.z == 0);
                expect(entry.new_state == 0U);
            }
        }
        const auto drained{provider.take_block_edits(*handle)};
        expect(drained.has_value());
        if (drained) {
            expect(drained->entries.len == 0U);
        }
        const auto light{provider.take_light_changes(*handle)};
        expect(light.has_value());
        const auto light_again{provider.take_light_changes(*handle)};
        expect(light_again.has_value());
        if (light_again) {
            expect(light_again->entries.len == 0U);
        }
        expect(provider.tick(*handle).has_value());
        expect(captured.ticks.size() == 1U);
        if (!captured.ticks.empty()) {
            expect(captured.ticks.back() == provider.ticks(*handle));
        }
        expect(captured.spawns.size() == 1U);
        if (!captured.spawns.empty()) {
            const auto &[id, type, x, y, z] = captured.spawns.front();
            expect(spawned && id == *spawned);
            expect(type == "minecraft:pig");
            expect(x == 1.0);
            expect(y == 2.0);
            expect(z == 3.0);
        }
        expect(captured.removals.size() == 1U);
        if (!captured.removals.empty() && spawned) {
            expect(captured.removals.front() == *spawned);
        }
        expect(captured.blocks.size() == 1U);
        if (!captured.blocks.empty()) {
            const auto &[x, y, z, old_state, new_state] =
                captured.blocks.front();
            expect(x == 0);
            expect(y == 2);
            expect(z == 0);
            expect(new_state == 0U);
            expect(old_state != new_state);
        }
        expect(
            provider.set_event_listener(*handle, nullptr, nullptr).has_value());
        const auto cleared{
            provider.spawn_entity(*handle, "minecraft:cow", 2.0, 3.0, 4.0)};
        expect(cleared.has_value());
        if (cleared) {
            expect(provider.remove_entity(*handle, *cleared) == 1U);
        }
        expect(captured.spawns.size() == 1U);
        expect(captured.removals.size() == 1U);

        expect(provider.set_spawn_point(*handle, 1.5, 70.0, 2.5, 0.0F, 0.0F)
                   .has_value());
        expect(provider.set_difficulty(*handle, 3U).has_value());
        expect(provider.set_hardcore(*handle, true).has_value());
        provider.seed(*handle, 98765U);

        auto rule{sim::make_item_rule()};
        rule.name = refrain::contracts::to_borrowed("test:tool");
        rule.max_stack_size = 1;
        rule.max_damage = 10;
        const std::array<sim::item_rule, 1> rules{rule};
        expect(provider.set_item_table(*handle, rules).has_value());
        const auto light_table = [] {
            refrain::sim::block_light_table table{};
            table.insert("minecraft:stone",
                         refrain::sim::block_light_property{.emission = 0,
                                                            .dampening = 15});
            return table.serialize();
        }();
        expect(provider
                   .set_block_light_table(
                       *handle,
                       std::span<const std::uint8_t>{
                           reinterpret_cast<const std::uint8_t *>(
                               light_table.data()),
                           light_table.size()})
                   .has_value());
        expect(!provider
                    .set_block_light_table(*handle,
                                           std::span<const std::uint8_t>{})
                    .has_value());

        const auto move_ok{provider.submit_player_move(*handle, 7U, 4.5, 66.0,
                                                       4.5, 0.0F, 0.0F, 1)};
        expect(move_ok.has_value());
        if (move_ok) {
            expect(move_ok->corrected == 0);
            expect(move_ok->x == 3.5);
            expect(move_ok->y == 66.0);
        }
        const auto move_bad{provider.submit_player_move(
            *handle, 7U, 200.0, 66.0, 4.5, 0.0F, 0.0F, 1)};
        expect(move_bad.has_value());
        if (move_bad) {
            expect(move_bad->corrected != 0);
            expect(move_bad->x == 3.5);
        }

        expect(provider.add_item(*handle, 7U, "test:tool", 2).has_value());
        const auto slots{provider.player_inventory_count(*handle, 7U)};
        expect(slots.has_value() && *slots == 36U);
        const auto removed{provider.remove_item(*handle, 7U, "test:tool", 1U)};
        expect(removed.has_value() && *removed);
        const auto short_removal{
            provider.remove_item(*handle, 7U, "test:tool", 2U)};
        expect(short_removal.has_value() && !*short_removal);

        auto entry{sim::make_inventory_item()};
        entry.item = refrain::contracts::to_borrowed("test:tool");
        entry.count = 1;
        entry.damage = 5;
        entry.custom_name = refrain::contracts::to_borrowed("Excalibur");
        expect(provider.set_player_inventory_at(*handle, 7U, 0U, entry)
                   .has_value());
        auto projected{sim::make_inventory_item()};
        expect(provider.player_inventory_at(*handle, 7U, 0U, projected)
                   .has_value());
        expect(refrain::contracts::as_string_view(projected.item) ==
               "test:tool");
        expect(projected.count == 1U);
        expect(projected.damage == 5U);
        expect(refrain::contracts::as_string_view(projected.custom_name) ==
               "Excalibur");
        expect(!provider.player_inventory_at(*handle, 7U, 36U, projected)
                    .has_value());
        expect(!provider.player_inventory_count(*handle, 8U).has_value());
        expect(!provider.set_player_inventory_at(*handle, 7U, 36U, entry)
                    .has_value());

        const auto damaged{provider.damage_item(*handle, 7U, 0U, 1U)};
        expect(damaged.has_value());
        if (damaged) {
            expect(*damaged == sim::damage_result::damaged);
        }

        // The state hash is a view onto the provider's buffer, and the next
        // call may rebuild it; copy before mutating the player table.
        const auto before_leave{std::string{provider.state_hash(*handle)}};
        expect(provider.remove_player(*handle, 7U) != 0);
        expect(provider.remove_player(*handle, 7U) == 0);
        expect(provider.player_count(*handle) == 1U);
        expect(provider.player_by_connection(*handle, 7U).has_value() == false);
        const auto after_leave{std::string{provider.state_hash(*handle)}};
        expect(before_leave != after_leave);

        static_cast<void>(provider.close_world(*handle));
        std::filesystem::remove_all(directory, error);
    };

    "sim/refrain.sim.vanilla refuses a store the caller did not open"_test =
        [] {
            auto plan{load_plan()};
            expect(static_cast<bool>(plan));
            if (!plan) {
                return;
            }
            refrain::mod::host host{};
            expect(static_cast<bool>(host.load(*plan, builtin_bytes())));
            const auto info{host.services().active_provider("refrain:sim")};
            expect(info.has_value());
            if (!info || info->instance == nullptr) {
                return;
            }
            const auto *api{static_cast<const refrain::mod::provider_api *>(
                info->instance)};
            expect(api != nullptr);
            if (api == nullptr) {
                return;
            }
            const sim::provider provider{
                *static_cast<const refrain_services_sim_vtable *>(api->vtable),
                api->self};
            auto config{sim::make_sim_config()};
            config.storage = storage_service::make_storage_handle();
            config.seed = 42;
            const auto handle{provider.open_world(config)};
            expect(!handle.has_value());
            if (!handle) {
                expect(handle.error() == sim::sim_error::storage_unavailable);
            }
        };

    "sim/block light table roundtrips shapes and rejects malformed bytes"_test =
        [] {
            using table_type = refrain::sim::block_light_table;
            table_type table{};
            // More than four empty shapes must not be mistaken for an
            // implausible count, and one shape carries a concrete box.
            for (int index{0}; index < 6; ++index) {
                static_cast<void>(
                    table.append_shape(refrain::sim::block_light_shape{}));
            }
            refrain::sim::block_light_shape shaped{};
            shaped.faces[0].push_back(refrain::sim::block_light_box{
                .bounds = {0.0, 0.0, 0.0, 0.5, 0.5, 0.5}});
            const auto *shape{table.append_shape(std::move(shaped))};
            table.insert("minecraft:stone",
                         refrain::sim::block_light_property{
                             .emission = 0, .dampening = 15, .shape = shape});
            table.insert("minecraft:torch",
                         refrain::sim::block_light_property{.emission = 14,
                                                            .dampening = 0});
            const auto bytes{table.serialize()};
            expect(!bytes.empty());
            const auto parsed{table_type::deserialize(bytes)};
            expect(parsed.has_value());
            if (parsed) {
                expect(parsed->shape_count() == 7U);
                expect(parsed->size() == 2U);
                const auto *stone{parsed->find("minecraft:stone")};
                expect(stone != nullptr);
                if (stone != nullptr) {
                    expect(stone->dampening == 15);
                    expect(stone->shape != nullptr);
                    if (stone->shape != nullptr) {
                        expect(stone->shape->faces[0].size() == 1U);
                        expect(stone->shape->faces[0][0].bounds[3] == 0.5);
                    }
                }
                const auto *torch{parsed->find("minecraft:torch")};
                expect(torch != nullptr);
                if (torch != nullptr) {
                    expect(torch->emission == 14);
                    expect(torch->shape == nullptr);
                }
            }

            expect(
                !table_type::deserialize(
                     std::span<const std::byte>{bytes}.first(bytes.size() - 1))
                     .has_value());
            auto trailing{bytes};
            trailing.push_back(std::byte{0});
            expect(!table_type::deserialize(trailing).has_value());
            auto bad_magic{bytes};
            bad_magic[0] ^= std::byte{1};
            expect(!table_type::deserialize(bad_magic).has_value());
            auto bad_version{bytes};
            bad_version[4] = std::byte{99};
            expect(!table_type::deserialize(bad_version).has_value());
            auto bad_count{bytes};
            bad_count[8] = std::byte{0xFF};
            bad_count[9] = std::byte{0xFF};
            expect(!table_type::deserialize(bad_count).has_value());

            table_type single{};
            single.insert("minecraft:torch",
                          refrain::sim::block_light_property{.emission = 14,
                                                             .dampening = 0});
            const auto single_bytes{single.serialize()};
            auto bad_emission{single_bytes};
            bad_emission[bad_emission.size() - 6] = std::byte{16};
            expect(!table_type::deserialize(bad_emission).has_value());
            auto bad_dampening{single_bytes};
            bad_dampening[bad_dampening.size() - 5] = std::byte{16};
            expect(!table_type::deserialize(bad_dampening).has_value());
            auto bad_shape{single_bytes};
            bad_shape[bad_shape.size() - 4] = std::byte{0};
            bad_shape[bad_shape.size() - 3] = std::byte{0};
            bad_shape[bad_shape.size() - 2] = std::byte{0};
            bad_shape[bad_shape.size() - 1] = std::byte{0};
            expect(!table_type::deserialize(bad_shape).has_value());
            expect(!table_type::deserialize(std::span<const std::byte>{})
                        .has_value());
        };
};

} // namespace
