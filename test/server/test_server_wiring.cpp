// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/app/composition_scope.hpp>
#include <refrain/contracts/services/session_status.hpp>
#include <refrain/mod/provider_cache.hpp>
#include <refrain/server/server_wiring.hpp>

#include <montage/activation.hpp>
#include <montage/scope.hpp>
#include <montage/submod.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;
using boost::ut::operators::operator/;

using namespace refrain;
using namespace refrain::kernel;
using namespace refrain::server;
using namespace montage;
using app::composition_scope;

struct fake_status_provider {
    std::string description{};
    std::uint32_t max_players{20};
};

auto fake_status(void *self,
                 const refrain_services_session_status_status_request *,
                 refrain_services_session_status_status_view *view)
    -> std::uint8_t {
    const auto *provider{static_cast<const fake_status_provider *>(self)};
    view->description = refrain::contracts::to_borrowed(
        std::string_view{provider->description});
    view->online_players = 2;
    view->max_players = provider->max_players;
    return 1;
}

const refrain_services_session_status_vtable fake_status_vtable{
    .struct_size = REFRAIN_SERVICES_SESSION_STATUS_VTABLE_SIZE,
    .abi_major = REFRAIN_SERVICES_SESSION_STATUS_ABI_MAJOR,
    .abi_minor = REFRAIN_SERVICES_SESSION_STATUS_ABI_MINOR,
    .abi_patch = REFRAIN_SERVICES_SESSION_STATUS_ABI_PATCH,
    .status = &fake_status,
};

[[nodiscard]] auto install_provider(service_registry &registry,
                                    std::string_view service,
                                    std::string_view provider_id,
                                    std::string_view version = "1.0.0",
                                    std::string_view instance = {})
    -> std::uint64_t {
    auto serial{registry.add_staged_provider(
        provider_info{.service = std::string{service},
                      .id = std::string{provider_id},
                      .version = std::string{version},
                      .instance = nullptr,
                      .source = "test"})};
    expect(serial.has_value());
    if (!serial) {
        return 0;
    }
    expect(registry.stage_active(*serial, service, instance).has_value());
    expect(registry.commit_epoch().has_value());
    auto generation{registry.generation(service, instance)};
    expect(generation.has_value());
    return generation.value_or(0);
}

[[nodiscard]] auto has_effect(composition_scope &composed,
                              std::string_view line) -> bool {
    const auto effects{composed.root().effect_snapshot()};
    return std::find(effects.begin(), effects.end(), line) != effects.end();
}

[[nodiscard]] auto has_owner(composition_scope &composed,
                             std::string_view owner) -> bool {
    const auto effects{composed.root().effect_snapshot()};
    const auto marker{":" + std::string{owner} + ":"};
    return std::any_of(effects.begin(), effects.end(),
                       [&marker](const std::string &line) {
                           return line.find(marker) != std::string::npos;
                       });
}

[[nodiscard]] auto identity(std::uint64_t connection) -> net::player_identity {
    return net::player_identity{
        .connection = connection,
        .id = {},
        .name = "Alex",
        .world = "world",
    };
}

void record_calls(std::vector<std::string> &log, std::string label,
                  std::uint64_t value = 0) {
    if (value != 0) {
        label += ":" + std::to_string(value);
    }
    log.push_back(label);
}

} // namespace

