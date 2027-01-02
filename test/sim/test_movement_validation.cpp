// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/sim/player_physics.hpp>
#include <refrain/sim/world.hpp>

#include "support/scratch_directory.hpp"

#include <boost/ut.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

namespace {
using namespace boost::ut;

namespace sim = refrain::sim;
namespace storage = refrain::storage;
namespace test_support = refrain::test_support;
namespace world_ns = refrain::world;

/// Section zero is uniform stone, so the floor every fixture player stands on
/// has its top at y=16.
[[nodiscard]] auto make_chunk() -> storage::chunk {
    storage::chunk chunk{};
    chunk.format_version = world_ns::chunk_format_version;
    chunk.status = storage::chunk_status::full;
    chunk.y_pos = 0;
    storage::section_record section{};
    section.y = 0;
    section.kind = storage::section_kind::single_value;
    section.bits_per_entry = 0;
    section.block_count = static_cast<std::uint16_t>(world_ns::section_volume);
    section.biome_kind = storage::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    section.palette.push_back(storage::palette_entry{
        .key = "minecraft:stone",
        .count = static_cast<std::uint16_t>(world_ns::section_volume),
        .state = 0,
    });
    chunk.sections.push_back(std::move(section));
    return chunk;
}

[[nodiscard]] auto make_world(const std::filesystem::path &directory)
    -> std::optional<sim::world> {
    auto store{world_ns::world_store::create(directory.string())};
    if (!store) {
        return std::nullopt;
    }
    for (const auto x : {-1, 0, 1}) {
        if (!store->write_chunk({x, 0}, make_chunk())) {
            return std::nullopt;
        }
    }
    if (!store->commit()) {
        return std::nullopt;
    }
    store = {};
    auto opened{sim::world::open(directory.string())};
    if (!opened) {
        return std::nullopt;
    }
    for (const auto x : {-1, 0, 1}) {
        if (!opened->ensure_chunk({x, 0})) {
            return std::nullopt;
        }
    }
    return std::optional<sim::world>{std::move(*opened)};
}

[[nodiscard]] auto add_player(sim::world &level, double x = 0.5,
                              double y = 16.0, double z = 0.5)
    -> sim::player_state * {
    const auto added{level.add_player(sim::player_table::registration{
        .connection = sim::synthetic_connection,
        .name = "@validation-test",
        .world = std::string{"overworld"},
        .x = x,
        .y = y,
        .z = z,
        .game_mode = sim::game_mode_survival,
    })};
    return added ? level.player(*added) : nullptr;
}

[[nodiscard]] auto request(double x, double y = 16.0, double z = 0.5)
    -> sim::player_move_request {
    return sim::player_move_request{
        .x = x, .y = y, .z = z, .yaw = 0.0F, .pitch = 0.0F, .on_ground = true};
}

void wall(sim::world &level, sim::block_state_id stone, std::int32_t x,
          std::int32_t z = 0) {
    for (std::int16_t y{16}; y <= 18; ++y) {
        expect(level.set_block({x, y, z}, stone).has_value());
    }
}

auto with_world(auto &&body) {
    const test_support::scratch_directory directory{};
    auto level{make_world(directory.path())};
    expect(level.has_value()) << "world fixture failed";
    if (level) {
        body(*level);
    }
}

} // namespace

