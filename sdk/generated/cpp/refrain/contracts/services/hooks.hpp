// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: 8d1fec304c2c9a5d

#ifndef REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_HOOKS_HPP
#define REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_HOOKS_HPP

#include <refrain/contracts/services/hooks_abi.h>
#include <refrain/contracts/abi.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <refrain/contracts/event.hpp>
#include <refrain/core/event.hpp>
#include <functional>
#include <refrain/core/error.hpp>
#include <refrain/error.hpp>
#include <refrain/core/schedule.hpp>

namespace refrain::services::hooks {

/// Ask the active policy listeners whether one command source holds one
/// permission node. The first listener returning a non-empty decision wins;
/// no decision leaves the caller's default fallback in charge.
struct permission_check {
    /// Opaque command-source key the caller uses to resolve profile details.
    std::uint64_t source_key;
    /// 1 for a player subject, 0 for the server console or another subject.
    std::uint8_t player;
    std::uint8_t reserved_0[3];
    /// Vanilla permission ladder level of the subject.
    std::uint32_t op_level;
    /// Subject display name.
    std::string_view name;
    /// Permission node being queried.
    std::string_view node;
};

static_assert(sizeof(permission_check) == 48);
static_assert(alignof(permission_check) == 8);
static_assert(offsetof(permission_check, source_key) == 0);
static_assert(offsetof(permission_check, player) == 8);
static_assert(offsetof(permission_check, op_level) == 12);
static_assert(offsetof(permission_check, name) == 16);
static_assert(offsetof(permission_check, node) == 32);
inline constexpr std::string_view permission_check_id =
    "refrain:event/refrain/services/hooks/permission_check";
inline constexpr std::uint64_t permission_check_type = REFRAIN_SERVICES_HOOKS_EVENT_PERMISSION_CHECK_TYPE;
inline constexpr ::refrain::contracts::event_dispatch_mode permission_check_dispatch =
    ::refrain::contracts::event_dispatch_mode::decide;

/// Decide whether one inbound packet may enter its state handler. No listener
/// decision accepts the packet; a veto rejects it with the listener's error
/// message and skips lower-priority listeners.
struct packet_filter {
    std::uint64_t connection;
    std::uint32_t packet_id;
    std::uint8_t reserved_0[4];
    std::uint64_t payload_size;
};

static_assert(sizeof(packet_filter) == 24);
static_assert(alignof(packet_filter) == 8);
static_assert(offsetof(packet_filter, connection) == 0);
static_assert(offsetof(packet_filter, packet_id) == 8);
static_assert(offsetof(packet_filter, payload_size) == 16);
inline constexpr std::string_view packet_filter_id =
    "refrain:event/refrain/services/hooks/packet_filter";
inline constexpr std::uint64_t packet_filter_type = REFRAIN_SERVICES_HOOKS_EVENT_PACKET_FILTER_TYPE;
inline constexpr ::refrain::contracts::event_dispatch_mode packet_filter_dispatch =
    ::refrain::contracts::event_dispatch_mode::decide;

/// Middleware around one gameplay command execution. A listener may rewrite
/// `command`, call `next` to run the wrapped execution, or return without
/// calling `next` to short-circuit and supply the feedback fields.
struct command_intercept {
    std::uint64_t connection;
    /// Command line without the leading slash; a listener may replace it.
    std::string_view command;
    /// 1 when the command produced feedback.
    std::uint8_t handled;
    /// 1 when the wrapped execution reported success.
    std::uint8_t success;
    std::uint8_t reserved_0[6];
    /// Feedback message; empty when the command produced none.
    std::string_view message;
};

static_assert(sizeof(command_intercept) == 48);
static_assert(alignof(command_intercept) == 8);
static_assert(offsetof(command_intercept, connection) == 0);
static_assert(offsetof(command_intercept, command) == 8);
static_assert(offsetof(command_intercept, handled) == 24);
static_assert(offsetof(command_intercept, success) == 25);
static_assert(offsetof(command_intercept, message) == 32);
inline constexpr std::string_view command_intercept_id =
    "refrain:event/refrain/services/hooks/command_intercept";
inline constexpr std::uint64_t command_intercept_type = REFRAIN_SERVICES_HOOKS_EVENT_COMMAND_INTERCEPT_TYPE;
inline constexpr ::refrain::contracts::event_dispatch_mode command_intercept_dispatch =
    ::refrain::contracts::event_dispatch_mode::around;

/// Transform pipeline for one reported player movement. Listeners receive the
/// previous pose and return the pose the next listener sees; the final pose is
/// returned to the caller.
struct movement_transform {
    std::uint64_t connection;
    double x;
    double y;
    double z;
    float yaw;
    float pitch;
    bool on_ground;
    std::uint8_t reserved_0[7];
};

static_assert(sizeof(movement_transform) == 48);
static_assert(alignof(movement_transform) == 8);
static_assert(offsetof(movement_transform, connection) == 0);
static_assert(offsetof(movement_transform, x) == 8);
static_assert(offsetof(movement_transform, y) == 16);
static_assert(offsetof(movement_transform, z) == 24);
static_assert(offsetof(movement_transform, yaw) == 32);
static_assert(offsetof(movement_transform, pitch) == 36);
static_assert(offsetof(movement_transform, on_ground) == 40);
inline constexpr std::string_view movement_transform_id =
    "refrain:event/refrain/services/hooks/movement_transform";
inline constexpr std::uint64_t movement_transform_type = REFRAIN_SERVICES_HOOKS_EVENT_MOVEMENT_TRANSFORM_TYPE;
inline constexpr ::refrain::contracts::event_dispatch_mode movement_transform_dispatch =
    ::refrain::contracts::event_dispatch_mode::pipeline;

/// Transform pipeline for one accepted teleport acknowledgement. Listeners
/// receive the server pose, the reported pose and the confirmation policy and
/// return the request the next listener sees.
struct teleport_transform {
    std::uint64_t connection;
    double x;
    double y;
    double z;
    float yaw;
    float pitch;
    double reported_x;
    double reported_y;
    double reported_z;
    float reported_yaw;
    float reported_pitch;
    /// 1 for the hardened confirmation policy, 0 for vanilla.
    std::uint8_t hardened;
    std::uint8_t reserved_0[7];
};

static_assert(sizeof(teleport_transform) == 80);
static_assert(alignof(teleport_transform) == 8);
static_assert(offsetof(teleport_transform, connection) == 0);
static_assert(offsetof(teleport_transform, x) == 8);
static_assert(offsetof(teleport_transform, y) == 16);
static_assert(offsetof(teleport_transform, z) == 24);
static_assert(offsetof(teleport_transform, yaw) == 32);
static_assert(offsetof(teleport_transform, pitch) == 36);
static_assert(offsetof(teleport_transform, reported_x) == 40);
static_assert(offsetof(teleport_transform, reported_y) == 48);
static_assert(offsetof(teleport_transform, reported_z) == 56);
static_assert(offsetof(teleport_transform, reported_yaw) == 64);
static_assert(offsetof(teleport_transform, reported_pitch) == 68);
static_assert(offsetof(teleport_transform, hardened) == 72);
inline constexpr std::string_view teleport_transform_id =
    "refrain:event/refrain/services/hooks/teleport_transform";
inline constexpr std::uint64_t teleport_transform_type = REFRAIN_SERVICES_HOOKS_EVENT_TELEPORT_TRANSFORM_TYPE;
inline constexpr ::refrain::contracts::event_dispatch_mode teleport_transform_dispatch =
    ::refrain::contracts::event_dispatch_mode::pipeline;



} // namespace refrain::services::hooks