suite<"server/server-wiring"> server_wiring_tests = [] {
    "built-in wiring registers through effects and unloads without leaks"_test =
        [] {
            service_registry registry;
            std::vector<std::string> log{};
            server_wiring wiring{};
            wiring.console = [&log](std::string_view line) {
                record_calls(log, "console:" + std::string{line});
            };
            wiring.session_join = [&log](const net::player_identity &value) {
                record_calls(log, "join", value.connection);
            };
            wiring.session_leave = [&log](const net::player_identity &value) {
                record_calls(log, "leave", value.connection);
            };
            wiring.external_join = [&log](const net::player_identity &value) {
                record_calls(log, "external.join", value.connection);
            };
            wiring.external_leave = [&log](const net::player_identity &value) {
                record_calls(log, "external.leave", value.connection);
            };
            wiring.broadcast_join = [&log](const net::player_identity &value) {
                record_calls(log, "broadcast.join", value.connection);
            };
            wiring.broadcast_leave = [&log](const net::player_identity &value) {
                record_calls(log, "broadcast.leave", value.connection);
            };
            wiring.broadcast_attack = [&log](const net::attack_event &event) {
                record_calls(log, "attack",
                             static_cast<std::uint64_t>(event.target_entity));
            };
            wiring.broadcast_animation = [&log](std::uint64_t connection,
                                                std::int8_t action) {
                record_calls(log, "animation",
                             connection * 16U +
                                 static_cast<std::uint64_t>(action));
            };
            wiring.broadcast_play_ready =
                [&log](const net::player_identity &value) {
                    record_calls(log, "play_ready", value.connection);
                };
            wiring.broadcast_respawn = [&log](std::uint64_t connection) {
                record_calls(log, "respawn", connection);
            };
            wiring.broadcast_tick = [&log]() {
                record_calls(log, "broadcast.tick");
            };
            wiring.publish_world_state = [&log]() {
                record_calls(log, "world.publish");
            };
            wiring.broadcast_world_time = [&log]() {
                record_calls(log, "world.time");
            };
            wiring.attach_chunks = [&log]() -> status {
                record_calls(log, "chunks.attach");
                return status_ok();
            };
            wiring.detach_chunks = [&log]() {
                record_calls(log, "chunks.detach");
            };
            wiring.tick_chunks = [&log](std::uint64_t tick_start_ns) {
                record_calls(log, "chunks.tick", tick_start_ns);
            };

            net::command_bridge bridge{};
            bridge.tree = [](const net::player_identity &) {
                return std::shared_ptr<const net::command_tree>{};
            };
            bridge.execute = [&log](const net::player_identity &,
                                    std::string_view input) {
                record_calls(log, "command:" + std::string{input});
                return net::command_feedback{.handled = true};
            };
            bridge.suggest = [](const net::player_identity &, std::string_view,
                                std::int32_t) {
                return net::suggestion_result{};
            };
            bridge.revision = []() -> std::uint64_t { return 7ULL; };
            const builtin_server_providers providers{
                .status =
                    [](const net::status_request_context &context) {
                        net::status_info info{};
                        info.description = "Wired MOTD";
                        info.online_players = context.online_players;
                        return info;
                    },
                .tab =
                    [](const net::player_identity &) {
                        return net::tab_view{.header = "head",
                                             .footer = "foot"};
                    },
                .encode_tab = [](std::string_view header,
                                 std::string_view footer)
                    -> result<std::vector<std::byte>> {
                    if (header.empty() || footer.empty()) {
                        return std::unexpected{make_error(
                            error_code::invalid_argument, "empty tab view")};
                    }
                    return std::vector<std::byte>{};
                },
                .commands = bridge,
            };
            composition_scope composed{registry};

            expect(mount_builtin_server_submods(composed, wiring, providers)
                       .has_value());
            expect(composed.activate().has_value());
            // The chunk submod is mounted after the listener starts in the
            // runtime; the test follows the same two-step activation.
            expect(wiring.attach_chunks != nullptr);
            expect(composed.root().effect_snapshot().size() == 18U);
            expect(mount_builtin_chunk_streaming_submod(composed, wiring)
                       .has_value());
            expect(composed.activate().has_value());
            expect(log == std::vector<std::string>{"chunks.attach"});
            expect(composed.root().effect_snapshot().size() == 20U);
            expect(has_effect(
                composed, "command:refrain.server.vanilla:console:console"));
            expect(has_effect(composed, "session-observer:refrain.server."
                                        "vanilla:session:session.join"));
            expect(has_effect(
                composed,
                "tick-hook:refrain.server.vanilla:broadcast:broadcast.tick"));
            expect(has_effect(
                composed,
                "listener:refrain.server.vanilla:broadcast:broadcast.attack"));
            expect(has_effect(composed, "provider-slot:refrain.server.vanilla:"
                                        "status:refrain:session.status"));
            expect(has_effect(
                composed,
                "tick-hook:refrain.server.vanilla:chunks:chunk.tick"));
            expect(has_effect(
                composed,
                "listener:refrain.server.vanilla:chunks:chunk.stream"));
            expect(has_effect(composed, "provider-slot:refrain.server.vanilla:"
                                        "commands:network.command-bridge"));

            // Direct registration slots are live.
            expect(!wiring.status.empty());
            expect(!wiring.tab.empty());
            expect(!wiring.encode_tab.empty());
            expect(!wiring.commands.empty());
            const net::status_request_context status_context{.online_players =
                                                                 3};
            const auto status_provider{wiring.status.load()};
            expect(status_provider != nullptr);
            if (status_provider != nullptr) {
                expect((*status_provider)(status_context).description ==
                       "Wired MOTD");
                expect((*status_provider)(status_context).online_players == 3);
            }
            const auto tab_provider{wiring.tab.load()};
            expect(tab_provider != nullptr);
            if (tab_provider != nullptr) {
                expect((*tab_provider)(identity(7)).header == "head");
            }
            const auto bridge_snapshot{wiring.commands.load()};
            expect(bridge_snapshot != nullptr);
            if (bridge_snapshot != nullptr) {
                expect(bridge_snapshot->revision() == 7U);
            }

            log.clear();
            expect(composed.root()
                       .dispatch_command("console", "help")
                       .has_value());
            const auto player{identity(7)};
            dispatch_payload payload{.number = 7, .context = &player};
            expect(composed.root()
                       .dispatch_session_observer(
                           server_wiring_events::session_join, payload)
                       .has_value());
            expect(log == std::vector<std::string>{"console:help", "join:7",
                                                   "broadcast.join:7",
                                                   "external.join:7"});
            log.clear();
            expect(composed.root()
                       .dispatch_session_observer(
                           server_wiring_events::session_leave, payload)
                       .has_value());
            expect(log == std::vector<std::string>{"leave:7",
                                                   "broadcast.leave:7",
                                                   "external.leave:7"});

            const auto command_bridge{wiring.commands.load()};
            expect(command_bridge != nullptr);
            if (command_bridge != nullptr) {
                expect(command_bridge->execute(player, "say hi").handled);
                expect(log.back() == "command:say hi");
            }

            log.clear();
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::broadcast_tick)
                       .has_value());
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::world_publish)
                       .has_value());
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::world_time,
                                           {.number = 19})
                       .has_value());
            expect(log ==
                   std::vector<std::string>{"broadcast.tick", "world.publish"});
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::world_time,
                                           {.number = 20})
                       .has_value());
            expect(log.back() == "world.time");
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::chunk_tick,
                                           {.number = 1234})
                       .has_value());
            expect(log.back() == "chunks.tick:1234");

            log.clear();
            net::attack_event attack{.connection = 7, .target_entity = 42};
            expect(composed.root()
                       .dispatch(server_wiring_events::broadcast_attack,
                                 dispatch_mode::emit, {.context = &attack})
                       .has_value());
            expect(composed.root()
                       .dispatch(server_wiring_events::broadcast_animation,
                                 dispatch_mode::emit,
                                 {.number = 5, .detail = 1})
                       .has_value());
            expect(composed.root()
                       .dispatch(server_wiring_events::broadcast_play_ready,
                                 dispatch_mode::emit, {.context = &player})
                       .has_value());
            expect(composed.root()
                       .dispatch(server_wiring_events::broadcast_respawn,
                                 dispatch_mode::emit, {.number = 7})
                       .has_value());
            expect(log == std::vector<std::string>{"attack:42", "animation:81",
                                                   "play_ready:7",
                                                   "respawn:7"});

            // Stopping the broadcast submod removes every listener and tick
            // hook it registered while the session and console submods stay
            // live.
            auto report{
                composed.activations().stop(builtin_server_submod::broadcast)};
            expect(report.ok());
            expect(!has_owner(composed, builtin_server_submod::broadcast));
            log.clear();
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::broadcast_tick)
                       .has_value());
            expect(composed.root()
                       .dispatch(server_wiring_events::broadcast_attack,
                                 dispatch_mode::emit, {.context = &attack})
                       .has_value());
            expect(composed.root()
                       .dispatch_session_observer(
                           server_wiring_events::session_join, payload)
                       .has_value());
            expect(log ==
                   std::vector<std::string>{"join:7", "external.join:7"});
            expect(composed.activate().has_value());
            expect(has_owner(composed, builtin_server_submod::broadcast));
            expect(composed.root().effect_snapshot().size() == 20U);
            log.clear();
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::broadcast_tick)
                       .has_value());
            expect(log == std::vector<std::string>{"broadcast.tick"});

            // Stopping chunk streaming detaches the streamer and removes its
            // tick hook; re-applying attaches once again.
            log.clear();
            report = composed.activations().stop(builtin_server_submod::chunks);
            expect(report.ok());
            expect(log == std::vector<std::string>{"chunks.detach"});
            expect(!has_owner(composed, builtin_server_submod::chunks));
            log.clear();
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::chunk_tick,
                                           {.number = 99})
                       .has_value());
            expect(log.empty());
            expect(composed.activate().has_value());
            expect(log == std::vector<std::string>{"chunks.attach"});
            expect(composed.root().effect_snapshot().size() == 20U);

            // Stopping the provider and command submods restores the wiring
            // slots to empty; the runtime trampolines then reach no provider.
            for (const auto id :
                 {builtin_server_submod::status, builtin_server_submod::tab,
                  builtin_server_submod::commands}) {
                const auto stopped{composed.activations().stop(id)};
                expect(stopped.ok());
            }
            expect(wiring.status.empty());
            expect(wiring.tab.empty());
            expect(wiring.encode_tab.empty());
            expect(wiring.commands.empty());
            expect(!has_owner(composed, builtin_server_submod::status));
            expect(!has_owner(composed, builtin_server_submod::tab));
            expect(!has_owner(composed, builtin_server_submod::commands));

            // Console and session unload too: no effect remains at all.
            for (const auto id : {builtin_server_submod::console,
                                  builtin_server_submod::session}) {
                const auto stopped{composed.activations().stop(id)};
                expect(stopped.ok());
            }
            expect(composed.root().effect_snapshot().size() == 11U);
            expect(composed.activations()
                       .stop(builtin_server_submod::broadcast)
                       .ok());
            expect(composed.activations()
                       .stop(builtin_server_submod::chunks)
                       .ok());
            expect(composed.root().effect_snapshot().empty());
            log.clear();
            const auto missing_console{
                composed.root().dispatch_command("console", "help")};
            expect(!missing_console.has_value());
            if (!missing_console) {
                expect(missing_console.error().code == error_code::not_found);
            }
            expect(composed.root()
                       .dispatch_session_observer(
                           server_wiring_events::session_join, payload)
                       .has_value());
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::broadcast_tick)
                       .has_value());
            expect(log.empty());

            // Re-activating the stopped submods restores every registration
            // once, without duplicating an effect.
            expect(composed.activate().has_value());
            expect(composed.root().effect_snapshot().size() == 20U);
            log.clear();
            expect(composed.root()
                       .dispatch_command("console", "help")
                       .has_value());
            expect(composed.root()
                       .dispatch_session_observer(
                           server_wiring_events::session_join, payload)
                       .has_value());
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::broadcast_tick)
                       .has_value());
            expect(composed.root()
                       .dispatch_tick_hook(server_wiring_events::chunk_tick,
                                           {.number = 5})
                       .has_value());
            expect(log == std::vector<std::string>{
                              "console:help", "join:7", "broadcast.join:7",
                              "external.join:7", "broadcast.tick",
                              "chunks.tick:5"});
        };

    "scope shutdown unwinds built-in effects and clears every wiring slot"_test =
        [] {
            service_registry registry;
            server_wiring wiring{};
            int attach_calls{0};
            int detach_calls{0};
            {
                composition_scope composed{registry};
                wiring.attach_chunks = [&attach_calls]() -> status {
                    ++attach_calls;
                    return status_ok();
                };
                wiring.detach_chunks = [&detach_calls]() { ++detach_calls; };
                builtin_server_providers providers{};
                providers.status = [](const net::status_request_context &) {
                    return net::status_info{};
                };
                expect(mount_builtin_server_submods(composed, wiring, providers)
                           .has_value());
                expect(mount_builtin_chunk_streaming_submod(composed, wiring)
                           .has_value());
                expect(composed.activate().has_value());
                expect(attach_calls == 1);
                expect(!wiring.status.empty());
                expect(wiring.attach_chunks != nullptr);
            }
            expect(detach_calls == 1);
            expect(wiring.status.empty());
            expect(wiring.tab.empty());
            expect(wiring.encode_tab.empty());
            expect(wiring.commands.empty());
        };

    "unloading a probe submod drops its listener, tick hook and schedule"_test =
        [] {
            service_registry registry;
            std::vector<std::string> log{};
            const std::string owner{"refrain.server.vanilla:probe"};
            composition_scope composed{registry};
            auto mounted{composed.mount_builtin(submod_descriptor{
                .id = owner,
                .mod_id = std::string{builtin_server_submod::mod_id},
                .apply = [&log, &owner](scope &frame,
                                        std::string_view) -> status {
                    const auto handler{
                        [&log](dispatch_payload &,
                               std::function<status()>) -> status {
                            record_calls(log, "probe");
                            return status_ok();
                        }};
                    auto event{frame.register_listener(
                        "probe.event", dispatch_mode::emit, 0, handler, owner)};
                    if (!event) {
                        return std::unexpected{*event.failure()};
                    }
                    if (auto retained{frame.retain(std::move(event))};
                        !retained) {
                        return retained;
                    }
                    auto hook{frame.register_tick_hook("probe.tick", 0, handler,
                                                       owner)};
                    if (!hook) {
                        return std::unexpected{*hook.failure()};
                    }
                    if (auto retained{frame.retain(std::move(hook))};
                        !retained) {
                        return retained;
                    }
                    auto schedule{frame.register_schedule(
                        "probe.schedule", std::chrono::milliseconds{50},
                        handler, owner)};
                    if (!schedule) {
                        return std::unexpected{*schedule.failure()};
                    }
                    if (auto retained{frame.retain(std::move(schedule))};
                        !retained) {
                        return retained;
                    }
                    auto command{frame.register_command(
                        "probe",
                        [&log](std::string_view) -> status {
                            record_calls(log, "probe.command");
                            return status_ok();
                        },
                        owner)};
                    if (!command) {
                        return std::unexpected{*command.failure()};
                    }
                    if (auto retained{frame.retain(std::move(command))};
                        !retained) {
                        return retained;
                    }
                    auto slot{frame.effect(
                        [&log]() -> status {
                            record_calls(log, "probe.dispose");
                            return status_ok();
                        },
                        registration_kind::provider_slot, "probe.slot", owner)};
                    if (!slot) {
                        return std::unexpected{*slot.failure()};
                    }
                    return frame.retain(std::move(slot));
                },
            })};
            expect(mounted.has_value());
            expect(composed.activate().has_value());
            expect(composed.root().effect_snapshot().size() == 5U);
            log.clear();
            auto dispatch_all = [&composed](bool command_live) {
                auto event{composed.root().dispatch("probe.event",
                                                    dispatch_mode::emit)};
                auto hook{composed.root().dispatch_tick_hook("probe.tick")};
                auto schedule{
                    composed.root().dispatch_schedule("probe.schedule")};
                auto command{composed.root().dispatch_command("probe", "line")};
                expect(event.has_value());
                expect(hook.has_value());
                expect(schedule.has_value());
                if (command_live) {
                    expect(command.has_value());
                } else {
                    expect(!command.has_value());
                    if (!command) {
                        expect(command.error().code == error_code::not_found);
                    }
                }
            };
            dispatch_all(true);
            expect(log == std::vector<std::string>{"probe", "probe", "probe",
                                                   "probe.command"});
            const auto report{composed.activations().stop(owner)};
            expect(report.ok());
            expect(log.back() == "probe.dispose");
            expect(composed.root().effect_snapshot().empty());
            log.clear();
            dispatch_all(false);
            expect(log.empty());
            expect(composed.activate().has_value());
            expect(composed.root().effect_snapshot().size() == 5U);
            log.clear();
            dispatch_all(true);
            expect(log == std::vector<std::string>{"probe", "probe", "probe",
                                                   "probe.command"});
        };

    "reloading on a provider replacement rebuilds dependents in order"_test =
        [] {
            service_registry registry;
            expect(install_provider(registry, "refrain:session.status",
                                    "status@1", "1.0.0", "main") == 1U);
            expect(install_provider(registry, "com.example:derived",
                                    "derived@1") == 1U);
            std::vector<std::string> log{};
            server_wiring wiring{};
            composition_scope composed{registry};
            expect(composed.root()
                       .bind_current("refrain:session.status",
                                     contracts::composition_kind::instanced,
                                     "main", "^1.0.0")
                       .has_value());
            expect(composed.root()
                       .bind_current("com.example:derived",
                                     contracts::composition_kind::exclusive)
                       .has_value());
            builtin_server_providers providers{};
            providers.status = [](const net::status_request_context &) {
                return net::status_info{};
            };
            providers.status_instance = "main";
            expect(mount_builtin_server_submods(composed, wiring, providers)
                       .has_value());
            expect(
                composed
                    .mount_submods(std::vector<submod_descriptor>{
                        submod_descriptor{
                            .id = "com.example.provider",
                            .mod_id = "com.example.provider",
                            .required = {service_requirement{
                                .service = "refrain:session.status",
                                .version_range = "^1.0.0",
                                .mode = contracts::composition_kind::instanced,
                                .instance = "main",
                            }},
                            .provides = {"com.example:derived"},
                            .apply = [&log](scope &frame,
                                            std::string_view) -> status {
                                auto effect{frame.effect(
                                    [&log]() -> status {
                                        record_calls(log, "provider.dispose");
                                        return status_ok();
                                    },
                                    registration_kind::listener, "provider",
                                    "com.example.provider")};
                                if (!effect) {
                                    return std::unexpected{*effect.failure()};
                                }
                                return frame.retain(std::move(effect));
                            },
                        },
                        submod_descriptor{
                            .id = "com.example.dependent",
                            .mod_id = "com.example.dependent",
                            .required = {service_requirement{
                                .service = "com.example:derived",
                                .version_range = "^1.0.0",
                                .mode = contracts::composition_kind::exclusive,
                            }},
                            .apply = [&log](scope &frame,
                                            std::string_view) -> status {
                                auto effect{frame.effect(
                                    [&log]() -> status {
                                        record_calls(log, "dependent.dispose");
                                        return status_ok();
                                    },
                                    registration_kind::listener, "dependent",
                                    "com.example.dependent")};
                                if (!effect) {
                                    return std::unexpected{*effect.failure()};
                                }
                                return frame.retain(std::move(effect));
                            },
                        },
                    })
                    .has_value());
            expect(composed.activate().has_value());
            expect(composed.root().effect_snapshot().size() == 17U);
            expect(log.empty());

            // A replaced provider rebuilds its direct consumer, the submod
            // that provides the derived service and the dependent submod in
            // one epoch.
            expect(install_provider(registry, "refrain:session.status",
                                    "status@2", "1.0.0", "main") == 2U);
            const auto report{composed.commit_epoch(registry.epoch())};
            expect(report.published);
            expect(report.errors.empty());
            expect(report.quarantined.empty());
            expect(report.stopped ==
                   std::vector<std::string>{"refrain.server.vanilla:status",
                                            "com.example.dependent",
                                            "com.example.provider"});
            expect(report.reapplied ==
                   std::vector<std::string>{"com.example.provider",
                                            "com.example.dependent",
                                            "refrain.server.vanilla:status"});
            expect(log == std::vector<std::string>{"dependent.dispose",
                                                   "provider.dispose"});
            expect(
                composed.activations().find("com.example.provider")->state() ==
                activation_state::active);
            expect(
                composed.activations().find("com.example.dependent")->state() ==
                activation_state::active);
            expect(composed.activations()
                       .find("refrain.server.vanilla:status")
                       ->state() == activation_state::active);
            expect(composed.root().effect_snapshot().size() == 17U);

            // The snapshot fixes the deterministic stop and re-apply order.
            const auto snapshot{composed.snapshot()};
            expect(snapshot.find("activation-order: com.example.provider, "
                                 "com.example.dependent, "
                                 "refrain.server.vanilla:broadcast") == 0U);
            expect(snapshot.find("refrain.server.vanilla:status:stopped "
                                 "com.example.dependent:stopped "
                                 "com.example.provider:stopped "
                                 "com.example.provider:rebuilding "
                                 "com.example.provider:active "
                                 "com.example.dependent:rebuilding "
                                 "com.example.dependent:active "
                                 "refrain.server.vanilla:status:rebuilding "
                                 "refrain.server.vanilla:status:active") !=
                   std::string::npos);
            expect(snapshot.find("disposals: provider-slot:refrain.server."
                                 "vanilla:status:refrain:session.status "
                                 "listener:com.example.dependent:dependent "
                                 "listener:com.example.provider:provider") !=
                   std::string::npos);
        };

    "a replaced status provider is exposed through wiring while concurrent "
    "submod reloads read immutable snapshots"_test = [] {
        fake_status_provider first{"status one", 20};
        fake_status_provider second{"status two", 40};
        mod::provider_api first_api{
            .vtable = &fake_status_vtable,
            .self = &first,
            .abi_major = 1,
        };
        mod::provider_api second_api{
            .vtable = &fake_status_vtable,
            .self = &second,
            .abi_major = 1,
        };
        service_registry registry;
        const auto stage =
            [&registry](mod::provider_api &api,
                        std::string_view provider_id) -> std::uint64_t {
            auto serial{registry.add_staged_provider(
                provider_info{.service = std::string{"refrain:session.status"},
                              .id = std::string{provider_id},
                              .version = std::string{"1.0.0"},
                              .instance = &api,
                              .source = "test"})};
            expect(serial.has_value());
            if (!serial) {
                return 0;
            }
            expect(
                registry.stage_active(*serial, "refrain:session.status", "main")
                    .has_value());
            expect(registry.commit_epoch().has_value());
            auto generation{
                registry.generation("refrain:session.status", "main")};
            expect(generation.has_value());
            return generation.value_or(0);
        };
        expect(stage(first_api, "status@1") == 1U);

        server_wiring wiring{};
        composition_scope composed{registry};
        expect(composed.root()
                   .bind_current("refrain:session.status",
                                 contracts::composition_kind::instanced, "main",
                                 "^1.0.0")
                   .has_value());
        auto cache{std::make_shared<mod::provider_cache>(
            registry, "refrain:session.status", "main")};
        builtin_server_providers providers{};
        providers.status =
            [cache](const net::status_request_context &) -> net::status_info {
            net::status_info info{};
            const auto table{cache->current()};
            if (table == nullptr) {
                info.description = "no provider";
                return info;
            }
            const services::session_status::provider provider{
                *static_cast<const refrain_services_session_status_vtable *>(
                    table->vtable),
                table->self};
            auto request{services::session_status::make_status_request()};
            auto view{services::session_status::make_status_view()};
            if (provider.status(request, view)) {
                info.description =
                    std::string{contracts::as_string_view(view.description)};
                info.online_players =
                    static_cast<std::int32_t>(view.online_players);
                info.max_players = static_cast<std::int32_t>(view.max_players);
            }
            return info;
        };
        providers.tab = [](const net::player_identity &) {
            return net::tab_view{.header = "tab", .footer = "foot"};
        };
        providers.encode_tab =
            [](std::string_view,
               std::string_view) -> result<std::vector<std::byte>> {
            return std::vector<std::byte>{};
        };
        providers.status_instance = "main";
        net::command_bridge bridge{};
        bridge.execute = [](const net::player_identity &, std::string_view) {
            return net::command_feedback{.handled = true};
        };
        bridge.revision = []() -> std::uint64_t { return 1ULL; };
        providers.commands = bridge;
        expect(mount_builtin_server_submods(composed, wiring, providers)
                   .has_value());
        expect(composed.activate().has_value());
        const auto read_status = [&wiring]() -> net::status_info {
            const auto provider{wiring.status.load()};
            if (provider == nullptr) {
                return {};
            }
            return (*provider)(
                net::status_request_context{.online_players = 1});
        };
        expect(read_status().description == "status one");
        expect(read_status().max_players == 20);

        expect(stage(second_api, "status@2") == 2U);
        const auto report{composed.commit_epoch(registry.epoch())};
        expect(report.published);
        expect(cache->refresh());
        expect(read_status().description == "status two");
        expect(read_status().max_players == 40);

        // Concurrent status/tab/command reads run while the corresponding
        // submods are stopped and re-applied. Each reader holds its own
        // immutable snapshot, so a replacement or stop never races the call.
        std::atomic<bool> done{false};
        std::atomic<bool> bad{false};
        std::thread reader{[&] {
            while (!done.load(std::memory_order_acquire)) {
                if (const auto provider{wiring.status.load()};
                    provider != nullptr) {
                    const auto info{(*provider)(net::status_request_context{})};
                    if (info.description != "status one" &&
                        info.description != "status two") {
                        bad.store(true, std::memory_order_relaxed);
                    }
                }
                if (const auto tab{wiring.tab.load()}; tab != nullptr) {
                    if ((*tab)(identity(1)).header != "tab") {
                        bad.store(true, std::memory_order_relaxed);
                    }
                }
                if (const auto commands{wiring.commands.load()};
                    commands != nullptr && commands->execute) {
                    if (!commands->execute(identity(1), "say hi").handled) {
                        bad.store(true, std::memory_order_relaxed);
                    }
                }
            }
        }};
        for (int round{0}; round < 64; ++round) {
            for (const auto id :
                 {builtin_server_submod::status, builtin_server_submod::tab,
                  builtin_server_submod::commands}) {
                const auto stopped{composed.activations().stop(id)};
                expect(stopped.ok());
                expect(composed.activate().has_value());
            }
        }
        done.store(true, std::memory_order_release);
        reader.join();
        expect(!bad.load(std::memory_order_relaxed));
        expect(read_status().description == "status two");
    };
};
