// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Built-in server submod overlay configuration: each production apply
// callback parses its validated configuration table and changes the runtime
// registrations it installs.

#include <refrain/app/composition.hpp>
#include <refrain/app/composition_scope.hpp>
#include <refrain/mod/config_overlay.hpp>
#include <refrain/server/server_wiring.hpp>

#include <boost/ut.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;
using boost::ut::operators::operator/;

using namespace refrain;
using namespace refrain::server;
using namespace montage;

using app::composition_scope;

[[nodiscard]] auto build_overlay(std::string_view text)
    -> std::optional<mod::config_overlay> {
    auto layer{mod::parse_config_layer(mod::config_layer_kind::user, text,
                                       "test-layer.toml")};
    expect(static_cast<bool>(layer));
    if (!layer) {
        return std::nullopt;
    }
    std::vector<mod::config_layer> layers{*layer};
    auto built{mod::config_overlay::build(
        layers, app::builtin_server_submod_descriptors())};
    expect(static_cast<bool>(built)) << (built ? "" : built.error().message);
    if (!built) {
        return std::nullopt;
    }
    return std::move(*built);
}

[[nodiscard]] auto identity(std::uint64_t connection) -> net::player_identity {
    return net::player_identity{
        .connection = connection,
        .id = {},
        .name = "Alex",
        .world = "world",
    };
}

[[nodiscard]] auto bridge() -> net::command_bridge {
    net::command_bridge commands{};
    commands.revision = []() -> std::uint64_t { return 1ULL; };
    return commands;
}

[[nodiscard]] auto providers() -> builtin_server_providers {
    return builtin_server_providers{
        .status =
            [](const net::status_request_context &) {
                return net::status_info{};
            },
        .tab = [](const net::player_identity &) { return net::tab_view{}; },
        .encode_tab = [](std::string_view,
                         std::string_view) -> result<std::vector<std::byte>> {
            return std::vector<std::byte>{};
        },
        .commands = bridge(),
    };
}

} // namespace

