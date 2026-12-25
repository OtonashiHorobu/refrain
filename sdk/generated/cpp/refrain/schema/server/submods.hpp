// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: b13ee3fa60548ede

#ifndef REFRAIN_GENERATED_CPP_REFRAIN_SCHEMA_SERVER_SUBMODS_HPP
#define REFRAIN_GENERATED_CPP_REFRAIN_SCHEMA_SERVER_SUBMODS_HPP

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <refrain/core/error.hpp>
#include <refrain/net/base.hpp>

namespace refrain::server::submods {

/// Console command submod configuration.
struct console_config {
    /// Register the `console` command; false leaves the command unregistered.
    std::optional<bool> register_command;
};

/// Session lifecycle observer submod configuration.
struct session_config {
    /// Observe session join events.
    std::optional<bool> join_events;
    /// Observe session leave events.
    std::optional<bool> leave_events;
};

/// Server-list status provider submod configuration.
struct status_config {
    /// Publish the status provider slot; false leaves it empty.
    std::optional<bool> provider_slot;
};

/// Tab list provider and encoder submod configuration.
struct tab_config {
    /// Publish the tab provider slot; false leaves it empty.
    std::optional<bool> provider_slot;
    /// Publish the tab encoder slot; false leaves it empty.
    std::optional<bool> encoder_slot;
};

/// Broadcast wiring submod configuration.
struct broadcast_config {
    /// Tick interval between world-time broadcasts; 0 is rejected.
    std::optional<std::uint32_t> world_time_interval_ticks;
};

/// Chunk streaming submod configuration.
struct chunks_config {
    /// Tick interval between chunk ticks; 0 is rejected.
    std::optional<std::uint32_t> tick_interval;
};

/// Command bridge submod configuration.
struct commands_config {
    /// Publish the network command bridge slot; false leaves it empty.
    std::optional<bool> bridge;
};
[[nodiscard]] inline auto encode_console_config(::refrain::net::writer &out, const console_config &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.register_command.has_value());
    if (value.register_command.has_value()) {
      out.write_bool(value.register_command.value());
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_console_config(::refrain::net::reader &in, console_config &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      bool value_0{};
      auto value_1 = in.read_bool();
      if (!value_1) return std::unexpected{std::move(value_1.error())};
      value_0 = *value_1;
      value.register_command = std::move(value_0);
    } else {
      value.register_command.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_session_config(::refrain::net::writer &out, const session_config &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.join_events.has_value());
    if (value.join_events.has_value()) {
      out.write_bool(value.join_events.value());
    }
  }
  {
    out.write_bool(value.leave_events.has_value());
    if (value.leave_events.has_value()) {
      out.write_bool(value.leave_events.value());
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_session_config(::refrain::net::reader &in, session_config &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      bool value_0{};
      auto value_1 = in.read_bool();
      if (!value_1) return std::unexpected{std::move(value_1.error())};
      value_0 = *value_1;
      value.join_events = std::move(value_0);
    } else {
      value.join_events.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      bool value_0{};
      auto value_1 = in.read_bool();
      if (!value_1) return std::unexpected{std::move(value_1.error())};
      value_0 = *value_1;
      value.leave_events = std::move(value_0);
    } else {
      value.leave_events.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_status_config(::refrain::net::writer &out, const status_config &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.provider_slot.has_value());
    if (value.provider_slot.has_value()) {
      out.write_bool(value.provider_slot.value());
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_status_config(::refrain::net::reader &in, status_config &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      bool value_0{};
      auto value_1 = in.read_bool();
      if (!value_1) return std::unexpected{std::move(value_1.error())};
      value_0 = *value_1;
      value.provider_slot = std::move(value_0);
    } else {
      value.provider_slot.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_tab_config(::refrain::net::writer &out, const tab_config &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.provider_slot.has_value());
    if (value.provider_slot.has_value()) {
      out.write_bool(value.provider_slot.value());
    }
  }
  {
    out.write_bool(value.encoder_slot.has_value());
    if (value.encoder_slot.has_value()) {
      out.write_bool(value.encoder_slot.value());
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_tab_config(::refrain::net::reader &in, tab_config &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      bool value_0{};
      auto value_1 = in.read_bool();
      if (!value_1) return std::unexpected{std::move(value_1.error())};
      value_0 = *value_1;
      value.provider_slot = std::move(value_0);
    } else {
      value.provider_slot.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      bool value_0{};
      auto value_1 = in.read_bool();
      if (!value_1) return std::unexpected{std::move(value_1.error())};
      value_0 = *value_1;
      value.encoder_slot = std::move(value_0);
    } else {
      value.encoder_slot.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_broadcast_config(::refrain::net::writer &out, const broadcast_config &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.world_time_interval_ticks.has_value());
    if (value.world_time_interval_ticks.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.world_time_interval_ticks.value()));
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_broadcast_config(::refrain::net::reader &in, broadcast_config &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::uint32_t value_0{};
      auto value_1 = in.read_varint();
      if (!value_1) return std::unexpected{std::move(value_1.error())};
      value_0 = static_cast<decltype(value_0)>(*value_1);
      value.world_time_interval_ticks = std::move(value_0);
    } else {
      value.world_time_interval_ticks.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_chunks_config(::refrain::net::writer &out, const chunks_config &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.tick_interval.has_value());
    if (value.tick_interval.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.tick_interval.value()));
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_chunks_config(::refrain::net::reader &in, chunks_config &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::uint32_t value_0{};
      auto value_1 = in.read_varint();
      if (!value_1) return std::unexpected{std::move(value_1.error())};
      value_0 = static_cast<decltype(value_0)>(*value_1);
      value.tick_interval = std::move(value_0);
    } else {
      value.tick_interval.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_commands_config(::refrain::net::writer &out, const commands_config &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.bridge.has_value());
    if (value.bridge.has_value()) {
      out.write_bool(value.bridge.value());
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_commands_config(::refrain::net::reader &in, commands_config &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      bool value_0{};
      auto value_1 = in.read_bool();
      if (!value_1) return std::unexpected{std::move(value_1.error())};
      value_0 = *value_1;
      value.bridge = std::move(value_0);
    } else {
      value.bridge.reset();
    }
  }
  return ::refrain::status_ok();
}

} // namespace refrain::server::submods

#endif // REFRAIN_GENERATED_CPP_REFRAIN_SCHEMA_SERVER_SUBMODS_HPP
