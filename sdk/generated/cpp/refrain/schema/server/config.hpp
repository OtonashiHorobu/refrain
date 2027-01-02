// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: 8d1fec304c2c9a5d

#ifndef REFRAIN_GENERATED_CPP_REFRAIN_SCHEMA_SERVER_CONFIG_HPP
#define REFRAIN_GENERATED_CPP_REFRAIN_SCHEMA_SERVER_CONFIG_HPP

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <refrain/core/error.hpp>
#include <refrain/net/base.hpp>
#include <map>
#include <utility>

namespace refrain::server::config {

struct log_options {
    std::string level; // default: info
};

struct host {
    std::string banner; // default: auto
    std::optional<::refrain::server::config::log_options> logging;
};

struct runtime {
    std::uint32_t watchdog_timeout_ms; // default: 5000
    // attributes: #[range(1, 4294967295)]
    std::uint32_t generation_min_credits; // default: 1
    // attributes: #[range(1, 4294967295)]
    std::uint32_t generation_max_credits; // default: 8
};

struct world {
    std::string path; // default: world
    std::string level_name; // default: world
    bool allow_nether; // default: true
};

struct storage {
    // attributes: #[range(1, 19)]
    std::int32_t zstd_level; // default: 3
    // attributes: #[range(1, 19)]
    std::int32_t zstd_near_level; // default: 1
    // attributes: #[range(1, 19)]
    std::int32_t zstd_mid_level; // default: 3
    // attributes: #[range(1, 19)]
    std::int32_t zstd_far_level; // default: 6
    // attributes: #[range(0, 2147483647)]
    std::int32_t zstd_near_radius; // default: 2
    // attributes: #[range(0, 2147483647)]
    std::int32_t zstd_mid_radius; // default: 8
    std::uint64_t autosave_interval_ticks; // default: 6000
    std::uint64_t compact_interval_ticks; // default: 0
    std::uint64_t store_compact_interval_ticks; // default: 0
    std::uint64_t compact_min_bytes; // default: 1048576
    // attributes: #[range(0, 100)]
    std::uint32_t compact_garbage_percent; // default: 40
};

struct status_options {
    bool enabled; // default: true
    std::string motd; // default: A Refrain Server
    // attributes: #[range(0, 1000000)]
    std::int32_t max_players; // default: 20
};

struct broadcast_options {
    std::int64_t info_bytes_per_tick; // default: 1048576
    std::int64_t queued_info_bytes; // default: 33554432
    std::int64_t visibility_pairs_per_tick; // default: 100000
    std::int64_t spawns_per_tick; // default: 8000
};

struct stream_options {
    std::int64_t max_connection_backlog; // default: 1048576
    std::int64_t max_total_backlog; // default: 67108864
};

struct network {
    std::string bind_host; // default: 0.0.0.0
    std::uint16_t port; // default: 25565
    bool online_mode; // default: true
    bool prevent_proxy_connections; // default: false
    bool enforce_secure_profile; // default: false
    // attributes: #[range(-1, 2147483647)]
    std::int32_t compression_threshold; // default: 256
    // attributes: #[range(2, 32)]
    std::int32_t view_distance; // default: 10
    // attributes: #[range(2, 32)]
    std::int32_t simulation_distance; // default: 10
    // attributes: #[range(1, 2147483647)]
    std::int32_t entity_tracking_range; // default: 512
    std::string transport_instance; // default: asio_tcp
    /// The active protocol determines the default instance.
    std::optional<std::string> protocol_instance;
    std::string session_server; // default: https://sessionserver.mojang.com
    // attributes: #[range(1, 60000)]
    std::int32_t auth_timeout_ms; // default: 5000
    // attributes: #[range(0, 2147483647)]
    std::int32_t rate_limit; // default: 500
    // attributes: #[range(0, 35791394)]
    std::int32_t player_idle_timeout; // default: 0
    std::string teleport_confirmation; // default: vanilla
    // attributes: #[range(1000, 600000)]
    std::int32_t login_timeout_ms; // default: 30000
    /// When omitted, reserve eight connections beyond the player limit.
    // attributes: #[range(1, 1000000)]
    std::optional<std::uint32_t> max_connections;
    // attributes: #[range(1024, 2097154)]
    std::uint32_t pre_play_buffer_bytes; // default: 65536
    // attributes: #[range(1, 1000000)]
    std::uint32_t max_inbound_packets; // default: 256
    // attributes: #[range(1, 268435456)]
    std::uint32_t max_inbound_bytes; // default: 1048576
    // attributes: #[range(1, 10000000)]
    std::uint32_t max_inbound_packets_total; // default: 8192
    // attributes: #[range(1, 1073741824)]
    std::uint32_t max_inbound_bytes_total; // default: 8388608
    // attributes: #[range(1, 1000000)]
    std::uint32_t max_connection_tasks; // default: 64
    // attributes: #[range(1, 268435456)]
    std::uint32_t max_connection_task_bytes; // default: 1048576
    // attributes: #[range(1, 600000)]
    std::uint32_t connection_task_drain_ms; // default: 1000
    std::string resource_pack_directory; // default: ""
    std::string resource_pack_base_url; // default: ""
    std::string resource_pack_host; // default: ""
    bool resource_pack_required; // default: false
    std::string resource_pack_prompt; // default: ""
    std::string resource_pack_description; // default: ""
    // attributes: #[range(0, 2147483647)]
    std::int32_t resource_pack_format; // default: 0
    // attributes: #[range(0, 2147483647)]
    std::int32_t resource_pack_min_format; // default: 0
    // attributes: #[range(0, 2147483647)]
    std::int32_t resource_pack_max_format; // default: 0
    std::uint64_t resource_pack_max_archive_bytes; // default: 0
    std::uint64_t resource_pack_max_content_bytes; // default: 0
    std::optional<::refrain::server::config::status_options> status;
    std::optional<::refrain::server::config::broadcast_options> broadcast;
    std::optional<::refrain::server::config::stream_options> chunk_stream;
};

struct permission_defaults {
    std::string default_; // default: deny
    std::optional<std::vector<std::string>> nodes;
};

struct operator_rules {
    // attributes: #[range(0, 4)]
    std::uint8_t min_level; // default: 1
    std::optional<std::vector<std::string>> nodes;
};

struct operator_list {
    std::optional<std::vector<std::string>> players;
};

struct permissions {
    std::optional<::refrain::server::config::permission_defaults> defaults;
    std::optional<::refrain::server::config::operator_rules> op;
    std::optional<::refrain::server::config::operator_list> ops;
    std::optional<std::map<std::string, std::vector<std::string>>> grants;
    std::optional<std::map<std::string, std::vector<std::string>>> groups;
    std::optional<std::map<std::string, std::map<std::string, std::string>>> contexts;
    std::optional<std::map<std::string, std::map<std::string, std::vector<std::string>>>> context_grants;
};

struct signature_options {
    bool require; // default: true
    std::string policy; // default: strict
};

struct install_options {
    bool allow_downgrade; // default: false
    bool replace_same_version; // default: false
    bool keep_signer_pin; // default: false
};

struct key_rotation {
    std::string old_key_id;
    std::string new_key_id;
};

struct mods {
    std::optional<::refrain::server::config::signature_options> signature;
    std::optional<::refrain::server::config::install_options> install;
    std::optional<std::map<std::string, std::string>> trust;
    std::optional<std::map<std::string, ::refrain::server::config::key_rotation>> rotation;
};

struct lifecycle_options {
    bool hot_install; // default: false
    bool hot_reload; // default: false
    bool hot_reload_data; // default: false
};

/// Accepted for migration diagnostics only; this list grants no rights.
struct legacy_admin {
    std::optional<std::vector<std::string>> operators;
};

struct mods_admin {
    std::optional<::refrain::server::config::lifecycle_options> lifecycle;
    std::optional<::refrain::server::config::legacy_admin> admin;
};
[[nodiscard]] inline auto encode_log_options(::refrain::net::writer &out, const log_options &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    if (auto written = out.write_string(value.level, 32767); !written) {
      return written;
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_log_options(::refrain::net::reader &in, log_options &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.level = std::move(*value_0);
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_host(::refrain::net::writer &out, const host &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    if (auto written = out.write_string(value.banner, 32767); !written) {
      return written;
    }
  }
  {
    out.write_bool(value.logging.has_value());
    if (value.logging.has_value()) {
      if (auto written = ::refrain::server::config::encode_log_options(out, value.logging.value()); !written) {
        return written;
      }
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_host(::refrain::net::reader &in, host &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.banner = std::move(*value_0);
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      ::refrain::server::config::log_options value_0{};
      if (auto decoded = ::refrain::server::config::decode_log_options(in, value_0); !decoded) {
        return std::unexpected{std::move(decoded.error())};
      }
      value.logging = std::move(value_0);
    } else {
      value.logging.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_runtime(::refrain::net::writer &out, const runtime &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_varint(static_cast<std::uint32_t>(value.watchdog_timeout_ms));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.generation_min_credits));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.generation_max_credits));
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_runtime(::refrain::net::reader &in, runtime &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.watchdog_timeout_ms = static_cast<decltype(value.watchdog_timeout_ms)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.generation_min_credits = static_cast<decltype(value.generation_min_credits)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.generation_max_credits = static_cast<decltype(value.generation_max_credits)>(*value_0);
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_world(::refrain::net::writer &out, const world &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    if (auto written = out.write_string(value.path, 32767); !written) {
      return written;
    }
  }
  {
    if (auto written = out.write_string(value.level_name, 32767); !written) {
      return written;
    }
  }
  {
    out.write_bool(value.allow_nether);
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_world(::refrain::net::reader &in, world &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.path = std::move(*value_0);
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.level_name = std::move(*value_0);
  }
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.allow_nether = *value_0;
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_storage(::refrain::net::writer &out, const storage &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_i64(static_cast<std::int64_t>(value.zstd_level));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.zstd_near_level));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.zstd_mid_level));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.zstd_far_level));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.zstd_near_radius));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.zstd_mid_radius));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.autosave_interval_ticks));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.compact_interval_ticks));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.store_compact_interval_ticks));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.compact_min_bytes));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.compact_garbage_percent));
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_storage(::refrain::net::reader &in, storage &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.zstd_level = static_cast<decltype(value.zstd_level)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.zstd_near_level = static_cast<decltype(value.zstd_near_level)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.zstd_mid_level = static_cast<decltype(value.zstd_mid_level)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.zstd_far_level = static_cast<decltype(value.zstd_far_level)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.zstd_near_radius = static_cast<decltype(value.zstd_near_radius)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.zstd_mid_radius = static_cast<decltype(value.zstd_mid_radius)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.autosave_interval_ticks = static_cast<decltype(value.autosave_interval_ticks)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.compact_interval_ticks = static_cast<decltype(value.compact_interval_ticks)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.store_compact_interval_ticks = static_cast<decltype(value.store_compact_interval_ticks)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.compact_min_bytes = static_cast<decltype(value.compact_min_bytes)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.compact_garbage_percent = static_cast<decltype(value.compact_garbage_percent)>(*value_0);
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_status_options(::refrain::net::writer &out, const status_options &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.enabled);
  }
  {
    if (auto written = out.write_string(value.motd, 32767); !written) {
      return written;
    }
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.max_players));
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_status_options(::refrain::net::reader &in, status_options &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.enabled = *value_0;
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.motd = std::move(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.max_players = static_cast<decltype(value.max_players)>(*value_0);
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_broadcast_options(::refrain::net::writer &out, const broadcast_options &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_i64(static_cast<std::int64_t>(value.info_bytes_per_tick));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.queued_info_bytes));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.visibility_pairs_per_tick));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.spawns_per_tick));
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_broadcast_options(::refrain::net::reader &in, broadcast_options &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.info_bytes_per_tick = static_cast<decltype(value.info_bytes_per_tick)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.queued_info_bytes = static_cast<decltype(value.queued_info_bytes)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.visibility_pairs_per_tick = static_cast<decltype(value.visibility_pairs_per_tick)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.spawns_per_tick = static_cast<decltype(value.spawns_per_tick)>(*value_0);
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_stream_options(::refrain::net::writer &out, const stream_options &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_i64(static_cast<std::int64_t>(value.max_connection_backlog));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.max_total_backlog));
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_stream_options(::refrain::net::reader &in, stream_options &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.max_connection_backlog = static_cast<decltype(value.max_connection_backlog)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.max_total_backlog = static_cast<decltype(value.max_total_backlog)>(*value_0);
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_network(::refrain::net::writer &out, const network &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    if (auto written = out.write_string(value.bind_host, 32767); !written) {
      return written;
    }
  }
  {
    out.write_u16(value.port);
  }
  {
    out.write_bool(value.online_mode);
  }
  {
    out.write_bool(value.prevent_proxy_connections);
  }
  {
    out.write_bool(value.enforce_secure_profile);
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.compression_threshold));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.view_distance));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.simulation_distance));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.entity_tracking_range));
  }
  {
    if (auto written = out.write_string(value.transport_instance, 32767); !written) {
      return written;
    }
  }
  {
    out.write_bool(value.protocol_instance.has_value());
    if (value.protocol_instance.has_value()) {
      if (auto written = out.write_string(value.protocol_instance.value(), 32767); !written) {
        return written;
      }
    }
  }
  {
    if (auto written = out.write_string(value.session_server, 32767); !written) {
      return written;
    }
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.auth_timeout_ms));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.rate_limit));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.player_idle_timeout));
  }
  {
    if (auto written = out.write_string(value.teleport_confirmation, 32767); !written) {
      return written;
    }
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.login_timeout_ms));
  }
  {
    out.write_bool(value.max_connections.has_value());
    if (value.max_connections.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.max_connections.value()));
    }
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.pre_play_buffer_bytes));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.max_inbound_packets));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.max_inbound_bytes));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.max_inbound_packets_total));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.max_inbound_bytes_total));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.max_connection_tasks));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.max_connection_task_bytes));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.connection_task_drain_ms));
  }
  {
    if (auto written = out.write_string(value.resource_pack_directory, 32767); !written) {
      return written;
    }
  }
  {
    if (auto written = out.write_string(value.resource_pack_base_url, 32767); !written) {
      return written;
    }
  }
  {
    if (auto written = out.write_string(value.resource_pack_host, 32767); !written) {
      return written;
    }
  }
  {
    out.write_bool(value.resource_pack_required);
  }
  {
    if (auto written = out.write_string(value.resource_pack_prompt, 32767); !written) {
      return written;
    }
  }
  {
    if (auto written = out.write_string(value.resource_pack_description, 32767); !written) {
      return written;
    }
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.resource_pack_format));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.resource_pack_min_format));
  }
  {
    out.write_i64(static_cast<std::int64_t>(value.resource_pack_max_format));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.resource_pack_max_archive_bytes));
  }
  {
    out.write_varint(static_cast<std::uint32_t>(value.resource_pack_max_content_bytes));
  }
  {
    out.write_bool(value.status.has_value());
    if (value.status.has_value()) {
      if (auto written = ::refrain::server::config::encode_status_options(out, value.status.value()); !written) {
        return written;
      }
    }
  }
  {
    out.write_bool(value.broadcast.has_value());
    if (value.broadcast.has_value()) {
      if (auto written = ::refrain::server::config::encode_broadcast_options(out, value.broadcast.value()); !written) {
        return written;
      }
    }
  }
  {
    out.write_bool(value.chunk_stream.has_value());
    if (value.chunk_stream.has_value()) {
      if (auto written = ::refrain::server::config::encode_stream_options(out, value.chunk_stream.value()); !written) {
        return written;
      }
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_network(::refrain::net::reader &in, network &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.bind_host = std::move(*value_0);
  }
  {
    auto value_0 = in.read_u16();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.port = static_cast<decltype(value.port)>(*value_0);
  }
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.online_mode = *value_0;
  }
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.prevent_proxy_connections = *value_0;
  }
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.enforce_secure_profile = *value_0;
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.compression_threshold = static_cast<decltype(value.compression_threshold)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.view_distance = static_cast<decltype(value.view_distance)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.simulation_distance = static_cast<decltype(value.simulation_distance)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.entity_tracking_range = static_cast<decltype(value.entity_tracking_range)>(*value_0);
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.transport_instance = std::move(*value_0);
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::string value_0{};
      auto value_1 = in.read_string(32767);
      if (!value_1) return std::unexpected{std::move(value_1.error())};
      value_0 = std::move(*value_1);
      value.protocol_instance = std::move(value_0);
    } else {
      value.protocol_instance.reset();
    }
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.session_server = std::move(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.auth_timeout_ms = static_cast<decltype(value.auth_timeout_ms)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.rate_limit = static_cast<decltype(value.rate_limit)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.player_idle_timeout = static_cast<decltype(value.player_idle_timeout)>(*value_0);
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.teleport_confirmation = std::move(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.login_timeout_ms = static_cast<decltype(value.login_timeout_ms)>(*value_0);
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::uint32_t value_0{};
      auto value_1 = in.read_varint();
      if (!value_1) return std::unexpected{std::move(value_1.error())};
      value_0 = static_cast<decltype(value_0)>(*value_1);
      value.max_connections = std::move(value_0);
    } else {
      value.max_connections.reset();
    }
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.pre_play_buffer_bytes = static_cast<decltype(value.pre_play_buffer_bytes)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.max_inbound_packets = static_cast<decltype(value.max_inbound_packets)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.max_inbound_bytes = static_cast<decltype(value.max_inbound_bytes)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.max_inbound_packets_total = static_cast<decltype(value.max_inbound_packets_total)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.max_inbound_bytes_total = static_cast<decltype(value.max_inbound_bytes_total)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.max_connection_tasks = static_cast<decltype(value.max_connection_tasks)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.max_connection_task_bytes = static_cast<decltype(value.max_connection_task_bytes)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.connection_task_drain_ms = static_cast<decltype(value.connection_task_drain_ms)>(*value_0);
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.resource_pack_directory = std::move(*value_0);
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.resource_pack_base_url = std::move(*value_0);
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.resource_pack_host = std::move(*value_0);
  }
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.resource_pack_required = *value_0;
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.resource_pack_prompt = std::move(*value_0);
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.resource_pack_description = std::move(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.resource_pack_format = static_cast<decltype(value.resource_pack_format)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.resource_pack_min_format = static_cast<decltype(value.resource_pack_min_format)>(*value_0);
  }
  {
    auto value_0 = in.read_i64();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.resource_pack_max_format = static_cast<decltype(value.resource_pack_max_format)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.resource_pack_max_archive_bytes = static_cast<decltype(value.resource_pack_max_archive_bytes)>(*value_0);
  }
  {
    auto value_0 = in.read_varint();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.resource_pack_max_content_bytes = static_cast<decltype(value.resource_pack_max_content_bytes)>(*value_0);
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      ::refrain::server::config::status_options value_0{};
      if (auto decoded = ::refrain::server::config::decode_status_options(in, value_0); !decoded) {
        return std::unexpected{std::move(decoded.error())};
      }
      value.status = std::move(value_0);
    } else {
      value.status.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      ::refrain::server::config::broadcast_options value_0{};
      if (auto decoded = ::refrain::server::config::decode_broadcast_options(in, value_0); !decoded) {
        return std::unexpected{std::move(decoded.error())};
      }
      value.broadcast = std::move(value_0);
    } else {
      value.broadcast.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      ::refrain::server::config::stream_options value_0{};
      if (auto decoded = ::refrain::server::config::decode_stream_options(in, value_0); !decoded) {
        return std::unexpected{std::move(decoded.error())};
      }
      value.chunk_stream = std::move(value_0);
    } else {
      value.chunk_stream.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_permission_defaults(::refrain::net::writer &out, const permission_defaults &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    if (auto written = out.write_string(value.default_, 32767); !written) {
      return written;
    }
  }
  {
    out.write_bool(value.nodes.has_value());
    if (value.nodes.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.nodes.value().size()));
      for (const auto &item_1 : value.nodes.value()) {
        if (auto written = out.write_string(item_1, 32767); !written) {
          return written;
        }
      }
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_permission_defaults(::refrain::net::reader &in, permission_defaults &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.default_ = std::move(*value_0);
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::vector<std::string> value_0{};
      value_0.clear();
      auto count_1 = in.read_varint();
      if (!count_1) return std::unexpected{std::move(count_1.error())};
      for (std::uint32_t index_1 = 0; index_1 < *count_1; ++index_1) {
        std::string value_1{};
        auto value_2 = in.read_string(32767);
        if (!value_2) return std::unexpected{std::move(value_2.error())};
        value_1 = std::move(*value_2);
        value_0.push_back(std::move(value_1));
      }
      value.nodes = std::move(value_0);
    } else {
      value.nodes.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_operator_rules(::refrain::net::writer &out, const operator_rules &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_u8(value.min_level);
  }
  {
    out.write_bool(value.nodes.has_value());
    if (value.nodes.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.nodes.value().size()));
      for (const auto &item_1 : value.nodes.value()) {
        if (auto written = out.write_string(item_1, 32767); !written) {
          return written;
        }
      }
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_operator_rules(::refrain::net::reader &in, operator_rules &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_u8();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.min_level = static_cast<decltype(value.min_level)>(*value_0);
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::vector<std::string> value_0{};
      value_0.clear();
      auto count_1 = in.read_varint();
      if (!count_1) return std::unexpected{std::move(count_1.error())};
      for (std::uint32_t index_1 = 0; index_1 < *count_1; ++index_1) {
        std::string value_1{};
        auto value_2 = in.read_string(32767);
        if (!value_2) return std::unexpected{std::move(value_2.error())};
        value_1 = std::move(*value_2);
        value_0.push_back(std::move(value_1));
      }
      value.nodes = std::move(value_0);
    } else {
      value.nodes.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_operator_list(::refrain::net::writer &out, const operator_list &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.players.has_value());
    if (value.players.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.players.value().size()));
      for (const auto &item_1 : value.players.value()) {
        if (auto written = out.write_string(item_1, 32767); !written) {
          return written;
        }
      }
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_operator_list(::refrain::net::reader &in, operator_list &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::vector<std::string> value_0{};
      value_0.clear();
      auto count_1 = in.read_varint();
      if (!count_1) return std::unexpected{std::move(count_1.error())};
      for (std::uint32_t index_1 = 0; index_1 < *count_1; ++index_1) {
        std::string value_1{};
        auto value_2 = in.read_string(32767);
        if (!value_2) return std::unexpected{std::move(value_2.error())};
        value_1 = std::move(*value_2);
        value_0.push_back(std::move(value_1));
      }
      value.players = std::move(value_0);
    } else {
      value.players.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_permissions(::refrain::net::writer &out, const permissions &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.defaults.has_value());
    if (value.defaults.has_value()) {
      if (auto written = ::refrain::server::config::encode_permission_defaults(out, value.defaults.value()); !written) {
        return written;
      }
    }
  }
  {
    out.write_bool(value.op.has_value());
    if (value.op.has_value()) {
      if (auto written = ::refrain::server::config::encode_operator_rules(out, value.op.value()); !written) {
        return written;
      }
    }
  }
  {
    out.write_bool(value.ops.has_value());
    if (value.ops.has_value()) {
      if (auto written = ::refrain::server::config::encode_operator_list(out, value.ops.value()); !written) {
        return written;
      }
    }
  }
  {
    out.write_bool(value.grants.has_value());
    if (value.grants.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.grants.value().size()));
      for (const auto &entry_1 : value.grants.value()) {
        if (auto written = out.write_string(entry_1.first, 32767); !written) {
          return written;
        }
        out.write_varint(static_cast<std::uint32_t>(entry_1.second.size()));
        for (const auto &item_2 : entry_1.second) {
          if (auto written = out.write_string(item_2, 32767); !written) {
            return written;
          }
        }
      }
    }
  }
  {
    out.write_bool(value.groups.has_value());
    if (value.groups.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.groups.value().size()));
      for (const auto &entry_1 : value.groups.value()) {
        if (auto written = out.write_string(entry_1.first, 32767); !written) {
          return written;
        }
        out.write_varint(static_cast<std::uint32_t>(entry_1.second.size()));
        for (const auto &item_2 : entry_1.second) {
          if (auto written = out.write_string(item_2, 32767); !written) {
            return written;
          }
        }
      }
    }
  }
  {
    out.write_bool(value.contexts.has_value());
    if (value.contexts.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.contexts.value().size()));
      for (const auto &entry_1 : value.contexts.value()) {
        if (auto written = out.write_string(entry_1.first, 32767); !written) {
          return written;
        }
        out.write_varint(static_cast<std::uint32_t>(entry_1.second.size()));
        for (const auto &entry_2 : entry_1.second) {
          if (auto written = out.write_string(entry_2.first, 32767); !written) {
            return written;
          }
          if (auto written = out.write_string(entry_2.second, 32767); !written) {
            return written;
          }
        }
      }
    }
  }
  {
    out.write_bool(value.context_grants.has_value());
    if (value.context_grants.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.context_grants.value().size()));
      for (const auto &entry_1 : value.context_grants.value()) {
        if (auto written = out.write_string(entry_1.first, 32767); !written) {
          return written;
        }
        out.write_varint(static_cast<std::uint32_t>(entry_1.second.size()));
        for (const auto &entry_2 : entry_1.second) {
          if (auto written = out.write_string(entry_2.first, 32767); !written) {
            return written;
          }
          out.write_varint(static_cast<std::uint32_t>(entry_2.second.size()));
          for (const auto &item_3 : entry_2.second) {
            if (auto written = out.write_string(item_3, 32767); !written) {
              return written;
            }
          }
        }
      }
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_permissions(::refrain::net::reader &in, permissions &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      ::refrain::server::config::permission_defaults value_0{};
      if (auto decoded = ::refrain::server::config::decode_permission_defaults(in, value_0); !decoded) {
        return std::unexpected{std::move(decoded.error())};
      }
      value.defaults = std::move(value_0);
    } else {
      value.defaults.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      ::refrain::server::config::operator_rules value_0{};
      if (auto decoded = ::refrain::server::config::decode_operator_rules(in, value_0); !decoded) {
        return std::unexpected{std::move(decoded.error())};
      }
      value.op = std::move(value_0);
    } else {
      value.op.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      ::refrain::server::config::operator_list value_0{};
      if (auto decoded = ::refrain::server::config::decode_operator_list(in, value_0); !decoded) {
        return std::unexpected{std::move(decoded.error())};
      }
      value.ops = std::move(value_0);
    } else {
      value.ops.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::map<std::string, std::vector<std::string>> value_0{};
      auto count_1 = in.read_varint();
      if (!count_1) return std::unexpected{std::move(count_1.error())};
      value_0.clear();
      for (std::uint32_t index_1 = 0; index_1 < *count_1; ++index_1) {
        std::string map_key_1{};
        auto value_2 = in.read_string(32767);
        if (!value_2) return std::unexpected{std::move(value_2.error())};
        map_key_1 = std::move(*value_2);
        std::vector<std::string> map_value_1{};
        map_value_1.clear();
        auto count_3 = in.read_varint();
        if (!count_3) return std::unexpected{std::move(count_3.error())};
        for (std::uint32_t index_3 = 0; index_3 < *count_3; ++index_3) {
          std::string value_3{};
          auto value_4 = in.read_string(32767);
          if (!value_4) return std::unexpected{std::move(value_4.error())};
          value_3 = std::move(*value_4);
          map_value_1.push_back(std::move(value_3));
        }
        value_0.emplace(std::move(map_key_1), std::move(map_value_1));
      }
      value.grants = std::move(value_0);
    } else {
      value.grants.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::map<std::string, std::vector<std::string>> value_0{};
      auto count_1 = in.read_varint();
      if (!count_1) return std::unexpected{std::move(count_1.error())};
      value_0.clear();
      for (std::uint32_t index_1 = 0; index_1 < *count_1; ++index_1) {
        std::string map_key_1{};
        auto value_2 = in.read_string(32767);
        if (!value_2) return std::unexpected{std::move(value_2.error())};
        map_key_1 = std::move(*value_2);
        std::vector<std::string> map_value_1{};
        map_value_1.clear();
        auto count_3 = in.read_varint();
        if (!count_3) return std::unexpected{std::move(count_3.error())};
        for (std::uint32_t index_3 = 0; index_3 < *count_3; ++index_3) {
          std::string value_3{};
          auto value_4 = in.read_string(32767);
          if (!value_4) return std::unexpected{std::move(value_4.error())};
          value_3 = std::move(*value_4);
          map_value_1.push_back(std::move(value_3));
        }
        value_0.emplace(std::move(map_key_1), std::move(map_value_1));
      }
      value.groups = std::move(value_0);
    } else {
      value.groups.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::map<std::string, std::map<std::string, std::string>> value_0{};
      auto count_1 = in.read_varint();
      if (!count_1) return std::unexpected{std::move(count_1.error())};
      value_0.clear();
      for (std::uint32_t index_1 = 0; index_1 < *count_1; ++index_1) {
        std::string map_key_1{};
        auto value_2 = in.read_string(32767);
        if (!value_2) return std::unexpected{std::move(value_2.error())};
        map_key_1 = std::move(*value_2);
        std::map<std::string, std::string> map_value_1{};
        auto count_3 = in.read_varint();
        if (!count_3) return std::unexpected{std::move(count_3.error())};
        map_value_1.clear();
        for (std::uint32_t index_3 = 0; index_3 < *count_3; ++index_3) {
          std::string map_key_3{};
          auto value_4 = in.read_string(32767);
          if (!value_4) return std::unexpected{std::move(value_4.error())};
          map_key_3 = std::move(*value_4);
          std::string map_value_3{};
          auto value_5 = in.read_string(32767);
          if (!value_5) return std::unexpected{std::move(value_5.error())};
          map_value_3 = std::move(*value_5);
          map_value_1.emplace(std::move(map_key_3), std::move(map_value_3));
        }
        value_0.emplace(std::move(map_key_1), std::move(map_value_1));
      }
      value.contexts = std::move(value_0);
    } else {
      value.contexts.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::map<std::string, std::map<std::string, std::vector<std::string>>> value_0{};
      auto count_1 = in.read_varint();
      if (!count_1) return std::unexpected{std::move(count_1.error())};
      value_0.clear();
      for (std::uint32_t index_1 = 0; index_1 < *count_1; ++index_1) {
        std::string map_key_1{};
        auto value_2 = in.read_string(32767);
        if (!value_2) return std::unexpected{std::move(value_2.error())};
        map_key_1 = std::move(*value_2);
        std::map<std::string, std::vector<std::string>> map_value_1{};
        auto count_3 = in.read_varint();
        if (!count_3) return std::unexpected{std::move(count_3.error())};
        map_value_1.clear();
        for (std::uint32_t index_3 = 0; index_3 < *count_3; ++index_3) {
          std::string map_key_3{};
          auto value_4 = in.read_string(32767);
          if (!value_4) return std::unexpected{std::move(value_4.error())};
          map_key_3 = std::move(*value_4);
          std::vector<std::string> map_value_3{};
          map_value_3.clear();
          auto count_5 = in.read_varint();
          if (!count_5) return std::unexpected{std::move(count_5.error())};
          for (std::uint32_t index_5 = 0; index_5 < *count_5; ++index_5) {
            std::string value_5{};
            auto value_6 = in.read_string(32767);
            if (!value_6) return std::unexpected{std::move(value_6.error())};
            value_5 = std::move(*value_6);
            map_value_3.push_back(std::move(value_5));
          }
          map_value_1.emplace(std::move(map_key_3), std::move(map_value_3));
        }
        value_0.emplace(std::move(map_key_1), std::move(map_value_1));
      }
      value.context_grants = std::move(value_0);
    } else {
      value.context_grants.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_signature_options(::refrain::net::writer &out, const signature_options &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.require);
  }
  {
    if (auto written = out.write_string(value.policy, 32767); !written) {
      return written;
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_signature_options(::refrain::net::reader &in, signature_options &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.require = *value_0;
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.policy = std::move(*value_0);
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_install_options(::refrain::net::writer &out, const install_options &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.allow_downgrade);
  }
  {
    out.write_bool(value.replace_same_version);
  }
  {
    out.write_bool(value.keep_signer_pin);
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_install_options(::refrain::net::reader &in, install_options &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.allow_downgrade = *value_0;
  }
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.replace_same_version = *value_0;
  }
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.keep_signer_pin = *value_0;
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_key_rotation(::refrain::net::writer &out, const key_rotation &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    if (auto written = out.write_string(value.old_key_id, 32767); !written) {
      return written;
    }
  }
  {
    if (auto written = out.write_string(value.new_key_id, 32767); !written) {
      return written;
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_key_rotation(::refrain::net::reader &in, key_rotation &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.old_key_id = std::move(*value_0);
  }
  {
    auto value_0 = in.read_string(32767);
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.new_key_id = std::move(*value_0);
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_mods(::refrain::net::writer &out, const mods &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.signature.has_value());
    if (value.signature.has_value()) {
      if (auto written = ::refrain::server::config::encode_signature_options(out, value.signature.value()); !written) {
        return written;
      }
    }
  }
  {
    out.write_bool(value.install.has_value());
    if (value.install.has_value()) {
      if (auto written = ::refrain::server::config::encode_install_options(out, value.install.value()); !written) {
        return written;
      }
    }
  }
  {
    out.write_bool(value.trust.has_value());
    if (value.trust.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.trust.value().size()));
      for (const auto &entry_1 : value.trust.value()) {
        if (auto written = out.write_string(entry_1.first, 32767); !written) {
          return written;
        }
        if (auto written = out.write_string(entry_1.second, 32767); !written) {
          return written;
        }
      }
    }
  }
  {
    out.write_bool(value.rotation.has_value());
    if (value.rotation.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.rotation.value().size()));
      for (const auto &entry_1 : value.rotation.value()) {
        if (auto written = out.write_string(entry_1.first, 32767); !written) {
          return written;
        }
        if (auto written = ::refrain::server::config::encode_key_rotation(out, entry_1.second); !written) {
          return written;
        }
      }
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_mods(::refrain::net::reader &in, mods &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      ::refrain::server::config::signature_options value_0{};
      if (auto decoded = ::refrain::server::config::decode_signature_options(in, value_0); !decoded) {
        return std::unexpected{std::move(decoded.error())};
      }
      value.signature = std::move(value_0);
    } else {
      value.signature.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      ::refrain::server::config::install_options value_0{};
      if (auto decoded = ::refrain::server::config::decode_install_options(in, value_0); !decoded) {
        return std::unexpected{std::move(decoded.error())};
      }
      value.install = std::move(value_0);
    } else {
      value.install.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::map<std::string, std::string> value_0{};
      auto count_1 = in.read_varint();
      if (!count_1) return std::unexpected{std::move(count_1.error())};
      value_0.clear();
      for (std::uint32_t index_1 = 0; index_1 < *count_1; ++index_1) {
        std::string map_key_1{};
        auto value_2 = in.read_string(32767);
        if (!value_2) return std::unexpected{std::move(value_2.error())};
        map_key_1 = std::move(*value_2);
        std::string map_value_1{};
        auto value_3 = in.read_string(32767);
        if (!value_3) return std::unexpected{std::move(value_3.error())};
        map_value_1 = std::move(*value_3);
        value_0.emplace(std::move(map_key_1), std::move(map_value_1));
      }
      value.trust = std::move(value_0);
    } else {
      value.trust.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::map<std::string, ::refrain::server::config::key_rotation> value_0{};
      auto count_1 = in.read_varint();
      if (!count_1) return std::unexpected{std::move(count_1.error())};
      value_0.clear();
      for (std::uint32_t index_1 = 0; index_1 < *count_1; ++index_1) {
        std::string map_key_1{};
        auto value_2 = in.read_string(32767);
        if (!value_2) return std::unexpected{std::move(value_2.error())};
        map_key_1 = std::move(*value_2);
        ::refrain::server::config::key_rotation map_value_1{};
        if (auto decoded = ::refrain::server::config::decode_key_rotation(in, map_value_1); !decoded) {
          return std::unexpected{std::move(decoded.error())};
        }
        value_0.emplace(std::move(map_key_1), std::move(map_value_1));
      }
      value.rotation = std::move(value_0);
    } else {
      value.rotation.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_lifecycle_options(::refrain::net::writer &out, const lifecycle_options &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.hot_install);
  }
  {
    out.write_bool(value.hot_reload);
  }
  {
    out.write_bool(value.hot_reload_data);
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_lifecycle_options(::refrain::net::reader &in, lifecycle_options &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.hot_install = *value_0;
  }
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.hot_reload = *value_0;
  }
  {
    auto value_0 = in.read_bool();
    if (!value_0) return std::unexpected{std::move(value_0.error())};
    value.hot_reload_data = *value_0;
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_legacy_admin(::refrain::net::writer &out, const legacy_admin &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.operators.has_value());
    if (value.operators.has_value()) {
      out.write_varint(static_cast<std::uint32_t>(value.operators.value().size()));
      for (const auto &item_1 : value.operators.value()) {
        if (auto written = out.write_string(item_1, 32767); !written) {
          return written;
        }
      }
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_legacy_admin(::refrain::net::reader &in, legacy_admin &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      std::vector<std::string> value_0{};
      value_0.clear();
      auto count_1 = in.read_varint();
      if (!count_1) return std::unexpected{std::move(count_1.error())};
      for (std::uint32_t index_1 = 0; index_1 < *count_1; ++index_1) {
        std::string value_1{};
        auto value_2 = in.read_string(32767);
        if (!value_2) return std::unexpected{std::move(value_2.error())};
        value_1 = std::move(*value_2);
        value_0.push_back(std::move(value_1));
      }
      value.operators = std::move(value_0);
    } else {
      value.operators.reset();
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto encode_mods_admin(::refrain::net::writer &out, const mods_admin &value) -> ::refrain::status {
  static_cast<void>(out);
  static_cast<void>(value);
  {
    out.write_bool(value.lifecycle.has_value());
    if (value.lifecycle.has_value()) {
      if (auto written = ::refrain::server::config::encode_lifecycle_options(out, value.lifecycle.value()); !written) {
        return written;
      }
    }
  }
  {
    out.write_bool(value.admin.has_value());
    if (value.admin.has_value()) {
      if (auto written = ::refrain::server::config::encode_legacy_admin(out, value.admin.value()); !written) {
        return written;
      }
    }
  }
  return ::refrain::status_ok();
}

[[nodiscard]] inline auto decode_mods_admin(::refrain::net::reader &in, mods_admin &value) -> ::refrain::status {
  static_cast<void>(in);
  static_cast<void>(value);
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      ::refrain::server::config::lifecycle_options value_0{};
      if (auto decoded = ::refrain::server::config::decode_lifecycle_options(in, value_0); !decoded) {
        return std::unexpected{std::move(decoded.error())};
      }
      value.lifecycle = std::move(value_0);
    } else {
      value.lifecycle.reset();
    }
  }
  {
    auto present_0 = in.read_bool();
    if (!present_0) return std::unexpected{std::move(present_0.error())};
    if (*present_0) {
      ::refrain::server::config::legacy_admin value_0{};
      if (auto decoded = ::refrain::server::config::decode_legacy_admin(in, value_0); !decoded) {
        return std::unexpected{std::move(decoded.error())};
      }
      value.admin = std::move(value_0);
    } else {
      value.admin.reset();
    }
  }
  return ::refrain::status_ok();
}

} // namespace refrain::server::config

#endif // REFRAIN_GENERATED_CPP_REFRAIN_SCHEMA_SERVER_CONFIG_HPP
