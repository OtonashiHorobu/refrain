// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/builtin/image.hpp>
#include <refrain/core/config.hpp>
#include <refrain/mod/discovery.hpp>
#include <refrain/mod/gamepack.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/net/bot.hpp>
#include <refrain/net/wire.hpp>
#include <refrain/platform/process.hpp>
#include <refrain/protocol/current.hpp>
#include <refrain/server/server_runtime.hpp>
#include <refrain/server/world_port.hpp>
#include <refrain/sim/player_physics.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/create.hpp>
#include <refrain/world/store.hpp>

#include <boost/ut.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "net/test_protocol.hpp"

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;
using boost::ut::operators::operator/;

namespace config = refrain::core::config;
namespace net = refrain::net;
namespace play_cb = refrain::protocol::current::play::clientbound;
namespace play_sb = refrain::protocol::current::play::serverbound;
namespace server = refrain::server;
namespace sim = refrain::sim;
namespace storage = refrain::storage;
namespace world_ns = refrain::world;

[[nodiscard]] auto scratch_directory() -> std::filesystem::path {
    const auto stamp{
        std::chrono::steady_clock::now().time_since_epoch().count()};
    auto path{std::filesystem::temp_directory_path() /
              ("refrain-survival-" +
               std::to_string(refrain::platform::process_id()) + "-" +
               std::to_string(stamp))};
    std::error_code error{};
    std::filesystem::create_directories(path, error);
    return path;
}

