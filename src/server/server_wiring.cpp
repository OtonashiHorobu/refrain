// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/server_wiring.hpp>

#include <refrain/app/composition_scope.hpp>
#include <refrain/contracts/abi.hpp>

#include <montage/effect.hpp>
#include <montage/scope.hpp>
#include <montage/submod.hpp>

#include <memory>
#include <string>
#include <string_view>
#include <utility>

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

/// Install one value into a wiring slot and register the effect that restores
/// the previous value when the activation stops. The slot is written before
/// the effect handle returns so call sites see it as soon as apply succeeds.
template <typename Slot>
[[nodiscard]] auto install_slot(montage::scope &frame, Slot &slot, Slot value,
                                montage::registration_kind kind,
                                std::string_view key, std::string_view owner)
    -> status {
    struct restore_state {
        Slot *slot{nullptr};
        Slot previous{};
    };
    auto state{std::make_shared<restore_state>(
        restore_state{.slot = &slot, .previous = std::move(slot)})};
    slot = std::move(value);
    auto registered{frame.effect(
        [state]() -> status {
            *state->slot = std::move(state->previous);
            return status_ok();
        },
        kind, key, owner)};
    if (!registered) {
        *state->slot = std::move(state->previous);
        return std::unexpected{*registered.failure()};
    }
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

} // namespace

auto mount_builtin_server_submods(composition_scope &composed,
                                  server_wiring &wiring,
                                  builtin_server_providers providers)
    -> status {
    {
        auto apply = [&wiring](montage::scope &frame,
                               std::string_view) -> status {
            return retain_effect(
                frame, frame.register_command(
                           "console",
                           [&wiring](std::string_view line) -> status {
                               if (wiring.console) {
                                   wiring.console(line);
                               }
                               return status_ok();
                           },
                           builtin_server_submod::console));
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
                               std::string_view) -> status {
            constexpr auto owner{builtin_server_submod::session};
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
            result = add_session_observer(
                frame, server_wiring_events::session_leave, 10, owner,
                [&wiring](montage::dispatch_payload &payload,
                          std::function<refrain::status()>) -> status {
                    if (const auto *identity{identity_of(payload)};
                        identity != nullptr && wiring.session_leave) {
                        wiring.session_leave(*identity);
                    }
                    return status_ok();
                });
            if (!result) {
                return result;
            }
            return add_session_observer(
                frame, server_wiring_events::session_leave, -10, owner,
                [&wiring](montage::dispatch_payload &payload,
                          std::function<refrain::status()>) -> status {
                    if (const auto *identity{identity_of(payload)};
                        identity != nullptr && wiring.external_leave) {
                        wiring.external_leave(*identity);
                    }
                    return status_ok();
                });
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
                         montage::scope &frame, std::string_view) -> status {
            if (!provider) {
                return status_ok();
            }
            return install_slot(frame, wiring.status, provider,
                                montage::registration_kind::provider_slot,
                                builtin_server_submod::session_status_service,
                                builtin_server_submod::status);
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
        auto apply = [&wiring, provider = providers.tab,
                      encoder = providers.encode_tab](
                         montage::scope &frame, std::string_view) -> status {
            if (provider) {
                auto installed{
                    install_slot(frame, wiring.tab, provider,
                                 montage::registration_kind::provider_slot,
                                 builtin_server_submod::session_tab_service,
                                 builtin_server_submod::tab)};
                if (!installed) {
                    return installed;
                }
            }
            if (encoder) {
                auto installed{
                    install_slot(frame, wiring.encode_tab, encoder,
                                 montage::registration_kind::provider_slot,
                                 "refrain:net.protocol.tab_codec",
                                 builtin_server_submod::tab)};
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
                               std::string_view) -> status {
            constexpr auto owner{builtin_server_submod::broadcast};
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
                [&wiring](montage::dispatch_payload &payload,
                          std::function<refrain::status()>) -> status {
                    if (payload.number % 20 == 0 &&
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
                         montage::scope &frame, std::string_view) -> status {
            if (!has_bridge(bridge)) {
                return status_ok();
            }
            return install_slot(frame, wiring.commands, bridge,
                                montage::registration_kind::provider_slot,
                                server_wiring_events::command_bridge,
                                builtin_server_submod::commands);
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
    auto apply = [&wiring](montage::scope &frame, std::string_view) -> status {
        constexpr auto owner{builtin_server_submod::chunks};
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
            [&wiring](montage::dispatch_payload &payload,
                      std::function<refrain::status()>) -> status {
                if (wiring.tick_chunks) {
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
