// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/error.hpp>
#include <refrain/net/server.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace refrain::app {
class composition_scope;
} // namespace refrain::app

namespace refrain::server {

/// Stable ids of the built-in server submods. Every submod belongs to the
/// first-party static `refrain.server.vanilla` mod; these are activation units,
/// not separate packages.
struct builtin_server_submod {
    static constexpr std::string_view mod_id{"refrain.server.vanilla"};
    static constexpr std::string_view console{"refrain.server.vanilla:console"};
    static constexpr std::string_view session{"refrain.server.vanilla:session"};
    static constexpr std::string_view status{"refrain.server.vanilla:status"};
    static constexpr std::string_view tab{"refrain.server.vanilla:tab"};
    static constexpr std::string_view broadcast{
        "refrain.server.vanilla:broadcast"};
    static constexpr std::string_view chunks{"refrain.server.vanilla:chunks"};
    static constexpr std::string_view commands{
        "refrain.server.vanilla:commands"};

    /// Optional provider services the built-in submods observe. The composition
    /// root binds them when a provider is active so a provider replacement
    /// rebuilds the submod that exposes it.
    static constexpr std::string_view session_status_service{
        "refrain:session.status"};
    static constexpr std::string_view session_tab_service{
        "refrain:session.tab"};
    static constexpr std::string_view session_lifecycle_service{
        "refrain:session.lifecycle"};
};

/// Event keys dispatched by the built-in server submods.
struct server_wiring_events {
    static constexpr std::string_view session_join{"session.join"};
    static constexpr std::string_view session_leave{"session.leave"};
    static constexpr std::string_view broadcast_attack{"broadcast.attack"};
    static constexpr std::string_view broadcast_animation{
        "broadcast.animation"};
    static constexpr std::string_view broadcast_play_ready{
        "broadcast.play_ready"};
    static constexpr std::string_view broadcast_respawn{"broadcast.respawn"};
    static constexpr std::string_view broadcast_tick{"broadcast.tick"};
    static constexpr std::string_view world_publish{"world.publish"};
    static constexpr std::string_view world_time{"world.time"};
    static constexpr std::string_view chunk_tick{"chunk.tick"};
    static constexpr std::string_view chunk_stream{"chunk.stream"};
    static constexpr std::string_view command_bridge{"network.command-bridge"};
};

/// Providers installed into the network wiring by the built-in submods. Empty
/// entries leave the corresponding network hook unset or in its default state.
struct builtin_server_providers {
    net::status_provider status{};
    net::tab_provider tab{};
    net::tab_encoder encode_tab{};
    net::command_bridge commands{};
    /// Instance names of the active optional session services. Empty addresses
    /// the reserved default instance; the runtime fills in the first active
    /// instance so a named provider replacement rebuilds its submod.
    std::string status_instance{};
    std::string tab_instance{};
    std::string lifecycle_instance{};
};

/// Reversible registration surface of the built-in server wiring.
///
/// The provider slots hold an immutable snapshot published by submod effects
/// and restored when the activation stops. Network I/O threads load a snapshot
/// and call it after releasing the slot, so a concurrent stop or provider
/// rebuild never mutates a callable another thread is executing and a stopped
/// activation leaves no live provider behind. The callbacks are the
/// runtime-owned bodies the effect handlers invoke; a submod handler reads the
/// callback when it runs, so the runtime may install its callbacks before or
/// after mounting as long as they are set before the first dispatch.
///
/// `wiring` must outlive the composition scope mounted over it.
template <typename T> class provider_slot {
  public:
    provider_slot() = default;
    provider_slot(const provider_slot &) = delete;
    auto operator=(const provider_slot &) -> provider_slot & = delete;
    provider_slot(provider_slot &&) = delete;
    auto operator=(provider_slot &&) -> provider_slot & = delete;

    /// The current immutable callable, or null when the slot is empty.
    [[nodiscard]] auto load() const noexcept -> std::shared_ptr<const T> {
        return value_.load(std::memory_order_acquire);
    }

    [[nodiscard]] auto empty() const noexcept -> bool {
        return load() == nullptr;
    }

    /// Publish a new snapshot; readers keep the snapshot they loaded.
    void publish(T value) {
        value_.store(std::make_shared<const T>(std::move(value)),
                     std::memory_order_release);
    }

    /// Restore a previous snapshot, including the empty state.
    void restore(std::shared_ptr<const T> previous) noexcept {
        value_.store(std::move(previous), std::memory_order_release);
    }

  private:
    std::atomic<std::shared_ptr<const T>> value_{};
};

struct server_wiring {
    /// Provider slots installed by the status, tab and command-bridge submods.
    provider_slot<net::status_provider> status{};
    provider_slot<net::tab_provider> tab{};
    provider_slot<net::tab_encoder> encode_tab{};
    provider_slot<net::command_bridge> commands{};

    /// Console command and session lifecycle observers.
    std::function<void(std::string_view)> console{};
    std::function<void(const net::player_identity &)> session_join{};
    std::function<void(const net::player_identity &)> session_leave{};
    std::function<void(const net::player_identity &)> external_join{};
    std::function<void(const net::player_identity &)> external_leave{};

    /// Entity and world broadcast callbacks.
    std::function<void(const net::player_identity &)> broadcast_join{};
    std::function<void(const net::player_identity &)> broadcast_leave{};
    std::function<void(const net::attack_event &)> broadcast_attack{};
    std::function<void(std::uint64_t, std::int8_t)> broadcast_animation{};
    std::function<void(const net::player_identity &)> broadcast_play_ready{};
    std::function<void(std::uint64_t)> broadcast_respawn{};
    std::function<void()> broadcast_tick{};
    std::function<void()> publish_world_state{};
    std::function<void()> broadcast_world_time{};

    /// Chunk streaming wiring.
    std::function<refrain::status()> attach_chunks{};
    std::function<void()> detach_chunks{};
    std::function<void(std::uint64_t)> tick_chunks{};
};

/// Mount the console, session, status, tab, broadcast and command-bridge
/// built-in submods on `composed`. The activations are registered but not
/// applied; call `composed.activate()` after mounting.
[[nodiscard]] auto mount_builtin_server_submods(
    app::composition_scope &composed, server_wiring &wiring,
    builtin_server_providers providers) -> refrain::status;

/// Mount the chunk streaming built-in submod. The listener must be started
/// before the activation is applied because the apply attaches the streamer to
/// the live gateway.
[[nodiscard]] auto
mount_builtin_chunk_streaming_submod(app::composition_scope &composed,
                                     server_wiring &wiring) -> refrain::status;

} // namespace refrain::server