/// Stone from y=0 to y=15; the level spawn is y=64, so a player falls 48
/// blocks to the floor unless a console command moves it first.
[[nodiscard]] auto flat_chunk() -> storage::chunk {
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

/// Create a world the runtime can open: a level record, one generated column
/// and the store index committed.
[[nodiscard]] auto create_flat_world(const std::filesystem::path &root,
                                     bool survival = false) -> bool {
    if (!world_ns::create_world(root.string(), 0, "world")) {
        return false;
    }
    auto store{world_ns::world_store::open(root.string())};
    if (!store) {
        return false;
    }
    if (survival) {
        auto gameplay{store->read_gameplay()};
        if (!gameplay) {
            return false;
        }
        gameplay->game_mode = 0;
        if (!store->write_gameplay(*gameplay)) {
            return false;
        }
    }
    if (!store->write_chunk({0, 0}, flat_chunk()) || !store->commit()) {
        return false;
    }
    return true;
}

/// Handles that select the direct port. The runtime never routes a call
/// through the vtables on that path, so non-null dummy pointers carry the
/// selection and the provider ids name the first-party implementations.
struct direct_handles {
    int dummy{0};
    refrain::server::server_service_handles handles{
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

[[nodiscard]] auto contract_handles(const refrain::mod::host &host)
    -> std::optional<server::server_service_handles> {
    const auto world{host.services().active_provider("refrain:world")};
    const auto sim_provider{host.services().active_provider("refrain:sim")};
    const auto storage{host.services().active_provider("refrain:storage")};
    if (!world || !sim_provider || !storage || world->instance == nullptr ||
        sim_provider->instance == nullptr || storage->instance == nullptr) {
        return std::nullopt;
    }
    const auto *world_api{
        static_cast<const refrain::mod::provider_api *>(world->instance)};
    const auto *sim_api{static_cast<const refrain::mod::provider_api *>(
        sim_provider->instance)};
    const auto *storage_api{
        static_cast<const refrain::mod::provider_api *>(storage->instance)};
    if (world_api == nullptr || sim_api == nullptr || storage_api == nullptr) {
        return std::nullopt;
    }
    return server::server_service_handles{
        .world = static_cast<const refrain_services_world_vtable *>(
            world_api->vtable),
        .world_self = world_api->self,
        .sim =
            static_cast<const refrain_services_sim_vtable *>(sim_api->vtable),
        .sim_self = sim_api->self,
        .storage = static_cast<const refrain_services_storage_vtable *>(
            storage_api->vtable),
        .storage_self = storage_api->self,
        .world_provider = "test.contract.world",
        .sim_provider = "test.contract.sim",
        .storage_provider = "test.contract.storage",
    };
}

[[nodiscard]] auto attack_body(std::int32_t entity_id)
    -> std::vector<std::byte> {
    std::vector<std::byte> body;
    net::writer out{body};
    out.write_varint(play_sb::attack::packet_id);
    play_sb::attack packet{.entity_id = entity_id};
    static_cast<void>(play_sb::encode_attack(out, packet));
    return body;
}

[[nodiscard]] auto count_packets(const net::bot_report &report,
                                 std::uint32_t packet_id) -> std::size_t {
    std::size_t count{0};
    for (const auto &packet : report.capture) {
        if (packet.state == 2U && packet.id == packet_id) {
            ++count;
        }
    }
    return count;
}

[[nodiscard]] auto has_message(const net::bot_report &report,
                               std::string_view needle) -> bool {
    for (const auto &message : report.messages) {
        if (message.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

/// Run the server runtime over a fresh flat world with `commands` executed on
/// the first tick, then return the simulation record of the console player.
struct runtime_result {
    int exit_code{1};
    bool have_record{false};
    sim::player_state record{};
};

[[nodiscard]] auto run_runtime(const std::filesystem::path &root,
                               std::string_view commands, std::int64_t ticks)
    -> runtime_result {
    runtime_result result{};
    const auto world_path{root / "world"};
    if (!create_flat_world(world_path)) {
        return result;
    }
    const auto command_file{root / "commands.txt"};
    {
        std::ofstream stream{command_file, std::ios::binary | std::ios::trunc};
        stream << commands;
    }
    direct_handles handles{};
    auto port{refrain::server::make_world_port(handles.handles)};
    if (!port) {
        return result;
    }
    refrain::server::server_run_options options{};
    options.world_path = world_path.string();
    options.ticks = ticks;
    options.command_file = command_file.string();
    result.exit_code =
        refrain::server::run_server(options, handles.handles, *port);
    auto *sim_level{port->sim_world()};
    if (sim_level == nullptr) {
        return result;
    }
    if (const auto *record{sim_level->players().first()}; record != nullptr) {
        result.have_record = true;
        result.record = *record;
    }
    return result;
}

} // namespace

suite player_survival_runtime_tests = [] {
    boost::ut::tag("slow") /
        "runtime/falling hurts and lands the console player"_test = [] {
        const auto directory{scratch_directory()};
        // Spawn is y=64; the relative move puts the player at y=34, an
        // 18-block fall onto the stone floor, which costs 15 health. The run
        // stops right after the landing so natural regeneration cannot heal
        // the damage back.
        const auto result{run_runtime(directory,
                                      "gamemode survival\n"
                                      "move 0 -30 0\n",
                                      26)};
        expect(result.exit_code == 0) << result.exit_code;
        expect(result.have_record);
        if (result.have_record) {
            expect(result.record.game_mode == sim::game_mode_survival);
            expect(result.record.dead == false);
            expect(result.record.on_ground);
            expect(std::abs(result.record.health - 5.0F) < 1.0e-3)
                << result.record.health;
            expect(result.record.last_damage == sim::damage_source::fall);
        }
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    };

    boost::ut::tag("slow") /
        "runtime/gamemode creative makes the player immune immediately"_test =
        [] {
            const auto directory{scratch_directory()};
            const auto result{run_runtime(directory,
                                          "gamemode creative\n"
                                          "damage 100\n",
                                          20)};
            expect(result.exit_code == 0) << result.exit_code;
            expect(result.have_record);
            if (result.have_record) {
                expect(result.record.game_mode == sim::game_mode_creative);
                expect(!result.record.dead);
                expect(result.record.health == 20.0F);
            }
            std::error_code error;
            std::filesystem::remove_all(directory, error);
        };

    boost::ut::tag("slow") /
        "runtime/damage kills and the death state is kept for the respawn"_test =
        [] {
            const auto directory{scratch_directory()};
            const auto result{run_runtime(directory,
                                          "gamemode survival\n"
                                          "food 10\n"
                                          "xp 7\n"
                                          "damage 100\n",
                                          5)};
            expect(result.exit_code == 0) << result.exit_code;
            expect(result.have_record);
            if (result.have_record) {
                expect(result.record.dead);
                expect(result.record.health == 0.0F);
                expect(result.record.food_level == 10);
                // The death loses the level (vanilla drops it as orbs).
                expect(result.record.total_experience == 0);
                expect(result.record.death_time > 0);
            }
            std::error_code error;
            std::filesystem::remove_all(directory, error);
        };

    boost::ut::tag("slow") /
        "runtime/experience and food commands update the survival record"_test =
        [] {
            const auto directory{scratch_directory()};
            const auto result{run_runtime(directory,
                                          "gamemode survival\n"
                                          "xp 16\n"
                                          "food 12\n",
                                          5)};
            expect(result.exit_code == 0) << result.exit_code;
            expect(result.have_record);
            if (result.have_record) {
                expect(result.record.experience_level == 2)
                    << result.record.experience_level;
                expect(result.record.total_experience == 16);
                expect(result.record.food_level == 12);
            }
            std::error_code error;
            std::filesystem::remove_all(directory, error);
        };

    boost::ut::tag("slow") /
        "runtime/contract composition syncs survival death and kill rewards"_test =
        [] {
            const auto directory{scratch_directory()};
            const auto world_path{directory / "world"};
            if (!create_flat_world(world_path, true)) {
                expect(false) << "failed to create the survival world";
                std::error_code error;
                std::filesystem::remove_all(directory, error);
                return;
            }
            {
                std::ofstream stream{directory / "network.toml",
                                     std::ios::binary | std::ios::trunc};
                stream << "bind_host = \"127.0.0.1\"\nport = 0\n"
                          "online_mode = false\nview_distance = 2\n"
                          "simulation_distance = 2\n";
            }
            auto config_store{config::store::empty()};
            expect(static_cast<bool>(config_store.mount(
                {.name = "network",
                 .path = (directory / "network.toml").string()})));
            static_cast<void>(config_store.load_all());
            auto network_view{config_store.module("network")};
            expect(static_cast<bool>(network_view));
            if (!network_view) {
                std::error_code error;
                std::filesystem::remove_all(directory, error);
                return;
            }
            const auto script{directory / "commands.txt"};
            {
                std::ofstream stream{script,
                                     std::ios::binary | std::ios::trunc};
                stream << "20 food Victim 5\n"
                          "20 xp Victim 16\n"
                          "20 damage Victim 19\n";
            }
            auto spec{refrain::mod::load_gamepack_spec(
                std::string{REFRAIN_SOURCE_DIR} + "/gamepack/gamepack.toml",
                "server")};
            expect(static_cast<bool>(spec));
            if (!spec) {
                std::error_code error;
                std::filesystem::remove_all(directory, error);
                return;
            }
            auto plan{refrain::mod::preview_composition(*spec)};
            expect(static_cast<bool>(plan));
            if (!plan) {
                std::error_code error;
                std::filesystem::remove_all(directory, error);
                return;
            }
            refrain::mod::host host{};
            const std::span<const std::byte> image{
                refrain::builtin::image_data(), refrain::builtin::image_size()};
            expect(static_cast<bool>(host.load(*plan, image)));
            const auto handles{contract_handles(host)};
            expect(handles.has_value());
            if (!handles) {
                std::error_code error;
                std::filesystem::remove_all(directory, error);
                return;
            }
            expect(!server::is_first_party_world(*handles));
            expect(server::select_world_port(*handles) ==
                   server::world_port_choice::contract);
            auto port{server::make_world_port(*handles)};
            expect(port != nullptr);
            if (!port) {
                std::error_code error;
                std::filesystem::remove_all(directory, error);
                return;
            }
            const std::string data_dir{std::string{REFRAIN_SOURCE_DIR} +
                                       "/content/vanilla/26.3"};
            server::server_run_options options{};
            options.world_path = world_path.string();
            options.data_dir = data_dir;
            options.datapack_root = data_dir + "/data";
            options.tables_path = data_dir + "/tables.rvtb";
            options.protocol_registry_path =
                data_dir + "/protocol_registry.json";
            options.network = *network_view;
            options.protocol = refrain::test::make_test_protocol();
            options.script_file = script.string();
            options.ticks = 60;
            options.watchdog_timeout_ms = 0;
            options.autosave_interval_ticks = 0;
            std::optional<server::player_projection> captured_victim{};
            std::optional<server::player_projection> captured_killer{};
            options.on_tick = [&port, &captured_victim,
                               &captured_killer](std::uint64_t) {
                auto count{port->player_count()};
                if (!count) {
                    return;
                }
                for (std::uint32_t index{0}; index < *count; ++index) {
                    auto projected{port->player_at(index)};
                    if (!projected) {
                        continue;
                    }
                    if (projected->name == "Victim") {
                        captured_victim = *projected;
                    } else if (projected->name == "Killer") {
                        captured_killer = *projected;
                    }
                }
            };
            std::mutex port_mutex{};
            std::condition_variable port_ready{};
            std::uint16_t port_number{0};
            options.on_listening = [&port_mutex, &port_ready,
                                    &port_number](std::uint16_t local_port) {
                {
                    const std::lock_guard lock{port_mutex};
                    port_number = local_port;
                }
                port_ready.notify_all();
            };
            std::atomic<int> exit_code{-1};
            std::thread runtime_thread{[&] {
                exit_code.store(server::run_server(options, *handles, *port),
                                std::memory_order_release);
            }};
            {
                std::unique_lock lock{port_mutex};
                expect(port_ready.wait_for(
                    lock, std::chrono::seconds{20},
                    [&port_number] { return port_number != 0; }));
            }
            if (port_number == 0) {
                runtime_thread.join();
                std::error_code error;
                std::filesystem::remove_all(directory, error);
                return;
            }
            const net::endpoint target{.host = "127.0.0.1",
                                       .port = port_number};
            std::optional<refrain::result<net::bot_report>> victim_report{};
            std::thread victim_thread{[&] {
                victim_report = net::run_bot(net::bot_options{
                    .target = target,
                    .username = "Victim",
                    .timeout = std::chrono::milliseconds{5000},
                    .linger = std::chrono::milliseconds{3500},
                    .capture = true,
                });
            }};
            std::this_thread::sleep_for(std::chrono::milliseconds{150});
            auto killer_report{net::run_bot(net::bot_options{
                .target = target,
                .username = "Killer",
                .timeout = std::chrono::milliseconds{5000},
                .linger = std::chrono::milliseconds{1200},
                .play_actions =
                    {
                        net::bot_options::play_action{
                            .delay = std::chrono::milliseconds{2000},
                            .body = attack_body(2)},
                        net::bot_options::play_action{
                            .delay = std::chrono::milliseconds{0},
                            .body = attack_body(3)},
                    },
                .capture = true,
            })};
            victim_thread.join();
            runtime_thread.join();
            expect(exit_code.load(std::memory_order_acquire) == 0)
                << exit_code.load(std::memory_order_acquire);
            expect(victim_report.has_value());
            expect(killer_report.has_value());
            if (victim_report && *victim_report) {
                expect(
                    has_message(**victim_report, "Victim was slain by Killer"))
                    << "missing death message";
                expect(count_packets(**victim_report,
                                     play_cb::player_combat_kill::packet_id) >=
                       1U);
            }
            expect(captured_victim.has_value());
            expect(captured_killer.has_value());
            if (captured_victim && captured_killer) {
                expect(captured_victim->dead);
                expect(captured_victim->health == 0.0F);
                expect(captured_victim->total_experience == 0);
                expect(captured_victim->last_attacker ==
                       captured_killer->connection);
                expect(captured_victim->last_damage ==
                       static_cast<std::uint32_t>(
                           sim::damage_source::player_attack));
                expect(!captured_killer->dead);
                expect(captured_killer->total_experience == 14);
                expect(captured_killer->experience_level == 1);
            }
            port->close();
            std::error_code error;
            std::filesystem::remove_all(directory, error);
        };
};
