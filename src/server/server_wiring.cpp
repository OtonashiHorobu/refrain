// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/server_wiring.hpp>

#include <refrain/app/composition_scope.hpp>
#include <refrain/contracts/abi.hpp>
#include <refrain/core/config.hpp>

#include <montage/effect.hpp>
#include <montage/scope.hpp>
#include <montage/submod.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include <fmt/format.h>

namespace refrain::server {

namespace {

using app::composition_scope;

/// Retain one effect handle in the activation's apply frame. A failed
/// registration carries its error value instead of installing a disposer.
[[nodiscard]] auto retain_effect(montage::scope &frame,
                                 montage::registration handle) -> status {
    if (!handle) {
        return std::unexpected{*handle.failure()};
    }
    return frame.retain(std::move(handle));
}

[[nodiscard]] auto
add_session_observer(montage::scope &frame, std::string_view key, int priority,
                     std::string_view owner, montage::dispatch_handler handler)
    -> status {
    return retain_effect(frame, frame.register_session_observer(
                                    key, priority, std::move(handler), owner));
}

[[nodiscard]] auto add_tick_hook(montage::scope &frame, std::string_view phase,
                                 int priority, std::string_view owner,
                                 montage::dispatch_handler handler) -> status {
    return retain_effect(
        frame,
        frame.register_tick_hook(phase, priority, std::move(handler), owner));
}

[[nodiscard]] auto add_listener(montage::scope &frame, std::string_view event,
                                int priority, std::string_view owner,
                                montage::dispatch_handler handler) -> status {
    return retain_effect(
        frame, frame.register_listener(event, montage::dispatch_mode::emit,
                                       priority, std::move(handler), owner));
}

/// Install one value into a provider slot and register the effect that
/// restores the previous snapshot when the activation stops. The new snapshot
/// is published before the effect handle returns so call sites see it as soon
/// as apply succeeds; a reader that already loaded the previous snapshot keeps
/// it alive until its call completes.
template <typename Slot>
[[nodiscard]] auto
install_provider_slot(montage::scope &frame, provider_slot<Slot> &slot,
                      Slot value, montage::registration_kind kind,
                      std::string_view key, std::string_view owner) -> status {
    auto previous{slot.load()};
    auto registered{frame.effect(
        [&slot, previous]() -> status {
            slot.restore(previous);
            return status_ok();
        },
        kind, key, owner)};
    if (!registered) {
        return std::unexpected{*registered.failure()};
    }
    slot.publish(std::move(value));
    return retain_effect(frame, std::move(registered));
}

[[nodiscard]] auto has_bridge(const net::command_bridge &bridge) noexcept
    -> bool {
    return static_cast<bool>(bridge.tree) ||
           static_cast<bool>(bridge.execute) ||
           static_cast<bool>(bridge.suggest) ||
           static_cast<bool>(bridge.revision);
}

[[nodiscard]] auto identity_of(montage::dispatch_payload &payload)
    -> const net::player_identity * {
    return static_cast<const net::player_identity *>(payload.context);
}

[[nodiscard]] auto optional_requirement(std::string_view service,
                                        std::string_view instance = {})
    -> montage::service_requirement {
    return montage::service_requirement{
        .service = std::string{service},
        .version_range = std::string{"^1.0.0"},
        .mode = refrain::contracts::composition_kind::instanced,
        .instance = std::string{instance},
        .optional = true,
    };
}

[[nodiscard]] auto parse_submod_config(std::string_view text,
                                       std::string_view id)
    -> result<std::optional<core::config::document>> {
    if (text.empty()) {
        return std::optional<core::config::document>{};
    }
    auto parsed{core::config::document::parse_text(
        text, fmt::format("submod '{}' configuration", id))};
    if (!parsed) {
        auto failure{std::move(parsed.error())};
        failure.message = fmt::format("submod '{}': {}", id, failure.message);
        return std::unexpected{std::move(failure)};
    }
    return std::optional<core::config::document>{std::move(*parsed)};
}

[[nodiscard]] auto
config_bool(const std::optional<core::config::document> &config,
            std::string_view id, std::string_view key, bool fallback)
    -> result<bool> {
    const auto path{std::span<const std::string_view>{&key, 1}};
    if (!config.has_value() || !config->contains_at(path)) {
        return fallback;
    }
    if (config->kind_at(path) != core::config::value_kind::boolean) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("submod '{}': {} must be a boolean", id, key))};
    }
    return config->get_bool(key, fallback);
}