suite movement_validation_tests = [] {
    "sim/player/movement rejects a one-report move through a thin wall"_test =
        [] {
            with_world([](sim::world &level) {
                const auto stone{*level.registry().find("minecraft:stone")};
                wall(level, stone, 1);
                auto *player{add_player(level)};
                expect(player != nullptr);
                if (player == nullptr) {
                    return;
                }
                level.tick();
                // The whole 3-block move is inside the per-report speed
                // envelope and ends in air beyond the one-block wall. Only a
                // swept segment can see the wall between the two endpoints.
                const auto verdict{level.submit_player_move(
                    *player,
                    request(0.5 + sim::player_max_horizontal_per_tick))};
                expect(verdict == sim::player_move_verdict::corrected);
                expect(!player->has_move_request);
                expect(std::abs(player->x - 0.5) < 1.0e-9) << player->x;
            });
        };

    "sim/player/movement rejects chained reports through a thin wall"_test =
        [] {
            with_world([](sim::world &level) {
                const auto stone{*level.registry().find("minecraft:stone")};
                wall(level, stone, 1);
                auto *player{add_player(level)};
                expect(player != nullptr);
                if (player == nullptr) {
                    return;
                }
                level.tick();
                expect(level.submit_player_move(*player, request(0.7)) ==
                       sim::player_move_verdict::accepted);
                const auto verdict{
                    level.submit_player_move(*player, request(3.5))};
                expect(verdict == sim::player_move_verdict::corrected);
                expect(player->has_move_request);
                expect(std::abs(player->move_x - 0.7) < 1.0e-9)
                    << player->move_x;
                expect(std::abs(player->x - 0.5) < 1.0e-9) << player->x;
                level.tick();
                expect(std::abs(player->x - 0.7) < 1.0e-9) << player->x;
            });
        };

    "sim/player/movement sweeps walls across a positive block and chunk boundary"_test =
        [] {
            with_world([](sim::world &level) {
                const auto stone{*level.registry().find("minecraft:stone")};
                wall(level, stone, 16);
                expect(level.ensure_chunk({1, 0}).has_value());
                auto *player{add_player(level, 14.5, 16.0, 0.5)};
                expect(player != nullptr);
                if (player == nullptr) {
                    return;
                }
                level.tick();
                const auto verdict{
                    level.submit_player_move(*player, request(17.5))};
                expect(verdict == sim::player_move_verdict::corrected);
                expect(std::abs(player->x - 14.5) < 1.0e-9) << player->x;
            });
            with_world([](sim::world &level) {
                expect(level.ensure_chunk({1, 0}).has_value());
                auto *player{add_player(level, 14.5, 16.0, 0.5)};
                expect(player != nullptr);
                if (player == nullptr) {
                    return;
                }
                level.tick();
                // Without the wall the same 3-block crossing is reachable.
                expect(level.submit_player_move(*player, request(17.5)) ==
                       sim::player_move_verdict::accepted);
                level.tick();
                expect(std::abs(player->x - 17.5) < 1.0e-9) << player->x;
            });
        };

    "sim/player/movement sweeps walls across a negative block and chunk boundary"_test =
        [] {
            with_world([](sim::world &level) {
                const auto stone{*level.registry().find("minecraft:stone")};
                wall(level, stone, -1);
                expect(level.ensure_chunk({-1, 0}).has_value());
                auto *player{add_player(level)};
                expect(player != nullptr);
                if (player == nullptr) {
                    return;
                }
                level.tick();
                const auto verdict{
                    level.submit_player_move(*player, request(-2.5))};
                expect(verdict == sim::player_move_verdict::corrected);
                expect(std::abs(player->x - 0.5) < 1.0e-9) << player->x;
            });
            with_world([](sim::world &level) {
                expect(level.ensure_chunk({-1, 0}).has_value());
                auto *player{add_player(level)};
                expect(player != nullptr);
                if (player == nullptr) {
                    return;
                }
                level.tick();
                expect(level.submit_player_move(*player, request(-2.5)) ==
                       sim::player_move_verdict::accepted);
                level.tick();
                expect(std::abs(player->x + 2.5) < 1.0e-9) << player->x;
            });
        };

    "sim/player/movement follows the reference order on diagonal approaches"_test =
        [] {
            with_world([](sim::world &level) {
                const auto stone{*level.registry().find("minecraft:stone")};
                wall(level, stone, 1);
                auto *player{add_player(level)};
                expect(player != nullptr);
                if (player == nullptr) {
                    return;
                }
                level.tick();
                // Moving mainly along Z clears the wall's z row first, then
                // the smaller X component crosses past it at z=2.5.
                expect(level.submit_player_move(*player,
                                                request(2.0, 16.0, 2.5)) ==
                       sim::player_move_verdict::accepted);
                level.tick();
                expect(std::abs(player->x - 2.0) < 1.0e-9) << player->x;
                expect(std::abs(player->z - 2.5) < 1.0e-9) << player->z;
            });
            with_world([](sim::world &level) {
                const auto stone{*level.registry().find("minecraft:stone")};
                // A tall wall spanning the whole diagonal z range rules out
                // stepping around its corner.
                for (std::int16_t y{16}; y <= 19; ++y) {
                    for (std::int32_t z{0}; z <= 3; ++z) {
                        expect(level.set_block({1, y, z}, stone).has_value());
                    }
                }
                auto *player{add_player(level)};
                expect(player != nullptr);
                if (player == nullptr) {
                    return;
                }
                level.tick();
                // With X dominant, the X sweep hits the wall before Z can
                // carry the body around it.
                expect(level.submit_player_move(*player,
                                                request(2.5, 16.0, 2.0)) ==
                       sim::player_move_verdict::corrected);
                expect(std::abs(player->x - 0.5) < 1.0e-9) << player->x;
                // Stopping flush along the wall stays collision-free.
                expect(level.submit_player_move(*player,
                                                request(0.7, 16.0, 2.0)) ==
                       sim::player_move_verdict::accepted);
            });
        };

    "sim/player/movement accepts a step-up onto a partial shape but not a full wall"_test =
        [] {
            with_world([](sim::world &level) {
                const auto slab{level.registry().intern(
                    "minecraft:oak_slab[type=bottom,waterlogged=false]")};
                expect(level.set_block({1, 16, 0}, slab).has_value());
                const auto stone{*level.registry().find("minecraft:stone")};
                wall(level, stone, 2);
                auto *player{add_player(level)};
                expect(player != nullptr);
                if (player == nullptr) {
                    return;
                }
                level.tick();
                expect(level.submit_player_move(*player, request(1.2, 16.5)) ==
                       sim::player_move_verdict::accepted);
                level.tick();
                expect(std::abs(player->x - 1.2) < 1.0e-9) << player->x;
                expect(std::abs(player->y - 16.5) < 1.0e-9) << player->y;
                // Ending inside the slab is still a penetration.
                expect(level.submit_player_move(*player, request(1.2, 16.0)) ==
                       sim::player_move_verdict::corrected);
                // A raised path cannot pass through the full block at x=2.
                expect(level.submit_player_move(*player, request(2.5, 16.6)) ==
                       sim::player_move_verdict::corrected);
                expect(std::abs(player->x - 1.2) < 1.0e-9) << player->x;
            });
        };

    "sim/player/movement bounds total displacement across reports in one tick"_test =
        [] {
            with_world([](sim::world &level) {
                auto *player{add_player(level)};
                expect(player != nullptr);
                if (player == nullptr) {
                    return;
                }
                level.tick();
                expect(level.submit_player_move(*player, request(2.5)) ==
                       sim::player_move_verdict::accepted);
                // The second report is within the per-report envelope relative
                // to the first anchor, but compounding it would move the body
                // 4 blocks from the authoritative position in one tick.
                expect(level.submit_player_move(*player, request(4.5)) ==
                       sim::player_move_verdict::corrected);
                expect(std::abs(player->x - 0.5) < 1.0e-9) << player->x;
                expect(std::abs(player->move_x - 2.5) < 1.0e-9)
                    << player->move_x;
                level.tick();
                expect(std::abs(player->x - 2.5) < 1.0e-9) << player->x;
                expect(level.submit_player_move(*player, request(4.5)) ==
                       sim::player_move_verdict::accepted);
                level.tick();
                expect(std::abs(player->x - 4.5) < 1.0e-9) << player->x;
            });
            with_world([](sim::world &level) {
                auto *player{add_player(level)};
                expect(player != nullptr);
                if (player == nullptr) {
                    return;
                }
                level.tick();
                for (const double target : {1.5, 2.5, 3.5}) {
                    expect(level.submit_player_move(*player, request(target)) ==
                           sim::player_move_verdict::accepted)
                        << target;
                }
                expect(level.submit_player_move(*player, request(4.5)) ==
                       sim::player_move_verdict::corrected);
                expect(std::abs(player->x - 0.5) < 1.0e-9) << player->x;
                expect(std::abs(player->move_x - 3.5) < 1.0e-9)
                    << player->move_x;
            });
        };
};
