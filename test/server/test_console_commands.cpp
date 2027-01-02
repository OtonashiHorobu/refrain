// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/console_commands.hpp>

#include <refrain/core/log.hpp>
#include <refrain/core/time.hpp>
#include <refrain/data/checksum.hpp>
#include <refrain/server/command_bridge.hpp>
#include <refrain/server/console_service.hpp>
#include <refrain/sim/item.hpp>
#include <refrain/sim/player.hpp>
#include <refrain/sim/replay.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/model.hpp>
#include <refrain/world/store.hpp>

#include <boost/ut.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using namespace boost::ut;

namespace data = refrain::data;
namespace fs = std::filesystem;
namespace sim = refrain::sim;
namespace command = refrain::command;
namespace server = refrain::server;

[[nodiscard]] auto scratch_directory() -> fs::path {
    const auto stamp{
        std::chrono::steady_clock::now().time_since_epoch().count()};
    auto path{fs::temp_directory_path() /
              ("refrain-console-player-" + std::to_string(stamp))};
    std::error_code error{};
    fs::create_directories(path, error);
    return path;
}

[[nodiscard]] auto read_text(const fs::path &path) -> std::string {
    std::ifstream in{path, std::ios::binary};
    return std::string{std::istreambuf_iterator<char>{in},
                       std::istreambuf_iterator<char>{}};
}

[[nodiscard]] auto open_empty_world(const fs::path &directory)
    -> std::optional<sim::world> {
    auto store{refrain::world::world_store::create(directory.string())};
    if (!store) {
        return std::nullopt;
    }
    if (!store->commit()) {
        return std::nullopt;
    }
    store = {};
    auto opened{sim::world::open(directory.string())};
    if (!opened) {
        return std::nullopt;
    }
    return std::optional<sim::world>{std::move(*opened)};
}

/// One full section of stone, enough for a console dig to have a block.
[[nodiscard]] auto flat_chunk() -> refrain::world::chunk {
    refrain::world::chunk chunk{};
    chunk.format_version = refrain::world::chunk_format_version;
    chunk.status = refrain::storage::chunk_status::full;
    chunk.y_pos = 0;
    refrain::storage::section_record section{};
    section.y = 0;
    section.kind = refrain::storage::section_kind::single_value;
    section.bits_per_entry = 0;
    section.block_count =
        static_cast<std::uint16_t>(refrain::world::section_volume);
    section.biome_kind = refrain::storage::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    section.palette.push_back(refrain::storage::palette_entry{
        .key = "minecraft:stone",
        .count = static_cast<std::uint16_t>(refrain::world::section_volume),
        .state = 0,
    });
    chunk.sections.push_back(std::move(section));
    return chunk;
}

[[nodiscard]] auto register_player(sim::world &world, std::uint64_t connection,
                                   std::string_view name, double x, double y,
                                   double z, std::uint32_t game_mode = 1)
    -> sim::entity_id {
    auto added{world.add_player(sim::player_table::registration{
        .connection = connection,
        .name = std::string{name},
        .world = "overworld",
        .x = x,
        .y = y,
        .z = z,
        .game_mode = game_mode,
    })};
    return added ? *added : 0;
}

/// Two clients plus the synthetic console player, registered in the same order
/// the server uses so the console default stays the synthetic record.
[[nodiscard]] auto make_world_with_players(const fs::path &directory)
    -> std::optional<sim::world> {
    auto world{open_empty_world(directory)};
    if (!world) {
        return std::nullopt;
    }
    expect(register_player(*world, sim::synthetic_connection, "@console", 0.5,
                           64.0, 0.5) == 1U);
    expect(register_player(*world, 1, "Alice", 1.5, 64.0, 0.5) == 2U);
    expect(register_player(*world, 2, "Bob", 10.5, 64.0, 0.5) == 3U);
    return world;
}

[[nodiscard]] auto find_player(sim::world &world, std::string_view name)
    -> sim::player_state * {
    return world.players().find_by_name(name);
}

