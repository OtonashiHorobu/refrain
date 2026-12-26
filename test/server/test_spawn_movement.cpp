// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/server_runtime.hpp>
#include <refrain/server/world_port.hpp>
#include <refrain/sim/player_physics.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/create.hpp>
#include <refrain/world/model.hpp>
#include <refrain/world/store.hpp>

#include <boost/ut.hpp>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "support/scratch_directory.hpp"

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;
using boost::ut::operators::operator/;

namespace server = refrain::server;
namespace sim = refrain::sim;
namespace storage = refrain::storage;
namespace test_support = refrain::test_support;
namespace world = refrain::world;

/// A synthetic column with stone at y=64..79, so the default persisted spawn
/// y=64 is embedded in solid blocks.
[[nodiscard]] auto stone_section_at_64() -> storage::chunk {
    storage::chunk chunk{};
    chunk.format_version = world::chunk_format_version;
    chunk.status = storage::chunk_status::full;
    chunk.y_pos = -4;
    storage::section_record section{};
    section.y = 4;
    section.kind = storage::section_kind::single_value;
    section.bits_per_entry = 0;
    section.block_count = static_cast<std::uint16_t>(world::section_volume);
    section.biome_kind = storage::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    section.palette.push_back(storage::palette_entry{
        .key = "minecraft:stone",
        .count = static_cast<std::uint16_t>(world::section_volume),
        .state = 0,
    });
    chunk.sections.push_back(std::move(section));
    return chunk;
}

/// Stone from y=0 to y=15 in the spawn chunk, with the persisted spawn
/// y=64 already in free air.
[[nodiscard]] auto flat_chunk() -> storage::chunk {
    storage::chunk chunk{};
    chunk.format_version = world::chunk_format_version;
    chunk.status = storage::chunk_status::full;
    chunk.y_pos = 0;
    storage::section_record section{};
    section.y = 0;
    section.kind = storage::section_kind::single_value;
    section.bits_per_entry = 0;
    section.block_count = static_cast<std::uint16_t>(world::section_volume);
    section.biome_kind = storage::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    section.palette.push_back(storage::palette_entry{
        .key = "minecraft:stone",
        .count = static_cast<std::uint16_t>(world::section_volume),
        .state = 0,
    });
    chunk.sections.push_back(std::move(section));
    return chunk;
}

/// Stone seabed through y=59 with water at y=60..63 in the spawn column.
[[nodiscard]] auto water_over_seabed_column() -> storage::chunk {
    storage::chunk chunk{};
    chunk.format_version = world::chunk_format_version;
    chunk.status = storage::chunk_status::full;
    chunk.y_pos = -4;
    storage::section_record section{};
    section.y = 3;
    section.block_count = static_cast<std::uint16_t>(world::section_volume);
    section.kind = storage::section_kind::palette;
    section.bits_per_entry = world::bits_for_palette(2);
    section.palette.push_back(storage::palette_entry{
        .key = "minecraft:stone",
        .count = static_cast<std::uint16_t>(world::section_volume),
        .state = 0,
    });
    section.palette.push_back(storage::palette_entry{
        .key = "minecraft:water",
        .count = static_cast<std::uint16_t>(world::section_volume),
        .state = 1,
    });
    section.biome_kind = storage::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    std::vector<std::uint32_t> indices(world::section_volume, 0);
    for (std::int32_t local_y{0}; local_y < 16; ++local_y) {
        const auto world_y{3 * 16 + local_y};
        if (world_y < 60) {
            continue;
        }
        for (std::int32_t local_z{0}; local_z < 16; ++local_z) {
            for (std::int32_t local_x{0}; local_x < 16; ++local_x) {
                indices[static_cast<std::size_t>((local_y * 16 + local_z) * 16 +
                                                 local_x)] = 1;
            }
        }
    }
    const auto packed{world::pack_palette_indices(
        indices, section.bits_per_entry, section.palette.size(), section.data)};
    expect(static_cast<bool>(packed));
    chunk.sections.push_back(std::move(section));
    return chunk;
}

struct direct_handles {
    int dummy{0};
    server::server_service_handles handles{
        .world =
            reinterpret_cast<const refrain_services_world_vtable *>(&dummy),
        .world_self = &dummy,
        .sim = reinterpret_cast<const refrain_services_sim_vtable *>(&dummy),
        .sim_self = &dummy,
        .storage =
            reinterpret_cast<const refrain_services_storage_vtable *>(&dummy),
        .storage_self = &dummy,
        .world_provider = "refrain.world.vanilla",
        .sim_provider = "refrain.sim.vanilla",
        .storage_provider = "refrain.storage.rwf",
    };
};

