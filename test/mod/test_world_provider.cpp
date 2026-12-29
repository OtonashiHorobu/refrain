// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/builtin/image.hpp>
#include <refrain/contracts/services/sim.hpp>
#include <refrain/contracts/services/storage.hpp>
#include <refrain/contracts/services/world.hpp>
#include <refrain/mod/discovery.hpp>
#include <refrain/mod/gamepack.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/sim/light.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/create.hpp>
#include <refrain/world/model.hpp>
#include <refrain/world/store.hpp>

#include <boost/ut.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <system_error>

namespace {
using namespace boost::ut;

namespace mod = refrain::mod;

namespace storage_service = refrain::services::storage;
namespace world_service = refrain::services::world;
namespace sim_service = refrain::services::sim;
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

[[nodiscard]] auto make_store(const std::filesystem::path &path)
    -> refrain::result<world::world_store> {
    if (auto created{world::create_world(path.string(), 0, "world")};
        !created) {
        return std::unexpected{std::move(created.error())};
    }
    auto store{world::world_store::open(path.string())};
    if (!store) {
        return std::unexpected{std::move(store.error())};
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
    auto written{store->write_chunk({0, 0}, chunk)};
    if (!written) {
        return std::unexpected{std::move(written.error())};
    }
    auto committed{store->commit()};
    if (!committed) {
        return std::unexpected{std::move(committed.error())};
    }
    return store;
}

[[nodiscard]] auto open_level(const refrain::mod::host &host,
                              const std::string &path)
    -> std::optional<storage_service::storage_handle> {
    const auto info{host.services().active_provider("refrain:storage")};
    if (!info || info->instance == nullptr) {
        return std::nullopt;
    }
    const auto *api{
        static_cast<const refrain::mod::provider_api *>(info->instance)};
    if (api == nullptr || api->vtable == nullptr) {
        return std::nullopt;
    }
    const storage_service::provider storage{
        *static_cast<const refrain_services_storage_vtable *>(api->vtable),
        api->self};
    auto config{storage_service::make_world_open_config()};
    config.world_path = refrain_str{
        .data = reinterpret_cast<const std::uint8_t *>(path.data()),
        .len = path.size(),
    };
    config.gamepack_id = refrain_str{};
    config.flags = 0;
    auto opened{storage.open_world(config)};
    if (!opened) {
        return std::nullopt;
    }
    return *opened;
}

[[nodiscard]] auto close_level(const refrain::mod::host &host,
                               refrain_core_handle_storage_world handle)
    -> bool {
    const auto info{host.services().active_provider("refrain:storage")};
    if (!info || info->instance == nullptr) {
        return false;
    }
    const auto *api{
        static_cast<const refrain::mod::provider_api *>(info->instance)};
    if (api == nullptr || api->vtable == nullptr) {
        return false;
    }
    const storage_service::provider storage{
        *static_cast<const refrain_services_storage_vtable *>(api->vtable),
        api->self};
    return storage.close_world(refrain::core::storage_world{handle})
        .has_value();
}

[[maybe_unused]] const suite tests = [] {
    "world/refrain.world.vanilla serves chunks and block changes"_test = [] {
        auto plan{load_plan()};
        expect(static_cast<bool>(plan));
        if (!plan) {
            return;
        }
        refrain::mod::host host{};
        expect(static_cast<bool>(host.load(*plan, builtin_bytes())));
        const auto info{host.services().active_provider("refrain:world")};
        expect(info.has_value());
        if (!info) {
            return;
        }
        expect(info->id == "refrain.world.vanilla");
        const auto *api{
            static_cast<const refrain::mod::provider_api *>(info->instance)};
        expect(api != nullptr);
        if (api == nullptr) {
            return;
        }
        const world_service::provider provider{
            *static_cast<const refrain_services_world_vtable *>(api->vtable),
            api->self};

        const auto stamp{
            std::chrono::steady_clock::now().time_since_epoch().count()};
        const auto directory{
            std::filesystem::temp_directory_path() /
            ("refrain-world-provider-" + std::to_string(stamp))};
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        const auto world_path{directory / "world"};
        {
            auto created{make_store(world_path)};
            expect(created.has_value());
            if (!created) {
                std::filesystem::remove_all(directory, error);
                return;
            }
        }

        const std::string path{world_path.string()};
        auto store{open_level(host, path)};
        expect(store.has_value());
        if (!store) {
            std::filesystem::remove_all(directory, error);
            return;
        }
        // The handle names the open store and the provider that owns it; the
        // store object itself comes from that provider's `resolve_store`, so
        // the binding between handle and object is the contract's, not an
        // out-of-band registry's.
        expect(store->owner.vtable != nullptr);
        expect(store->owner.self != nullptr);
        expect(store->owner.abi_major == REFRAIN_SERVICES_STORAGE_ABI_MAJOR);
        const storage_service::provider storage{
            *static_cast<const refrain_services_storage_vtable *>(
                store->owner.vtable),
            store->owner.self};
        const auto borrowed{storage.resolve_store(*store)};
        expect(borrowed.has_value());
        if (borrowed) {
            expect(borrowed->store != nullptr);
            expect(borrowed->layout == 1U);
        }

        // The runtime opens the simulation provider first and hands the world
        // provider the aggregate the sim provider owns; opening a second world
        // over the same store is a contract refusal, not a silent fallback, so
        // the test follows the same order as the runtime.
        const auto sim_info{host.services().active_provider("refrain:sim")};
        expect(sim_info.has_value());
        if (!sim_info || sim_info->instance == nullptr) {
            std::filesystem::remove_all(directory, error);
            return;
        }
        const auto *sim_api{static_cast<const refrain::mod::provider_api *>(
            sim_info->instance)};
        expect(sim_api != nullptr);
        if (sim_api == nullptr || sim_api->vtable == nullptr) {
            std::filesystem::remove_all(directory, error);
            return;
        }
        const sim_service::provider sim{
            *static_cast<const refrain_services_sim_vtable *>(sim_api->vtable),
            sim_api->self};
        auto sim_config{sim_service::make_sim_config()};
        sim_config.storage = *store;
        sim_config.seed = 7;
        const auto sim_world{sim.open_world(sim_config)};
        expect(sim_world.has_value());
        if (!sim_world) {
            std::filesystem::remove_all(directory, error);
            return;
        }
        const auto aggregate{sim.acquire_aggregate(*sim_world)};
        expect(aggregate.has_value());
        if (!aggregate) {
            std::filesystem::remove_all(directory, error);
            return;
        }

        auto config{world_service::make_world_config()};
        config.storage = *store;
        config.seed = 7;
        config.aggregate = *aggregate;
        expect(provider.open_world(config).has_value());

        refrain::core::chunk_pos pos{};
        refrain::contracts::init_struct(pos);
        expect(!provider.is_chunk_loaded(pos));
        const auto view_result{provider.chunk_at(pos)};
        expect(view_result.has_value());
        expect(provider.is_chunk_loaded(pos));
        if (view_result) {
            expect(view_result->section_count == 1U);
            expect(view_result->sections.len == 1U);
        }

        refrain::core::block_pos block{};
        refrain::contracts::init_struct(block);
        block.x = 0;
        block.y = 2;
        block.z = 3;
        expect(provider.block_at(block) != 0U);

        refrain::core::block_change change{};
        refrain::contracts::init_struct(change);
        change.pos = block;
        change.old_state = provider.block_at(block);
        change.new_state = 0;
        const refrain::core::block_change changes[]{change};
        const auto applied{provider.apply_block_changes(changes)};
        expect(applied.has_value());
        if (applied) {
            expect(*applied == 1U);
        }
        expect(provider.block_at(block) == 0U);
        expect(provider.world_tick() == 0);

        expect(provider.loaded_chunks() == 1U);
        expect(provider.column_loaded(pos));
        expect(provider.chunk_stored(pos));
        refrain::core::chunk_pos other{};
        refrain::contracts::init_struct(other);
        other.x = 4;
        other.z = 4;
        expect(!provider.column_loaded(other));
        expect(!provider.chunk_stored(other));

        expect(provider.add_ticket(pos, world_service::ticket_kind::player)
                   .has_value());
        expect(provider.ticket_count(pos) == 1U);
        expect(provider.remove_ticket(pos).has_value());
        expect(!provider.remove_ticket(pos).has_value());
        expect(provider.hold_ticket(other, world_service::ticket_kind::spawn)
                   .has_value());
        expect(provider.ticket_count(other) == 1U);
        expect(provider.resident_count() == 1U);
        refrain::core::chunk_pos resident{};
        expect(provider.resident_at(0, resident).has_value());
        expect(resident.x == pos.x && resident.z == pos.z);
        expect(!provider.resident_at(1, resident).has_value());
        expect(provider.unticketed_count() == 1U);
        world_service::resident_column unticketed{
            world_service::make_resident_column()};
        expect(provider.unticketed_at(0, unticketed).has_value());
        expect(unticketed.pos.x == pos.x && unticketed.pos.z == pos.z);
        expect(unticketed.dirty != 0);
        expect(provider.remove_ticket(other).has_value());

        // Snapshot lifecycle: the dirty edited column crosses the contract
        // with a payload and the ack clears its dirty flag for that revision.
        auto pending{provider.snapshot_pending()};
        expect(pending.has_value());
        if (pending) {
            expect(pending->entries.len == 1U);
            if (pending->entries.len == 1U) {
                const auto &entry{pending->entries.data[0]};
                expect(entry.pos.x == pos.x && entry.pos.z == pos.z);
                expect(entry.payload.len > 0U);
                auto ack{world_service::make_snapshot_ack()};
                ack.pos = entry.pos;
                ack.revision = entry.revision;
                const std::array<world_service::snapshot_ack, 1> acks{ack};
                provider.mark_clean(acks);
            }
        }
        const auto clean{provider.snapshot_pending()};
        expect(clean.has_value());
        if (clean) {
            expect(clean->entries.len == 0U);
        }

        // Lightweight revision and deferred writer encoding: the capture
        // returns only descriptors, and the payload is encoded on demand.
        refrain::core::block_change second_change{};
        second_change.pos.struct_size = REFRAIN_CORE_BLOCK_POS_SIZE;
        second_change.pos.x = 0;
        second_change.pos.y = 3;
        second_change.pos.z = 0;
        second_change.old_state = provider.block_at(second_change.pos);
        second_change.new_state = 0;
        const refrain::core::block_change second_changes[]{second_change};
        expect(provider.apply_block_changes(second_changes).has_value());
        const auto revision{provider.chunk_revision(pos)};
        expect(revision.has_value() && *revision > 0U);
        auto captured{provider.snapshot_capture()};
        expect(captured.has_value());
        if (captured) {
            expect(captured->entries.len == 1U);
            if (captured->entries.len == 1U) {
                const auto descriptor{captured->entries.data[0]};
                expect(descriptor.token != 0U);
                const auto encoded{provider.snapshot_encode(descriptor.token)};
                expect(encoded.has_value());
                if (encoded) {
                    expect(encoded->payload.len > 0U);
                }
                expect(!provider.snapshot_encode(descriptor.token).has_value());
                auto ack{world_service::make_snapshot_ack()};
                ack.pos = descriptor.pos;
                ack.revision = descriptor.revision;
                const std::array<world_service::snapshot_ack, 1> acks{ack};
                provider.mark_clean(acks);
            }
        }
        second_change.pos.y = 4;
        second_change.old_state = provider.block_at(second_change.pos);
        const refrain::core::block_change released_changes[]{second_change};
        expect(provider.apply_block_changes(released_changes).has_value());
        auto scratch{provider.snapshot_capture()};
        expect(scratch.has_value());
        if (scratch && scratch->entries.len == 1U) {
            const auto descriptor{scratch->entries.data[0]};
            provider.snapshot_release(descriptor.token);
            expect(!provider.snapshot_encode(descriptor.token).has_value());
            auto ack{world_service::make_snapshot_ack()};
            ack.pos = descriptor.pos;
            ack.revision = descriptor.revision;
            const std::array<world_service::snapshot_ack, 1> acks{ack};
            provider.mark_clean(acks);
        }
        expect(provider.store_clock_state().has_value());

        // Clock and weather projection and command mutations.
        const auto initial_clock{provider.clock_state()};
        expect(initial_clock.has_value());
        if (initial_clock) {
            expect(initial_clock->struct_size ==
                   REFRAIN_SERVICES_WORLD_CLOCK_STATE_SIZE);
            expect(initial_clock->game_time == 0);
            expect(initial_clock->total_ticks == 0);
            expect(initial_clock->paused == 0);
            expect(initial_clock->raining == 0);
            expect(initial_clock->thundering == 0);
        }
        expect(provider.set_clock_ticks(500).has_value());
        expect(provider.add_clock_ticks(25).has_value());
        expect(provider.set_clock_paused(true).has_value());
        expect(provider.set_weather(true, true, 0, 400, 200).has_value());
        const auto changed_clock{provider.clock_state()};
        expect(changed_clock.has_value());
        if (changed_clock) {
            expect(changed_clock->total_ticks == 525);
            expect(changed_clock->partial_tick == 0.0F);
            expect(changed_clock->paused != 0);
            expect(changed_clock->raining != 0);
            expect(changed_clock->thundering != 0);
            expect(changed_clock->rain_time == 400);
            expect(changed_clock->thunder_time == 200);
            expect(changed_clock->clear_weather_time == 0);
        }
        expect(provider.set_weather(false, false, 1200, 0, 0).has_value());
        const auto cleared_clock{provider.clock_state()};
        expect(cleared_clock.has_value());
        if (cleared_clock) {
            expect(cleared_clock->raining == 0);
            expect(cleared_clock->thundering == 0);
            expect(cleared_clock->clear_weather_time == 1200);
        }
        expect(provider.store_clock_state().has_value());

        // Payload encode/decode: one loaded column's payload can be adopted
        // at another position and the duplicate adoption is refused.
        auto payload{provider.chunk_payload(pos)};
        expect(payload.has_value());
        if (payload) {
            expect(payload->payload.len > 0U);
            refrain::core::chunk_pos one{};
            refrain::contracts::init_struct(one);
            one.x = 1;
            one.z = 0;
            const auto bytes{refrain::contracts::as_bytes(payload->payload)};
            expect(provider
                       .chunk_insert(one,
                                     std::span<const std::uint8_t>{
                                         reinterpret_cast<const std::uint8_t *>(
                                             bytes.data()),
                                         bytes.size()})
                       .has_value());
            expect(provider.is_chunk_loaded(one));
            expect(provider.loaded_chunks() == 2U);
            const auto duplicate{provider.chunk_insert(
                one, std::span<const std::uint8_t>{
                         reinterpret_cast<const std::uint8_t *>(bytes.data()),
                         bytes.size()})};
            expect(!duplicate.has_value());
            if (!duplicate) {
                expect(duplicate.error() ==
                       world_service::world_error::already_exists);
            }
            std::array<refrain::core::chunk_pos, 2> unload_positions{pos, one};
            expect(provider.unload_chunks(unload_positions, true).has_value());
            expect(provider.loaded_chunks() == 0U);
            expect(!provider.column_loaded(pos));
        }

        const auto before_states{provider.block_state_count()};
        const auto interned{provider.intern_block("test:first_party_block")};
        expect(interned.has_value());
        if (interned) {
            expect(provider.block_key(*interned) == "test:first_party_block");
            expect(provider.block_state_count() == before_states + 1U);
        }

        auto gameplay{provider.read_gameplay()};
        expect(gameplay.has_value());
        if (gameplay) {
            gameplay->game_mode = 1;
            gameplay->hardcore = 1;
            gameplay->difficulty = 3;
            gameplay->difficulty_locked = 1;
            expect(provider.write_gameplay(*gameplay).has_value());
            const auto read_back{provider.read_gameplay()};
            expect(read_back.has_value());
            if (read_back) {
                expect(read_back->game_mode == 1);
                expect(read_back->hardcore == 1);
                expect(read_back->difficulty == 3);
                expect(read_back->difficulty_locked == 1);
            }
        }

        const auto not_pending{provider.spawn_resolution_pending()};
        expect(not_pending.has_value());
        if (not_pending) {
            expect(!*not_pending);
        }
        expect(provider.set_spawn_resolution_pending(true).has_value());
        const auto marked{provider.spawn_resolution_pending()};
        expect(marked.has_value());
        if (marked) {
            expect(*marked);
        }
        expect(provider.write_resolved_spawn(2, 70, 3).has_value());
        const auto resolved{provider.spawn_resolution_pending()};
        expect(resolved.has_value());
        if (resolved) {
            expect(!*resolved);
        }
        refrain::core::block_pos free_pos{};
        refrain::contracts::init_struct(free_pos);
        free_pos.y = 16;
        const auto spawn_check{provider.stored_spawn_free(free_pos)};
        expect(spawn_check.has_value());
        if (spawn_check) {
            expect(spawn_check->stored == 1);
            expect(spawn_check->free == 1);
        }
        const auto surface{provider.locate_surface_spawn(pos, 0)};
        expect(surface.has_value());
        if (surface) {
            expect(surface->found == 1);
        }

        expect(provider.compact_stores().has_value());
        expect(provider.compact_regions(1024, 10).has_value());
        auto rule{world_service::make_item_rule()};
        rule.name = refrain::contracts::to_borrowed(
            std::string_view{"test:provider_rule"});
        rule.max_stack_size = 16;
        rule.max_damage = 12;
        const std::array<world_service::item_rule, 1> rules{rule};
        expect(provider.set_item_table(rules).has_value());
        refrain::sim::block_light_table light{};
        light.insert("minecraft:stone", refrain::sim::block_light_property{
                                            .emission = 0, .dampening = 15});
        const auto light_bytes{light.serialize()};
        expect(
            provider
                .set_block_light_table(std::span<const std::uint8_t>{
                    reinterpret_cast<const std::uint8_t *>(light_bytes.data()),
                    light_bytes.size()})
                .has_value());
        provider.seed(98765);

        expect(provider.close_world().has_value());
        expect(!provider.is_chunk_loaded(pos));
        expect(sim.close_world(*sim_world).has_value());
        expect(close_level(host, store->world));
        std::filesystem::remove_all(directory, error);
    };

    "world/refrain.world.vanilla refuses a store the caller did not open"_test =
        [] {
            auto plan{load_plan()};
            expect(static_cast<bool>(plan));
            if (!plan) {
                return;
            }
            refrain::mod::host host{};
            expect(static_cast<bool>(host.load(*plan, builtin_bytes())));
            const auto info{host.services().active_provider("refrain:world")};
            expect(info.has_value());
            if (!info) {
                return;
            }
            const auto *api{static_cast<const refrain::mod::provider_api *>(
                info->instance)};
            expect(api != nullptr);
            if (api == nullptr) {
                return;
            }
            const world_service::provider provider{
                *static_cast<const refrain_services_world_vtable *>(
                    api->vtable),
                api->self};
            auto config{world_service::make_world_config()};
            config.storage = storage_service::make_storage_handle();
            config.seed = 7;
            const auto opened{provider.open_world(config)};
            expect(!opened.has_value());
            if (!opened) {
                expect(opened.error() ==
                       world_service::world_error::storage_unavailable);
            }
        };
};

} // namespace