namespace refrain::contracts {

template <> struct event_traits<::refrain::services::hooks::permission_check> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id =
        ::refrain::services::hooks::permission_check_id;
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr ::refrain::contracts::event_dispatch_mode dispatch =
        ::refrain::contracts::event_dispatch_mode::decide;
    static constexpr std::uint32_t dispatch_code = 1u;
    static constexpr std::string_view dispatch_name = "decide";
};

template <> struct event_traits<::refrain::services::hooks::packet_filter> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id =
        ::refrain::services::hooks::packet_filter_id;
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr ::refrain::contracts::event_dispatch_mode dispatch =
        ::refrain::contracts::event_dispatch_mode::decide;
    static constexpr std::uint32_t dispatch_code = 1u;
    static constexpr std::string_view dispatch_name = "decide";
};

template <> struct event_traits<::refrain::services::hooks::command_intercept> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id =
        ::refrain::services::hooks::command_intercept_id;
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr ::refrain::contracts::event_dispatch_mode dispatch =
        ::refrain::contracts::event_dispatch_mode::around;
    static constexpr std::uint32_t dispatch_code = 2u;
    static constexpr std::string_view dispatch_name = "around";
};

template <> struct event_traits<::refrain::services::hooks::movement_transform> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id =
        ::refrain::services::hooks::movement_transform_id;
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr ::refrain::contracts::event_dispatch_mode dispatch =
        ::refrain::contracts::event_dispatch_mode::pipeline;
    static constexpr std::uint32_t dispatch_code = 3u;
    static constexpr std::string_view dispatch_name = "pipeline";
};