[[nodiscard]] auto content_root() -> std::string {
    if (const auto *value{std::getenv("REFRAIN_CONTENT_DATA_ROOT")};
        value != nullptr && std::string_view{value}.size() > 0) {
        return std::string{value};
    }
    const auto root{std::string{REFRAIN_SOURCE_DIR} +
                    "/content/vanilla/26.3/data"};
    if (!std::filesystem::is_directory(root + "/minecraft/worldgen")) {
        return {};
    }
    return root;
}

/// Assert that the block cells at the feet and head of a spawn are passable
/// and hold no fluid, and that a small move and a rotation-only report are
/// accepted by the authoritative simulation.
void expect_spawn_and_movement(server::world_port &port, sim::world &level) {
    auto *record{level.players().first()};
    expect(record != nullptr);
    if (record == nullptr) {
        return;
    }
    const auto spawn_x{static_cast<std::int32_t>(std::floor(record->x))};
    const auto spawn_y{
        static_cast<std::int32_t>(std::floor(record->y + 1.0e-4))};
    const auto spawn_z{static_cast<std::int32_t>(std::floor(record->z))};
    const auto loaded{port.chunk_load(
        sim::chunk_pos{spawn_x >= 0 ? spawn_x / 16 : (spawn_x - 15) / 16,
                       spawn_z >= 0 ? spawn_z / 16 : (spawn_z - 15) / 16})};
    expect(loaded.has_value());
    if (!loaded) {
        return;
    }
    for (const auto y : {spawn_y, spawn_y + 1}) {
        const auto state{level.block_at(
            sim::block_pos{spawn_x, static_cast<std::int16_t>(y), spawn_z})};
        expect(!level.block_solid(state));
        expect(level.block_fluid(state) == sim::world::fluid_kind::none);
    }
    const auto support{level.block_at(sim::block_pos{
        spawn_x, static_cast<std::int16_t>(spawn_y - 1), spawn_z})};
    expect(level.block_solid(support));
    expect(level.block_fluid(support) == sim::world::fluid_kind::none);
    const auto moved{level.submit_player_move(
        *record, sim::player_move_request{.x = record->x + 0.1,
                                          .y = record->y,
                                          .z = record->z,
                                          .yaw = 30.0F,
                                          .pitch = 10.0F,
                                          .on_ground = true})};
    expect(moved == sim::player_move_verdict::accepted);
    level.tick();
    const auto rotated{level.submit_player_move(
        *record, sim::player_move_request{.x = record->x,
                                          .y = record->y,
                                          .z = record->z,
                                          .yaw = -45.0F,
                                          .pitch = 12.0F,
                                          .on_ground = true})};
    expect(rotated == sim::player_move_verdict::accepted);
}