/// The shared dispatcher and environment a console frontend routes through.
struct shared_commands {
    std::shared_ptr<server::command_environment> environment{
        std::make_shared<server::command_environment>()};
    refrain::net::command_bridge bridge{};
};

[[nodiscard]] auto install_shared_commands(sim::world &world,
                                           server::world_port *port,
                                           shared_commands &shared,
                                           command::permission_level ladder)
    -> server::command_environment * {
    sim::item_table items{};
    items.insert("minecraft:dirt", {.max_stack_size = 64});
    world.set_item_table(std::move(items));
    shared.environment->world = port;
    shared.environment->permission = ladder;
    shared.bridge = server::make_command_bridge(shared.environment);
    return shared.environment.get();
}

} // namespace

suite console_player_tests = [] {
    "server/pos selects the named player"_test = [] {
        const auto directory{scratch_directory()};
        auto world{make_world_with_players(directory)};
        expect(world.has_value());
        if (!world) {
            std::error_code error;
            fs::remove_all(directory, error);
            return;
        }
        auto port{server::make_borrowed_world_port(*world)};
        auto *console_player{find_player(*world, "@console")};
        auto *alice{find_player(*world, "Alice")};
        auto *bob{find_player(*world, "Bob")};
        expect(console_player != nullptr);
        expect(alice != nullptr);
        expect(bob != nullptr);
        if (console_player == nullptr || alice == nullptr || bob == nullptr) {
            return;
        }

        server::tick_metrics metrics{};
        server::console_commands commands{
            server::console_dependencies{.world = port.get()}, metrics};
        const refrain::core::tick_info tick{};

        // Capture the report through the logger's file sink: the command still
        // writes its line through the normal server logger.
        const auto log_path = directory / "console.log";
        refrain::log::shutdown();
        refrain::log::config cfg{};
        cfg.console_level = refrain::log::level::off;
        cfg.file_path = log_path.string();
        cfg.file_level = refrain::log::level::info;
        expect(static_cast<bool>(refrain::log::init(cfg)));
        commands.execute("pos Bob", tick);
        commands.execute("pos", tick);
        commands.execute("pos Carol", tick);
        refrain::log::shutdown();
        const auto text{read_text(log_path)};
        expect(text.find("Bob is at x=10.5 y=64.0 z=0.5") != std::string::npos)
            << text;
        // Without a name the command reports the first player by entity id.
        expect(text.find("@console is at x=0.5 y=64.0 z=0.5") !=
               std::string::npos)
            << text;
        expect(text.find("no player") != std::string::npos) << text;
        // Reporting never moves the record.
        expect(bob->x == 10.5) << bob->x;
        expect(console_player->x == 0.5) << console_player->x;
        std::error_code error;
        fs::remove_all(directory, error);
    };

    "server/dig wears the held tool and breaks it"_test = [] {
        const auto directory{scratch_directory()};
        auto world{make_world_with_players(directory)};
        expect(world.has_value());
        if (!world) {
            std::error_code error;
            fs::remove_all(directory, error);
            return;
        }
        auto port{server::make_borrowed_world_port(*world)};
        sim::item_table items;
        items.insert("minecraft:diamond_sword",
                     {.max_stack_size = 1, .max_damage = 2});
        world->set_item_table(std::move(items));
        auto inserted{world->insert_chunk({0, 0}, flat_chunk())};
        expect(inserted.has_value())
            << (inserted ? "" : inserted.error().message);
        server::tick_metrics metrics{};
        server::console_commands commands{
            server::console_dependencies{.world = port.get()}, metrics};
        const refrain::core::tick_info tick{};
        auto *player{find_player(*world, "@console")};
        expect(player != nullptr);
        if (player == nullptr) {
            std::error_code error;
            fs::remove_all(directory, error);
            return;
        }
        expect(
            world->add_item(*player, "minecraft:diamond_sword", 1).has_value());
        commands.execute("dig 1 1 1", tick);
        expect(sim::stack_damage(player->inventory[0]) == 1U);
        commands.execute("dig 2 1 1", tick);
        expect(player->inventory[0].count == 0U);
        expect(player->inventory[0].components.empty());
        std::error_code error;
        fs::remove_all(directory, error);
    };

    "server/heal refuses dead players and damage reports remaining health"_test =
        [] {
            const auto directory{scratch_directory()};
            auto world{make_world_with_players(directory)};
            expect(world.has_value());
            if (!world) {
                std::error_code error;
                fs::remove_all(directory, error);
                return;
            }
            auto port{server::make_borrowed_world_port(*world)};
            server::tick_metrics metrics{};
            server::console_commands commands{
                server::console_dependencies{.world = port.get()}, metrics};
            const refrain::core::tick_info tick{};
            auto *alice{find_player(*world, "Alice")};
            expect(alice != nullptr);
            if (alice == nullptr) {
                std::error_code error;
                fs::remove_all(directory, error);
                return;
            }
            alice->dead = true;
            alice->health = 0.0F;
            const auto heal_log = directory / "heal.log";
            refrain::log::shutdown();
            refrain::log::config cfg{};
            cfg.console_level = refrain::log::level::off;
            cfg.file_path = heal_log.string();
            cfg.file_level = refrain::log::level::info;
            expect(static_cast<bool>(refrain::log::init(cfg)));
            commands.execute("heal Alice", tick);
            refrain::log::shutdown();
            const auto heal_text{read_text(heal_log)};
            expect(heal_text.find("Alice is dead; respawn before healing") !=
                   std::string::npos)
                << heal_text;
            expect(alice->dead);
            expect(alice->health == 0.0F);

            alice->dead = false;
            alice->health = 20.0F;
            alice->game_mode = sim::game_mode_survival;
            alice->invulnerable_time = 0;
            const auto damage_log = directory / "damage.log";
            refrain::log::config damage_cfg{};
            damage_cfg.console_level = refrain::log::level::off;
            damage_cfg.file_path = damage_log.string();
            damage_cfg.file_level = refrain::log::level::info;
            expect(static_cast<bool>(refrain::log::init(damage_cfg)));
            commands.execute("damage Alice 3", tick);
            refrain::log::shutdown();
            const auto damage_text{read_text(damage_log)};
            expect(
                damage_text.find("Alice took 3 damage and is at 17 health") !=
                std::string::npos)
                << damage_text;
            expect(alice->health == 17.0F);
            std::error_code error;
            fs::remove_all(directory, error);
        };

    "server/walk moves only the named player"_test = [] {
        const auto directory{scratch_directory()};
        auto world{make_world_with_players(directory)};
        expect(world.has_value());
        if (!world) {
            std::error_code error;
            fs::remove_all(directory, error);
            return;
        }
        auto port{server::make_borrowed_world_port(*world)};
        shared_commands shared{};
        auto *environment{install_shared_commands(*world, port.get(), shared,
                                                  command::level::gamemode)};
        server::tick_metrics metrics{};
        server::console_commands commands{
            server::console_dependencies{.world = port.get(),
                                         .commands = environment},
            metrics};
        const refrain::core::tick_info tick{};
        auto *console_player{find_player(*world, "@console")};
        auto *alice{find_player(*world, "Alice")};
        auto *bob{find_player(*world, "Bob")};
        expect(console_player != nullptr);
        expect(alice != nullptr);
        expect(bob != nullptr);
        if (console_player == nullptr || alice == nullptr || bob == nullptr) {
            return;
        }

        commands.execute("walk Alice 2 0", tick);
        expect(alice->x == 3.5) << alice->x;
        expect(alice->z == 0.5) << alice->z;
        expect(bob->x == 10.5) << bob->x;
        expect(console_player->x == 0.5) << console_player->x;

        // Without a name the command addresses the first player by entity id,
        // which is the synthetic record the replay driver owns.
        commands.execute("walk 1 0", tick);
        expect(console_player->x == 1.5) << console_player->x;
        expect(alice->x == 3.5) << alice->x;

        commands.execute("move Bob 1 2 3", tick);
        expect(bob->x == 11.5) << bob->x;
        expect(bob->y == 66.0) << bob->y;
        expect(bob->z == 3.5) << bob->z;
        expect(alice->x == 3.5) << alice->x;

        commands.execute("give Bob minecraft:dirt 5", tick);
        expect(bob->inventory.size() == 1U);
        if (!bob->inventory.empty()) {
            expect(bob->inventory.front().count == 5U);
            expect(bob->inventory.front().item == "minecraft:dirt");
        }
        expect(alice->inventory.empty());

        // A name that matches no record leaves every record untouched.
        commands.execute("walk Carol 4 4", tick);
        expect(alice->x == 3.5) << alice->x;
        expect(bob->x == 11.5) << bob->x;
        std::error_code error;
        fs::remove_all(directory, error);
    };

    "server/a replay drives the synthetic player and hashes deterministically"_test =
        [] {
            const auto first_directory{scratch_directory()};
            const auto second_directory{scratch_directory()};
            const std::vector<sim::replay_step> steps{
                {.tick = 0, .command = "walk 2 0"},
                {.tick = 1, .command = "give Alice minecraft:dirt 5"},
                {.tick = 2, .command = "jump"},
                {.tick = 3, .command = "hash"},
                {.tick = 4, .command = "move 1 0 0"},
                {.tick = 5, .command = "hash"},
            };
            struct replay_result {
                data::digest32 hash{};
                double console_x{0.0};
                std::uint32_t console_items{0};
                double alice_x{0.0};
                std::uint32_t alice_items{0};
            };
            const auto run =
                [&steps](
                    const fs::path &directory) -> std::optional<replay_result> {
                auto world{make_world_with_players(directory)};
                if (!world) {
                    return std::nullopt;
                }
                auto port{server::make_borrowed_world_port(*world)};
                shared_commands shared{};
                auto *environment{install_shared_commands(
                    *world, port.get(), shared, command::level::owner)};
                server::tick_metrics metrics{};
                server::console_commands commands{
                    server::console_dependencies{.world = port.get(),
                                                 .commands = environment},
                    metrics};
                server::console_service console{
                    [&commands](std::string_view line,
                                const refrain::core::tick_info &tick) {
                        commands.execute(line, tick);
                    }};
                console.load_replay(steps);
                std::atomic<bool> stop{false};
                replay_result result{};
                for (std::int64_t ticks_run{0}; ticks_run <= 6; ++ticks_run) {
                    console.tick(refrain::core::tick_info{.index = ticks_run},
                                 ticks_run, stop);
                    if (ticks_run == 5) {
                        result.hash = world->state_hash();
                    }
                    world->tick();
                }
                const auto *console_player{find_player(*world, "@console")};
                const auto *alice{find_player(*world, "Alice")};
                if (console_player == nullptr || alice == nullptr) {
                    return std::nullopt;
                }
                result.console_x = console_player->x;
                result.console_items =
                    world->item_count(*console_player, "minecraft:dirt");
                result.alice_x = alice->x;
                result.alice_items =
                    world->item_count(*alice, "minecraft:dirt");
                return result;
            };

            const auto first{run(first_directory)};
            const auto second{run(second_directory)};
            expect(first.has_value());
            expect(second.has_value());
            if (!first || !second) {
                std::error_code error;
                fs::remove_all(first_directory, error);
                fs::remove_all(second_directory, error);
                return;
            }
            expect(first->console_x == second->console_x);
            expect(first->console_items == second->console_items);
            expect(first->alice_x == second->alice_x);
            expect(first->alice_items == second->alice_items);
            expect(first->console_x == 3.5) << first->console_x;
            expect(first->console_items == 0U) << first->console_items;
            expect(first->alice_x == 1.5) << first->alice_x;
            expect(first->alice_items == 5U) << first->alice_items;
            expect(data::to_hex(first->hash) == data::to_hex(second->hash));
            std::error_code error;
            fs::remove_all(first_directory, error);
            fs::remove_all(second_directory, error);
        };

    "server/console and player give share dispatch"_test = [] {
        const auto directory{scratch_directory()};
        auto world{make_world_with_players(directory)};
        expect(world.has_value());
        if (!world) {
            std::error_code error;
            fs::remove_all(directory, error);
            return;
        }
        auto port{server::make_borrowed_world_port(*world)};
        shared_commands shared{};
        auto *environment{install_shared_commands(*world, port.get(), shared,
                                                  command::level::gamemode)};
        auto *alice{find_player(*world, "Alice")};
        auto *bob{find_player(*world, "Bob")};
        expect(alice != nullptr);
        expect(bob != nullptr);
        if (alice == nullptr || bob == nullptr) {
            std::error_code error;
            fs::remove_all(directory, error);
            return;
        }

        server::tick_metrics metrics{};
        server::console_commands commands{
            server::console_dependencies{.world = port.get(),
                                         .commands = environment},
            metrics};
        const refrain::core::tick_info tick{};
        const auto log_path{directory / "console.log"};
        refrain::log::shutdown();
        refrain::log::config cfg{};
        cfg.console_level = refrain::log::level::off;
        cfg.file_path = log_path.string();
        cfg.file_level = refrain::log::level::debug;
        expect(static_cast<bool>(refrain::log::init(cfg)));
        commands.execute("give Alice minecraft:dirt 5", tick);
        expect(world->item_count(*alice, "minecraft:dirt") == 5U);
        command::console_source direct_source{command::level::owner};
        const auto rejected{environment->dispatcher.execute(
            "give minecraft:dirt 5", direct_source)};
        expect(!rejected.has_value());
        alice->inventory.clear();
        commands.execute("give minecraft:dirt 5", tick);
        expect(world->item_count(*alice, "minecraft:dirt") == 0U);
        refrain::log::shutdown();
        const auto console_log{read_text(log_path)};
        if (rejected) {
            expect(false);
        } else {
            expect(rejected.error().message.empty() == false);
            expect(console_log.find(rejected.error().message) !=
                   std::string::npos)
                << console_log;
        }

        std::vector<std::string> player_replies{};
        const auto parsed{
            refrain::net::uuid::parse("069a79f4-44e9-4726-a5be-fca90e38aaf5")};
        expect(parsed.has_value());
        const auto identity{refrain::net::player_identity{
            .connection = 1,
            .id = parsed.value_or(refrain::net::uuid{}),
            .name = "Alice",
            .world = "minecraft:overworld",
        }};
        command::player_source player{
            "Alice", server::player_identity_key(identity.id),
            command::level::gamemode,
            [&player_replies](const command::message &feedback) {
                const auto rendered{refrain::net::render_english(
                    server::net_message(feedback))};
                player_replies.push_back(rendered.value_or(feedback.fallback));
            }};
        alice->inventory.clear();
        const auto executed{environment->dispatcher.execute(
            "give Alice minecraft:dirt 5", player)};
        expect(executed.has_value());
        if (executed) {
            expect(executed->success);
        }
        expect(world->item_count(*alice, "minecraft:dirt") == 5U);
        expect(player_replies.size() == 1U);
        if (!player_replies.empty()) {
            expect(player_replies.front().empty() == false);
            expect(console_log.find(player_replies.front()) !=
                   std::string::npos)
                << player_replies.front() << "\n"
                << console_log;
        }

        alice->inventory.clear();
        const auto bridged{
            shared.bridge.execute(identity, "give Alice minecraft:dirt 5")};
        expect(bridged.handled);
        expect(bridged.success);
        expect(world->item_count(*alice, "minecraft:dirt") == 5U);
        expect(world->item_count(*bob, "minecraft:dirt") == 0U);
        std::error_code error;
        fs::remove_all(directory, error);
    };
};