template <> struct event_traits<::refrain::services::hooks::teleport_transform> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id =
        ::refrain::services::hooks::teleport_transform_id;
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr ::refrain::contracts::event_dispatch_mode dispatch =
        ::refrain::contracts::event_dispatch_mode::pipeline;
    static constexpr std::uint32_t dispatch_code = 3u;
    static constexpr std::string_view dispatch_name = "pipeline";
};

} // namespace refrain::contracts

namespace refrain::services::hooks {
namespace event_dispatch {

/// Dispatch one `permission_check` with its declared `decide` mode. Calling a dispatch function for another mode is a compile-time error.
template <typename DispatchEvent = permission_check>
[[nodiscard]] inline auto emit(const permission_check &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::emit)
{
    return target.dispatch_emit<DispatchEvent>(event);
}

template <typename DispatchEvent = permission_check>
[[nodiscard]] inline auto decide(const permission_check &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<::refrain::contracts::event_decision>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::decide)
{
    return target.dispatch_decide<DispatchEvent>(event);
}

template <typename DispatchEvent = permission_check>
[[nodiscard]] inline auto around(permission_check &event, ::refrain::core::events::typed_bus &target,
    const std::function<::refrain::status()> &terminal = {})
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::around)
{
    return target.dispatch_around<DispatchEvent>(event, terminal);
}

template <typename DispatchEvent = permission_check>
[[nodiscard]] inline auto pipeline(const permission_check &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<permission_check>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::pipeline)
{
    return target.dispatch_pipeline<DispatchEvent>(event);
}

template <typename DispatchEvent = permission_check>
[[nodiscard]] inline auto parallel(const permission_check &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::parallel)
{
    return target.dispatch_parallel<DispatchEvent>(event);
}

/// Dispatch one `packet_filter` with its declared `decide` mode. Calling a dispatch function for another mode is a compile-time error.
template <typename DispatchEvent = packet_filter>
[[nodiscard]] inline auto emit(const packet_filter &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::emit)
{
    return target.dispatch_emit<DispatchEvent>(event);
}

template <typename DispatchEvent = packet_filter>
[[nodiscard]] inline auto decide(const packet_filter &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<::refrain::contracts::event_decision>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::decide)
{
    return target.dispatch_decide<DispatchEvent>(event);
}

template <typename DispatchEvent = packet_filter>
[[nodiscard]] inline auto around(packet_filter &event, ::refrain::core::events::typed_bus &target,
    const std::function<::refrain::status()> &terminal = {})
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::around)
{
    return target.dispatch_around<DispatchEvent>(event, terminal);
}

template <typename DispatchEvent = packet_filter>
[[nodiscard]] inline auto pipeline(const packet_filter &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<packet_filter>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::pipeline)
{
    return target.dispatch_pipeline<DispatchEvent>(event);
}

template <typename DispatchEvent = packet_filter>
[[nodiscard]] inline auto parallel(const packet_filter &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::parallel)
{
    return target.dispatch_parallel<DispatchEvent>(event);
}

