// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Compile-time metadata for RIDL `event` declarations.
//
// Events are in-process, transient notifications: they are not ABI structs
// (no `struct_size`), never persisted and never sent over the wire. Their
// layout is a C++ ABI contract shared by the host and in-process mods built
// from the same generated headers; `event_traits<T>::is_event` is the
// compile-time gate. The stable, human-readable identity is `id`.

#pragma once

#include <refrain/core/error.hpp>

#include <cstdint>
#include <optional>
#include <string_view>

namespace refrain::contracts {

/// Dispatch semantics declared by a RIDL `event` contract. The numeric values
/// match the generated C constants in `<refrain/contracts/event_dispatch.h>`.
enum class event_dispatch_mode : std::uint8_t {
    emit = 0,
    decide = 1,
    around = 2,
    pipeline = 3,
    parallel = 4,
};

/// Lowercase contract spelling of a dispatch mode.
[[nodiscard]] constexpr auto
event_dispatch_name(event_dispatch_mode mode) noexcept -> std::string_view {
    switch (mode) {
    case event_dispatch_mode::emit:
        return "emit";
    case event_dispatch_mode::decide:
        return "decide";
    case event_dispatch_mode::around:
        return "around";
    case event_dispatch_mode::pipeline:
        return "pipeline";
    case event_dispatch_mode::parallel:
        return "parallel";
    }
    return "emit";
}

/// Parse one lowercase dispatch mode name; nullopt for an unknown spelling.
[[nodiscard]] constexpr auto
parse_event_dispatch_mode(std::string_view text) noexcept
    -> std::optional<event_dispatch_mode> {
    if (text == "emit") {
        return event_dispatch_mode::emit;
    }
    if (text == "decide") {
        return event_dispatch_mode::decide;
    }
    if (text == "around") {
        return event_dispatch_mode::around;
    }
    if (text == "pipeline") {
        return event_dispatch_mode::pipeline;
    }
    if (text == "parallel") {
        return event_dispatch_mode::parallel;
    }
    return std::nullopt;
}

/// Outcome of one `decide` listener. `decided == false` means the listener has
/// no opinion and the chain continues; `decided == true` is the first
/// non-empty decision and stops the chain. `outcome` carries the decision
/// value: success accepts, an error vetoes with the error message.
struct event_decision {
    bool decided{false};
    refrain::status outcome{refrain::status_ok()};
};

/// Primary template: not an event. Generated service headers specialize it for
/// every RIDL `event` declaration.
template <typename Event> struct event_traits {
    static constexpr bool is_event = false;
    static constexpr std::string_view id{};
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr event_dispatch_mode dispatch{event_dispatch_mode::emit};
    static constexpr std::uint32_t dispatch_code{0};
    static constexpr std::string_view dispatch_name{"emit"};
};

/// Compile-time gate for typed event helpers.
template <typename Event>
concept contract_event = event_traits<Event>::is_event;

} // namespace refrain::contracts
