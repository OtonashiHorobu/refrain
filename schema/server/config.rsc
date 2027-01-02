// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

module refrain::server::config;
version 1;

struct log_options {
    level: string = "info";
}

struct host {
    banner: string = "auto";
    logging: optional<log_options>;
}

struct runtime {
    watchdog_timeout_ms: u32 = 5000;
    #[range(1, 4294967295)] generation_min_credits: u32 = 1;
    #[range(1, 4294967295)] generation_max_credits: u32 = 8;
}

struct world {
    path: string = "world";
    level_name: string = "world";
    allow_nether: bool = true;
}

struct storage {
    #[range(1, 19)] zstd_level: i32 = 3;
    #[range(1, 19)] zstd_near_level: i32 = 1;
    #[range(1, 19)] zstd_mid_level: i32 = 3;
    #[range(1, 19)] zstd_far_level: i32 = 6;
    #[range(0, 2147483647)] zstd_near_radius: i32 = 2;
    #[range(0, 2147483647)] zstd_mid_radius: i32 = 8;
    autosave_interval_ticks: u64 = 6000;
    compact_interval_ticks: u64 = 0;
    store_compact_interval_ticks: u64 = 0;
    compact_min_bytes: u64 = 1048576;
    #[range(0, 100)] compact_garbage_percent: u32 = 40;
}

struct status_options {
    enabled: bool = true;
    motd: string = "A Refrain Server";
    #[range(0, 1000000)] max_players: i32 = 20;
}

struct broadcast_options {
    info_bytes_per_tick: i64 = 1048576;
    queued_info_bytes: i64 = 33554432;
    visibility_pairs_per_tick: i64 = 100000;
    spawns_per_tick: i64 = 8000;
}

struct stream_options {
    max_connection_backlog: i64 = 1048576;
    max_total_backlog: i64 = 67108864;
}

struct network {
    bind_host: string = "0.0.0.0";
    port: u16 = 25565;
    online_mode: bool = true;
    prevent_proxy_connections: bool = false;
    enforce_secure_profile: bool = false;
    #[range(-1, 2147483647)] compression_threshold: i32 = 256;
    #[range(2, 32)] view_distance: i32 = 10;
    #[range(2, 32)] simulation_distance: i32 = 10;
    #[range(1, 2147483647)] entity_tracking_range: i32 = 512;
    transport_instance: string = "asio_tcp";
    /// The active protocol determines the default instance.
    protocol_instance: optional<string>;
    session_server: string = "https://sessionserver.mojang.com";
    #[range(1, 60000)] auth_timeout_ms: i32 = 5000;
    #[range(0, 2147483647)] rate_limit: i32 = 500;
    #[range(0, 35791394)] player_idle_timeout: i32 = 0;
    teleport_confirmation: string = "vanilla";
    #[range(1000, 600000)] login_timeout_ms: i32 = 30000;
    /// When omitted, reserve eight connections beyond the player limit.
    #[range(1, 1000000)] max_connections: optional<u32>;
    #[range(1024, 2097154)] pre_play_buffer_bytes: u32 = 65536;
    #[range(1, 1000000)] max_inbound_packets: u32 = 256;
    #[range(1, 268435456)] max_inbound_bytes: u32 = 1048576;
    #[range(1, 10000000)] max_inbound_packets_total: u32 = 8192;
    #[range(1, 1073741824)] max_inbound_bytes_total: u32 = 8388608;
    #[range(1, 1000000)] max_connection_tasks: u32 = 64;
    #[range(1, 268435456)] max_connection_task_bytes: u32 = 1048576;
    #[range(1, 600000)] connection_task_drain_ms: u32 = 1000;
    resource_pack_directory: string = "";
    resource_pack_base_url: string = "";
    resource_pack_host: string = "";
    resource_pack_required: bool = false;
    resource_pack_prompt: string = "";
    resource_pack_description: string = "";
    #[range(0, 2147483647)] resource_pack_format: i32 = 0;
    #[range(0, 2147483647)] resource_pack_min_format: i32 = 0;
    #[range(0, 2147483647)] resource_pack_max_format: i32 = 0;
    resource_pack_max_archive_bytes: u64 = 0;
    resource_pack_max_content_bytes: u64 = 0;
    status: optional<status_options>;
    broadcast: optional<broadcast_options>;
    chunk_stream: optional<stream_options>;
}

struct permission_defaults {
    default: string = "deny";
    nodes: optional<array<string>>;
}

struct operator_rules {
    #[range(0, 4)] min_level: u8 = 1;
    nodes: optional<array<string>>;
}

struct operator_list {
    players: optional<array<string>>;
}

struct permissions {
    defaults: optional<permission_defaults>;
    op: optional<operator_rules>;
    ops: optional<operator_list>;
    grants: optional<map<string, array<string>>>;
    groups: optional<map<string, array<string>>>;
    contexts: optional<map<string, map<string, string>>>;
    context_grants: optional<map<string, map<string, array<string>>>>;
}

struct signature_options {
    require: bool = true;
    policy: string = "strict";
}

struct install_options {
    allow_downgrade: bool = false;
    replace_same_version: bool = false;
    keep_signer_pin: bool = false;
}

struct key_rotation {
    old_key_id: string;
    new_key_id: string;
}

struct mods {
    signature: optional<signature_options>;
    install: optional<install_options>;
    trust: optional<map<string, string>>;
    rotation: optional<map<string, key_rotation>>;
}

struct lifecycle_options {
    hot_install: bool = false;
    hot_reload: bool = false;
    hot_reload_data: bool = false;
}

/// Accepted for migration diagnostics only; this list grants no rights.
struct legacy_admin {
    operators: optional<array<string>>;
}

struct mods_admin {
    lifecycle: optional<lifecycle_options>;
    admin: optional<legacy_admin>;
}