/// Dispatch one `command_intercept` with its declared `around` mode. Calling a dispatch function for another mode is a compile-time error.
template <typename DispatchEvent = command_intercept>
[[nodiscard]] inline auto emit(const command_intercept &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::emit)
{
    return target.dispatch_emit<DispatchEvent>(event);
}

template <typename DispatchEvent = command_intercept>
[[nodiscard]] inline auto decide(const command_intercept &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<::refrain::contracts::event_decision>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::decide)
{
    return target.dispatch_decide<DispatchEvent>(event);
}

template <typename DispatchEvent = command_intercept>
[[nodiscard]] inline auto around(command_intercept &event, ::refrain::core::events::typed_bus &target,
    const std::function<::refrain::status()> &terminal = {})
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::around)
{
    return target.dispatch_around<DispatchEvent>(event, terminal);
}

template <typename DispatchEvent = command_intercept>
[[nodiscard]] inline auto pipeline(const command_intercept &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<command_intercept>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::pipeline)
{
    return target.dispatch_pipeline<DispatchEvent>(event);
}

template <typename DispatchEvent = command_intercept>
[[nodiscard]] inline auto parallel(const command_intercept &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::parallel)
{
    return target.dispatch_parallel<DispatchEvent>(event);
}

/// Dispatch one `movement_transform` with its declared `pipeline` mode. Calling a dispatch function for another mode is a compile-time error.
template <typename DispatchEvent = movement_transform>
[[nodiscard]] inline auto emit(const movement_transform &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::emit)
{
    return target.dispatch_emit<DispatchEvent>(event);
}

template <typename DispatchEvent = movement_transform>
[[nodiscard]] inline auto decide(const movement_transform &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<::refrain::contracts::event_decision>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::decide)
{
    return target.dispatch_decide<DispatchEvent>(event);
}

template <typename DispatchEvent = movement_transform>
[[nodiscard]] inline auto around(movement_transform &event, ::refrain::core::events::typed_bus &target,
    const std::function<::refrain::status()> &terminal = {})
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::around)
{
    return target.dispatch_around<DispatchEvent>(event, terminal);
}

template <typename DispatchEvent = movement_transform>
[[nodiscard]] inline auto pipeline(const movement_transform &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<movement_transform>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::pipeline)
{
    return target.dispatch_pipeline<DispatchEvent>(event);
}

template <typename DispatchEvent = movement_transform>
[[nodiscard]] inline auto parallel(const movement_transform &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::parallel)
{
    return target.dispatch_parallel<DispatchEvent>(event);
}

/// Dispatch one `teleport_transform` with its declared `pipeline` mode. Calling a dispatch function for another mode is a compile-time error.
template <typename DispatchEvent = teleport_transform>
[[nodiscard]] inline auto emit(const teleport_transform &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::emit)
{
    return target.dispatch_emit<DispatchEvent>(event);
}

template <typename DispatchEvent = teleport_transform>
[[nodiscard]] inline auto decide(const teleport_transform &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<::refrain::contracts::event_decision>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::decide)
{
    return target.dispatch_decide<DispatchEvent>(event);
}

template <typename DispatchEvent = teleport_transform>
[[nodiscard]] inline auto around(teleport_transform &event, ::refrain::core::events::typed_bus &target,
    const std::function<::refrain::status()> &terminal = {})
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::around)
{
    return target.dispatch_around<DispatchEvent>(event, terminal);
}

template <typename DispatchEvent = teleport_transform>
[[nodiscard]] inline auto pipeline(const teleport_transform &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::result<teleport_transform>
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::pipeline)
{
    return target.dispatch_pipeline<DispatchEvent>(event);
}

template <typename DispatchEvent = teleport_transform>
[[nodiscard]] inline auto parallel(const teleport_transform &event, ::refrain::core::events::typed_bus &target)
    -> ::refrain::status
    requires (::refrain::contracts::event_traits<DispatchEvent>::dispatch == ::refrain::contracts::event_dispatch_mode::parallel)
{
    return target.dispatch_parallel<DispatchEvent>(event);
}

} // namespace event_dispatch
} // namespace refrain::services::hooks

#endif // REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_HOOKS_HPP