suite spawn_movement_tests = [] {
    boost::ut::tag("slow") /
        "server/spawn/seed 1005637968 selects a safe surface spawn and "
        "accepts movement"_test = [] {
        const auto content{content_root()};
        if (content.empty()) {
            std::fprintf(stderr,
                         "spawn movement: datapack snapshot missing; set "
                         "REFRAIN_CONTENT_DATA_ROOT or run "
                         "scripts/fetch-content.sh <server.jar>\n");
            return;
        }
        const test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        expect(static_cast<bool>(
            world::create_world(world_path.string(), 1005637968, "world")));
        direct_handles handles{};
        auto port{server::make_world_port(handles.handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        server::server_run_options options{};
        options.world_path = world_path.string();
        options.data_dir =
            std::string{REFRAIN_SOURCE_DIR} + "/content/vanilla/26.3";
        options.datapack_root = content;
        options.ticks = 2;
        expect(server::run_server(options, handles.handles, *port) == 0);
        auto *level{port->sim_world()};
        expect(level != nullptr);
        if (level == nullptr) {
            return;
        }
        auto *record{level->players().first()};
        expect(record != nullptr);
        if (record == nullptr) {
            return;
        }
        // The origin terrain is above y=64, so the selected spawn is above
        // the old placeholder and the player stands at the surface.
        expect(record->y > 64.0);
        expect_spawn_and_movement(*port, *level);
        const auto chosen_x{static_cast<std::int32_t>(std::floor(record->x))};
        const auto chosen_y{
            static_cast<std::int32_t>(std::floor(record->y + 1.0e-4))};
        const auto chosen_z{static_cast<std::int32_t>(std::floor(record->z))};
        port->close();

        auto store{world::world_store::open(world_path.string())};
        expect(static_cast<bool>(store));
        if (store) {
            const auto persisted{store->level()};
            expect(static_cast<bool>(persisted));
            if (persisted) {
                expect(persisted->spawn_x == chosen_x);
                expect(persisted->spawn_y == chosen_y);
                expect(persisted->spawn_z == chosen_z);
            }
        }
    };

    boost::ut::tag("slow") /
        "server/spawn/an obstructed persisted spawn relocates to a safe "
        "surface"_test = [] {
        const test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        expect(static_cast<bool>(
            world::create_world(world_path.string(), 0, "world")));
        {
            auto store{world::world_store::open(world_path.string())};
            expect(static_cast<bool>(store));
            if (!store) {
                return;
            }
            expect(static_cast<bool>(
                store->write_chunk({0, 0}, stone_section_at_64())));
            expect(static_cast<bool>(store->commit()));
        }
        direct_handles handles{};
        auto port{server::make_world_port(handles.handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        server::server_run_options options{};
        options.world_path = world_path.string();
        options.ticks = 2;
        expect(server::run_server(options, handles.handles, *port) == 0);
        auto *level{port->sim_world()};
        expect(level != nullptr);
        if (level == nullptr) {
            return;
        }
        auto *record{level->players().first()};
        expect(record != nullptr);
        if (record == nullptr) {
            return;
        }
        expect(std::abs(record->x - 0.5) < 1.0e-9);
        expect(std::abs(record->y - 80.0) < 1.0e-6) << record->y;
        expect(std::abs(record->z - 0.5) < 1.0e-9);
        expect_spawn_and_movement(*port, *level);
        port->close();

        auto store{world::world_store::open(world_path.string())};
        expect(static_cast<bool>(store));
        if (store) {
            const auto persisted{store->level()};
            expect(static_cast<bool>(persisted));
            if (persisted) {
                expect(persisted->spawn_x == 0);
                expect(persisted->spawn_y == 80);
                expect(persisted->spawn_z == 0);
            }
        }
    };

    boost::ut::tag("slow") /
        "server/spawn/a free persisted spawn is left unchanged"_test = [] {
        const test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        expect(static_cast<bool>(
            world::create_world(world_path.string(), 0, "world")));
        {
            auto store{world::world_store::open(world_path.string())};
            expect(static_cast<bool>(store));
            if (!store) {
                return;
            }
            expect(static_cast<bool>(store->write_chunk({0, 0}, flat_chunk())));
            expect(static_cast<bool>(store->commit()));
        }
        direct_handles handles{};
        auto port{server::make_world_port(handles.handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        server::server_run_options options{};
        options.world_path = world_path.string();
        options.ticks = 1;
        expect(server::run_server(options, handles.handles, *port) == 0);
        auto *level{port->sim_world()};
        expect(level != nullptr);
        if (level == nullptr) {
            return;
        }
        auto *record{level->players().first()};
        expect(record != nullptr);
        if (record == nullptr) {
            return;
        }
        expect(std::abs(record->x - 0.5) < 1.0e-9);
        // The persisted spawn stays y=64; the console player is simulated
        // and starts falling under gravity on the first tick.
        expect(record->y <= 64.0 && record->y > 63.5) << record->y;
        expect(std::abs(record->z - 0.5) < 1.0e-9);
        port->close();
        auto store{world::world_store::open(world_path.string())};
        expect(static_cast<bool>(store));
        if (store) {
            const auto persisted{store->level()};
            expect(static_cast<bool>(persisted));
            if (persisted) {
                expect(persisted->spawn_y == 64);
            }
        }
    };

    boost::ut::tag("slow") /
        "server/spawn/a missing spawn chunk is generated before spawn "
        "verification"_test = [] {
        const auto content{content_root()};
        if (content.empty()) {
            std::fprintf(stderr,
                         "spawn movement: datapack snapshot missing; set "
                         "REFRAIN_CONTENT_DATA_ROOT or run "
                         "scripts/fetch-content.sh <server.jar>\n");
            return;
        }
        const test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        expect(static_cast<bool>(
            world::create_world(world_path.string(), 1005637968, "world")));
        {
            auto store{world::world_store::open(world_path.string())};
            expect(static_cast<bool>(store));
            if (!store) {
                return;
            }
            // Only a distant column exists; the spawn chunk is absent and the
            // persisted placeholder is embedded in the origin terrain once
            // generated.
            expect(static_cast<bool>(
                store->write_chunk({2, 0}, stone_section_at_64())));
            expect(static_cast<bool>(store->commit()));
            expect(!store->contains({0, 0}));
        }
        direct_handles handles{};
        auto port{server::make_world_port(handles.handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        server::server_run_options options{};
        options.world_path = world_path.string();
        options.data_dir =
            std::string{REFRAIN_SOURCE_DIR} + "/content/vanilla/26.3";
        options.datapack_root = content;
        options.ticks = 2;
        expect(server::run_server(options, handles.handles, *port) == 0);
        auto *level{port->sim_world()};
        expect(level != nullptr);
        if (level == nullptr) {
            return;
        }
        auto *record{level->players().first()};
        expect(record != nullptr);
        if (record == nullptr) {
            return;
        }
        expect(record->y > 64.0) << record->y;
        expect_spawn_and_movement(*port, *level);
        const auto chosen_x{static_cast<std::int32_t>(std::floor(record->x))};
        const auto chosen_y{
            static_cast<std::int32_t>(std::floor(record->y + 1.0e-4))};
        const auto chosen_z{static_cast<std::int32_t>(std::floor(record->z))};
        port->close();

        auto store{world::world_store::open(world_path.string())};
        expect(static_cast<bool>(store));
        if (store) {
            expect(store->contains({0, 0}));
            const auto persisted{store->level()};
            expect(static_cast<bool>(persisted));
            if (persisted) {
                expect(persisted->spawn_x == chosen_x);
                expect(persisted->spawn_y == chosen_y);
                expect(persisted->spawn_z == chosen_z);
            }
        }
    };

    "server/spawn/an obstructed spawn with no supported surface fails "
    "clearly"_test = [] {
        const test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        expect(static_cast<bool>(
            world::create_world(world_path.string(), 0, "world")));
        {
            auto store{world::world_store::open(world_path.string())};
            expect(static_cast<bool>(store));
            if (!store) {
                return;
            }
            expect(static_cast<bool>(
                store->write_chunk({0, 0}, water_over_seabed_column())));
            expect(static_cast<bool>(store->write_spawn(0, 55, 0)));
            expect(static_cast<bool>(store->commit()));
        }
        direct_handles handles{};
        auto port{server::make_world_port(handles.handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        server::server_run_options options{};
        options.world_path = world_path.string();
        options.ticks = 1;
        expect(server::run_server(options, handles.handles, *port) == 1);
        port->close();
    };

    boost::ut::tag("slow") /
        "server/spawn/a fresh unsupported all-water world fails closed on "
        "every open"_test = [] {
        const auto content{content_root()};
        if (content.empty()) {
            std::fprintf(stderr,
                         "spawn movement: datapack snapshot missing; set "
                         "REFRAIN_CONTENT_DATA_ROOT or run "
                         "scripts/fetch-content.sh <server.jar>\n");
            return;
        }
        const test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        // This seed's origin search square is all ocean with no supported
        // land surface.
        expect(static_cast<bool>(world::create_world(
            world_path.string(), 6574897839399958644LL, "world")));
        const auto open_once = [&world_path, &content]() {
            direct_handles handles{};
            auto port{server::make_world_port(handles.handles)};
            expect(port != nullptr);
            if (!port) {
                return 1;
            }
            server::server_run_options options{};
            options.world_path = world_path.string();
            options.data_dir =
                std::string{REFRAIN_SOURCE_DIR} + "/content/vanilla/26.3";
            options.datapack_root = content;
            options.ticks = 1;
            const auto code{
                server::run_server(options, handles.handles, *port)};
            port->close();
            return code;
        };
        expect(open_once() != 0);
        {
            auto store{world::world_store::open(world_path.string())};
            expect(static_cast<bool>(store));
            if (store) {
                expect(store->contains({0, 0}));
                const auto pending{store->spawn_resolution_pending()};
                expect(pending.has_value());
                if (pending) {
                    expect(*pending);
                }
                const auto level{store->level()};
                expect(static_cast<bool>(level));
                if (level) {
                    expect(level->spawn_x == 0);
                    expect(level->spawn_y == 64);
                    expect(level->spawn_z == 0);
                }
            }
        }
        expect(open_once() != 0);
        {
            auto store{world::world_store::open(world_path.string())};
            expect(static_cast<bool>(store));
            if (store) {
                const auto pending{store->spawn_resolution_pending()};
                expect(pending.has_value());
                if (pending) {
                    expect(*pending);
                }
                const auto level{store->level()};
                expect(static_cast<bool>(level));
                if (level) {
                    expect(level->spawn_y == 64);
                }
            }
        }
    };
};

} // namespace