[[nodiscard]] auto
config_positive_u32(const std::optional<core::config::document> &config,
                    std::string_view id, std::string_view key,
                    std::uint32_t fallback) -> result<std::uint32_t> {
    const auto path{std::span<const std::string_view>{&key, 1}};
    if (!config.has_value() || !config->contains_at(path)) {
        return fallback;
    }
    if (config->kind_at(path) != core::config::value_kind::integer) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("submod '{}': {} must be an integer", id, key))};
    }
    const auto value{
        config->get_int64(key, static_cast<std::int64_t>(fallback))};
    if (value <= 0 || value > 4294967295LL) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("submod '{}': {} must be a positive 32-bit integer", id,
                        key))};
    }
    return static_cast<std::uint32_t>(value);
}

} // namespace

auto mount_builtin_server_submods(composition_scope &composed,
                                  server_wiring &wiring,
                                  builtin_server_providers providers)
    -> status {
    {
        auto apply = [&wiring](montage::scope &frame,
                               std::string_view config) -> status {
            constexpr auto owner{builtin_server_submod::console};
            auto parsed{parse_submod_config(config, owner)};
            if (!parsed) {
                return std::unexpected{std::move(parsed.error())};
            }
            auto register_command{
                config_bool(*parsed, owner, "register_command", true)};
            if (!register_command) {
                return std::unexpected{std::move(register_command.error())};
            }
            if (!*register_command) {
                return status_ok();
            }
            return retain_effect(
                frame, frame.register_command(
                           "console",
                           [&wiring](std::string_view line) -> status {
                               if (wiring.console) {
                                   wiring.console(line);
                               }
                               return status_ok();
                           },
                           owner));
        };
        if (auto mounted{composed.mount_builtin(montage::submod_descriptor{
                .id = std::string{builtin_server_submod::console},
                .mod_id = std::string{builtin_server_submod::mod_id},
                .apply = std::move(apply)})};
            !mounted) {
            return mounted;
        }
    }
    {
        const auto lifecycle_instance{providers.lifecycle_instance};
        auto apply = [&wiring](montage::scope &frame,
                               std::string_view config) -> status {
            constexpr auto owner{builtin_server_submod::session};
            auto parsed{parse_submod_config(config, owner)};
            if (!parsed) {
                return std::unexpected{std::move(parsed.error())};
            }
            auto join_events{config_bool(*parsed, owner, "join_events", true)};
            if (!join_events) {
                return std::unexpected{std::move(join_events.error())};
            }
            auto leave_events{
                config_bool(*parsed, owner, "leave_events", true)};
            if (!leave_events) {
                return std::unexpected{std::move(leave_events.error())};
            }
            if (*join_events) {
                auto result{add_session_observer(
                    frame, server_wiring_events::session_join, 10, owner,
                    [&wiring](montage::dispatch_payload &payload,
                              std::function<refrain::status()>) -> status {
                        if (const auto *identity{identity_of(payload)};
                            identity != nullptr && wiring.session_join) {
                            wiring.session_join(*identity);
                        }
                        return status_ok();
                    })};
                if (!result) {
                    return result;
                }
                result = add_session_observer(
                    frame, server_wiring_events::session_join, -10, owner,
                    [&wiring](montage::dispatch_payload &payload,
                              std::function<refrain::status()>) -> status {
                        if (const auto *identity{identity_of(payload)};
                            identity != nullptr && wiring.external_join) {
                            wiring.external_join(*identity);
                        }
                        return status_ok();
                    });
                if (!result) {
                    return result;
                }
            }
            if (*leave_events) {
                auto result{add_session_observer(
                    frame, server_wiring_events::session_leave, 10, owner,
                    [&wiring](montage::dispatch_payload &payload,
                              std::function<refrain::status()>) -> status {
                        if (const auto *identity{identity_of(payload)};
                            identity != nullptr && wiring.session_leave) {
                            wiring.session_leave(*identity);
                        }
                        return status_ok();
                    })};
                if (!result) {
                    return result;
                }
                result = add_session_observer(
                    frame, server_wiring_events::session_leave, -10, owner,
                    [&wiring](montage::dispatch_payload &payload,
                              std::function<refrain::status()>) -> status {
                        if (const auto *identity{identity_of(payload)};
                            identity != nullptr && wiring.external_leave) {
                            wiring.external_leave(*identity);
                        }
                        return status_ok();
                    });
                if (!result) {
                    return result;
                }
            }
            return status_ok();
        };
        if (auto mounted{composed.mount_builtin(montage::submod_descriptor{
                .id = std::string{builtin_server_submod::session},
                .mod_id = std::string{builtin_server_submod::mod_id},
                .required = {optional_requirement(
                    builtin_server_submod::session_lifecycle_service,
                    lifecycle_instance)},
                .apply = std::move(apply)})};
            !mounted) {
            return mounted;
        }
    }
    {
        const auto status_instance{providers.status_instance};
        auto apply = [&wiring, provider = providers.status](
                         montage::scope &frame,
                         std::string_view config) -> status {
            constexpr auto owner{builtin_server_submod::status};
            auto parsed{parse_submod_config(config, owner)};
            if (!parsed) {
                return std::unexpected{std::move(parsed.error())};
            }
            auto provider_slot{
                config_bool(*parsed, owner, "provider_slot", true)};
            if (!provider_slot) {
                return std::unexpected{std::move(provider_slot.error())};
            }
            if (!provider || !*provider_slot) {
                return status_ok();
            }
            return install_provider_slot(
                frame, wiring.status, provider,
                montage::registration_kind::provider_slot,
                builtin_server_submod::session_status_service, owner);
        };
        if (auto mounted{composed.mount_builtin(montage::submod_descriptor{
                .id = std::string{builtin_server_submod::status},
                .mod_id = std::string{builtin_server_submod::mod_id},
                .required = {optional_requirement(
                    builtin_server_submod::session_status_service,
                    status_instance)},
                .apply = std::move(apply)})};
            !mounted) {
            return mounted;
        }
    }
    {
        const auto tab_instance{providers.tab_instance};
        auto apply =
            [&wiring, provider = providers.tab, encoder = providers.encode_tab](
                montage::scope &frame, std::string_view config) -> status {
            constexpr auto owner{builtin_server_submod::tab};
            auto parsed{parse_submod_config(config, owner)};
            if (!parsed) {
                return std::unexpected{std::move(parsed.error())};
            }
            auto provider_slot{
                config_bool(*parsed, owner, "provider_slot", true)};
            if (!provider_slot) {
                return std::unexpected{std::move(provider_slot.error())};
            }
            auto encoder_slot{
                config_bool(*parsed, owner, "encoder_slot", true)};
            if (!encoder_slot) {
                return std::unexpected{std::move(encoder_slot.error())};
            }
            if (provider && *provider_slot) {
                auto installed{install_provider_slot(
                    frame, wiring.tab, provider,
                    montage::registration_kind::provider_slot,
                    builtin_server_submod::session_tab_service, owner)};
                if (!installed) {
                    return installed;
                }
            }
            if (encoder && *encoder_slot) {
                auto installed{install_provider_slot(
                    frame, wiring.encode_tab, encoder,
                    montage::registration_kind::provider_slot,
                    "refrain:net.protocol.tab_codec", owner)};
                if (!installed) {
                    return installed;
                }
            }
            return status_ok();
        };
        if (auto mounted{composed.mount_builtin(montage::submod_descriptor{
                .id = std::string{builtin_server_submod::tab},
                .mod_id = std::string{builtin_server_submod::mod_id},
                .required = {optional_requirement(
                    builtin_server_submod::session_tab_service, tab_instance)},
                .apply = std::move(apply)})};
            !mounted) {
            return mounted;
        }
    }
    {
        auto apply = [&wiring](montage::scope &frame,
                               std::string_view config) -> status {
            constexpr auto owner{builtin_server_submod::broadcast};
            auto parsed{parse_submod_config(config, owner)};
            if (!parsed) {
                return std::unexpected{std::move(parsed.error())};
            }
            auto interval{config_positive_u32(*parsed, owner,
                                              "world_time_interval_ticks", 20)};
            if (!interval) {
                return std::unexpected{std::move(interval.error())};
            }
            const auto world_time_interval{
                static_cast<std::int64_t>(*interval)};
            auto result{add_tick_hook(
                frame, server_wiring_events::broadcast_tick, 0, owner,
                [&wiring](montage::dispatch_payload &,
                          std::function<refrain::status()>) -> status {
                    if (wiring.broadcast_tick) {
                        wiring.broadcast_tick();
                    }
                    return status_ok();
                })};
            if (!result) {
                return result;
            }
            result = add_tick_hook(
                frame, server_wiring_events::world_publish, 0, owner,
                [&wiring](montage::dispatch_payload &,
                          std::function<refrain::status()>) -> status {
                    if (wiring.publish_world_state) {
                        wiring.publish_world_state();
                    }
                    return status_ok();
                });
            if (!result) {
                return result;
            }
            result = add_tick_hook(
                frame, server_wiring_events::world_time, 0, owner,
                [&wiring, world_time_interval](
                    montage::dispatch_payload &payload,
                    std::function<refrain::status()>) -> status {
                    if (payload.number >= 0 &&
                        payload.number % world_time_interval == 0 &&
                        wiring.broadcast_world_time) {
                        wiring.broadcast_world_time();
                    }
                    return status_ok();
                });
            if (!result) {
                return result;
            }
            result = add_listener(
                frame, server_wiring_events::broadcast_attack, 0, owner,
                [&wiring](montage::dispatch_payload &payload,
                          std::function<refrain::status()>) -> status {
                    const auto *event{static_cast<const net::attack_event *>(
                        payload.context)};
                    if (event != nullptr && wiring.broadcast_attack) {
                        wiring.broadcast_attack(*event);
                    }
                    return status_ok();
                });
            if (!result) {
                return result;
            }
            result = add_listener(
                frame, server_wiring_events::broadcast_animation, 0, owner,
                [&wiring](montage::dispatch_payload &payload,
                          std::function<refrain::status()>) -> status {
                    if (wiring.broadcast_animation) {
                        wiring.broadcast_animation(
                            static_cast<std::uint64_t>(payload.number),
                            static_cast<std::int8_t>(payload.detail));
                    }
                    return status_ok();
                });
            if (!result) {
                return result;
            }
            result = add_listener(
                frame, server_wiring_events::broadcast_play_ready, 0, owner,
                [&wiring](montage::dispatch_payload &payload,
                          std::function<refrain::status()>) -> status {
                    if (const auto *identity{identity_of(payload)};
                        identity != nullptr && wiring.broadcast_play_ready) {
                        wiring.broadcast_play_ready(*identity);
                    }
                    return status_ok();
                });
            if (!result) {
                return result;
            }
            result = add_listener(
                frame, server_wiring_events::broadcast_respawn, 0, owner,
                [&wiring](montage::dispatch_payload &payload,
                          std::function<refrain::status()>) -> status {
                    if (wiring.broadcast_respawn) {
                        wiring.broadcast_respawn(
                            static_cast<std::uint64_t>(payload.number));
                    }
                    return status_ok();
                });
            if (!result) {
                return result;
            }
            result = add_session_observer(
                frame, server_wiring_events::session_join, 0, owner,
                [&wiring](montage::dispatch_payload &payload,
                          std::function<refrain::status()>) -> status {
                    if (const auto *identity{identity_of(payload)};
                        identity != nullptr && wiring.broadcast_join) {
                        wiring.broadcast_join(*identity);
                    }
                    return status_ok();
                });
            if (!result) {
                return result;
            }
            return add_session_observer(
                frame, server_wiring_events::session_leave, 0, owner,
                [&wiring](montage::dispatch_payload &payload,
                          std::function<refrain::status()>) -> status {
                    if (const auto *identity{identity_of(payload)};
                        identity != nullptr && wiring.broadcast_leave) {
                        wiring.broadcast_leave(*identity);
                    }
                    return status_ok();
                });
        };
        if (auto mounted{composed.mount_builtin(montage::submod_descriptor{
                .id = std::string{builtin_server_submod::broadcast},
                .mod_id = std::string{builtin_server_submod::mod_id},
                .apply = std::move(apply)})};
            !mounted) {
            return mounted;
        }
    }
    {
        auto apply = [&wiring, bridge = providers.commands](
                         montage::scope &frame,
                         std::string_view config) -> status {
            constexpr auto owner{builtin_server_submod::commands};
            auto parsed{parse_submod_config(config, owner)};
            if (!parsed) {
                return std::unexpected{std::move(parsed.error())};
            }
            auto bridge_enabled{config_bool(*parsed, owner, "bridge", true)};
            if (!bridge_enabled) {
                return std::unexpected{std::move(bridge_enabled.error())};
            }
            if (!has_bridge(bridge) || !*bridge_enabled) {
                return status_ok();
            }
            return install_provider_slot(
                frame, wiring.commands, bridge,
                montage::registration_kind::provider_slot,
                server_wiring_events::command_bridge, owner);
        };
        if (auto mounted{composed.mount_builtin(montage::submod_descriptor{
                .id = std::string{builtin_server_submod::commands},
                .mod_id = std::string{builtin_server_submod::mod_id},
                .apply = std::move(apply)})};
            !mounted) {
            return mounted;
        }
    }
    return status_ok();
}