suite<"server/builtin-submod-config"> builtin_submod_config_tests = [] {
    "built-in submod config gates console session and provider slots"_test =
        [] {
            auto overlay{build_overlay(
                "[submods.\"refrain.server.vanilla:console\"]\n"
                "[submods.\"refrain.server.vanilla:console\".config]\n"
                "register_command = false\n"
                "[submods.\"refrain.server.vanilla:session\"]\n"
                "[submods.\"refrain.server.vanilla:session\".config]\n"
                "join_events = false\n"
                "leave_events = true\n"
                "[submods.\"refrain.server.vanilla:status\"]\n"
                "[submods.\"refrain.server.vanilla:status\".config]\n"
                "provider_slot = false\n"
                "[submods.\"refrain.server.vanilla:tab\"]\n"
                "[submods.\"refrain.server.vanilla:tab\".config]\n"
                "provider_slot = false\n"
                "encoder_slot = true\n"
                "[submods.\"refrain.server.vanilla:commands\"]\n"
                "[submods.\"refrain.server.vanilla:commands\".config]\n"
                "bridge = false\n")};
            expect(overlay.has_value());
            if (!overlay) {
                return;
            }
            kernel::service_registry registry{};
            server_wiring wiring{};
            std::vector<std::string> log{};
            wiring.console = [&log](std::string_view line) {
                log.push_back("console:" + std::string{line});
            };
            wiring.session_join = [&log](const net::player_identity &player) {
                log.push_back("join:" + std::to_string(player.connection));
            };
            wiring.session_leave = [&log](const net::player_identity &player) {
                log.push_back("leave:" + std::to_string(player.connection));
            };
            wiring.external_join = [&log](const net::player_identity &player) {
                log.push_back("external.join:" +
                              std::to_string(player.connection));
            };
            wiring.external_leave = [&log](const net::player_identity &player) {
                log.push_back("external.leave:" +
                              std::to_string(player.connection));
            };
            wiring.broadcast_join = [&log](const net::player_identity &player) {
                log.push_back("broadcast.join:" +
                              std::to_string(player.connection));
            };
            wiring.broadcast_leave =
                [&log](const net::player_identity &player) {
                    log.push_back("broadcast.leave:" +
                                  std::to_string(player.connection));
                };
            wiring.broadcast_tick = [&log]() {
                log.push_back("broadcast.tick");
            };
            wiring.publish_world_state = [&log]() {
                log.push_back("world.publish");
            };
            wiring.broadcast_world_time = [&log]() {
                log.push_back("world.time");
            };
            wiring.attach_chunks = [&log]() -> status {
                log.push_back("chunks.attach");
                return status_ok();
            };
            wiring.detach_chunks = [&log]() { log.push_back("chunks.detach"); };
            wiring.tick_chunks = [&log](std::uint64_t tick_start_ns) {
                log.push_back("chunks.tick:" + std::to_string(tick_start_ns));
            };
            composition_scope composed{registry};
            composed.set_config_overlay(*overlay);
            expect(mount_builtin_server_submods(composed, wiring, providers())
                       .has_value());
            expect(mount_builtin_chunk_streaming_submod(composed, wiring)
                       .has_value());
            expect(composed.activate().has_value());

            // Status and command slots are gated off; the tab provider slot is
            // off while the tab encoder slot stays installed.
            expect(wiring.status.empty());
            expect(wiring.tab.empty());
            expect(!wiring.encode_tab.empty());
            expect(wiring.commands.empty());

            log.clear();
            auto dispatched{
                composed.root().dispatch_command("console", "help")};
            expect(!dispatched.has_value());
            if (!dispatched) {
                expect(dispatched.error().code == error_code::not_found);
            }
            const auto player{identity(7)};
            dispatch_payload payload{.number = 7, .context = &player};
            expect(composed.root()
                       .dispatch_session_observer(
                           server_wiring_events::session_join, payload)
                       .has_value());
            // Only the broadcast join observer remains; the session join and
            // external join observers were not registered.
            expect(log == std::vector<std::string>{"broadcast.join:7"});
            log.clear();
            expect(composed.root()
                       .dispatch_session_observer(
                           server_wiring_events::session_leave, payload)
                       .has_value());
            expect(log ==
                   (std::vector<std::string>{"leave:7", "broadcast.leave:7",
                                             "external.leave:7"}));
            log.clear();
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::broadcast_tick)
                       .has_value());
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::world_publish)
                       .has_value());
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::chunk_tick,
                                           {.number = 99})
                       .has_value());
            expect(log ==
                   (std::vector<std::string>{"broadcast.tick", "world.publish",
                                             "chunks.tick:99"}));
        };

    "built-in submod config intervals control broadcast and chunk ticks"_test =
        [] {
            auto overlay{build_overlay(
                "[submods.\"refrain.server.vanilla:broadcast\"]\n"
                "[submods.\"refrain.server.vanilla:broadcast\".config]\n"
                "world_time_interval_ticks = 5\n"
                "[submods.\"refrain.server.vanilla:chunks\"]\n"
                "[submods.\"refrain.server.vanilla:chunks\".config]\n"
                "tick_interval = 2\n")};
            expect(overlay.has_value());
            if (!overlay) {
                return;
            }
            kernel::service_registry registry{};
            server_wiring wiring{};
            std::vector<std::string> log{};
            wiring.broadcast_world_time = [&log]() {
                log.push_back("world.time");
            };
            wiring.attach_chunks = []() -> status { return status_ok(); };
            wiring.tick_chunks = [&log](std::uint64_t tick_start_ns) {
                log.push_back("chunks.tick:" + std::to_string(tick_start_ns));
            };
            composition_scope composed{registry};
            composed.set_config_overlay(*overlay);
            expect(mount_builtin_server_submods(composed, wiring,
                                                builtin_server_providers{})
                       .has_value());
            expect(mount_builtin_chunk_streaming_submod(composed, wiring)
                       .has_value());
            expect(composed.activate().has_value());
            log.clear();
            for (const std::int64_t tick : {1, 5, 6, 10}) {
                expect(composed.root()
                           .dispatch_tick_hook(server_wiring_events::world_time,
                                               {.number = tick})
                           .has_value());
            }
            expect(log ==
                   (std::vector<std::string>{"world.time", "world.time"}));
            log.clear();
            for (const std::int64_t start : {100, 200, 300, 400}) {
                expect(composed.root()
                           .dispatch_tick_hook(server_wiring_events::chunk_tick,
                                               {.number = start})
                           .has_value());
            }
            expect(log == (std::vector<std::string>{"chunks.tick:100",
                                                    "chunks.tick:300"}));
        };

    "built-in submod config rejects a zero tick interval"_test = [] {
        const auto reject = [](std::string_view layer_text,
                               std::string_view submod_id, bool chunks) {
            auto overlay{build_overlay(layer_text)};
            expect(overlay.has_value());
            if (!overlay) {
                return;
            }
            kernel::service_registry registry{};
            server_wiring wiring{};
            wiring.attach_chunks = []() -> status { return status_ok(); };
            composition_scope composed{registry};
            composed.set_config_overlay(*overlay);
            expect(mount_builtin_server_submods(composed, wiring,
                                                builtin_server_providers{})
                       .has_value());
            if (chunks) {
                expect(mount_builtin_chunk_streaming_submod(composed, wiring)
                           .has_value());
            }
            auto activated{composed.activate()};
            expect(!activated.has_value());
            if (!activated) {
                expect(activated.error().code == error_code::invalid_argument);
            }
            const auto *activation{composed.activations().find(submod_id)};
            expect(activation != nullptr);
            if (activation != nullptr) {
                expect(activation->state() ==
                       montage::activation_state::pending);
            }
        };
        reject("[submods.\"refrain.server.vanilla:broadcast\"]\n"
               "[submods.\"refrain.server.vanilla:broadcast\".config]\n"
               "world_time_interval_ticks = 0\n",
               builtin_server_submod::broadcast, false);
        reject("[submods.\"refrain.server.vanilla:chunks\"]\n"
               "[submods.\"refrain.server.vanilla:chunks\".config]\n"
               "tick_interval = 0\n",
               builtin_server_submod::chunks, true);
    };
};