auto mount_builtin_chunk_streaming_submod(composition_scope &composed,
                                          server_wiring &wiring) -> status {
    auto apply = [&wiring](montage::scope &frame,
                           std::string_view config) -> status {
        constexpr auto owner{builtin_server_submod::chunks};
        auto parsed{parse_submod_config(config, owner)};
        if (!parsed) {
            return std::unexpected{std::move(parsed.error())};
        }
        auto interval{config_positive_u32(*parsed, owner, "tick_interval", 1)};
        if (!interval) {
            return std::unexpected{std::move(interval.error())};
        }
        const auto tick_interval{*interval};
        auto tick_counter{std::make_shared<std::uint64_t>(0)};
        auto attached_effect{frame.effect(
            [&wiring]() -> status {
                if (wiring.detach_chunks) {
                    wiring.detach_chunks();
                }
                return status_ok();
            },
            montage::registration_kind::listener,
            server_wiring_events::chunk_stream, owner)};
        if (!attached_effect) {
            return std::unexpected{*attached_effect.failure()};
        }
        if (wiring.attach_chunks) {
            auto attached{wiring.attach_chunks()};
            if (!attached) {
                (void)attached_effect.release();
                return attached;
            }
        }
        if (auto retained{frame.retain(std::move(attached_effect))};
            !retained) {
            return retained;
        }
        return add_tick_hook(
            frame, server_wiring_events::chunk_tick, 0, owner,
            [&wiring, tick_counter,
             tick_interval](montage::dispatch_payload &payload,
                            std::function<refrain::status()>) -> status {
                const auto tick{(*tick_counter)++};
                if (tick % tick_interval == 0 && wiring.tick_chunks) {
                    wiring.tick_chunks(
                        static_cast<std::uint64_t>(payload.number));
                }
                return status_ok();
            });
    };
    return composed.mount_builtin(montage::submod_descriptor{
        .id = std::string{builtin_server_submod::chunks},
        .mod_id = std::string{builtin_server_submod::mod_id},
        .apply = std::move(apply)});
}

} // namespace refrain::server
