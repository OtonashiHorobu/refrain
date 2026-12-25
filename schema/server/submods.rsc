// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Configuration schemas for the built-in server submods. The server runtime
// reads the validated overlay configuration table for each submod and applies
// its fields when the submod activation runs.

module refrain::server::submods;
version 1;

/// Console command submod configuration.
struct console_config {
    /// Register the `console` command; false leaves the command unregistered.
    register_command: optional<bool>;
}

/// Session lifecycle observer submod configuration.
struct session_config {
    /// Observe session join events.
    join_events: optional<bool>;
    /// Observe session leave events.
    leave_events: optional<bool>;
}

/// Server-list status provider submod configuration.
struct status_config {
    /// Publish the status provider slot; false leaves it empty.
    provider_slot: optional<bool>;
}

/// Tab list provider and encoder submod configuration.
struct tab_config {
    /// Publish the tab provider slot; false leaves it empty.
    provider_slot: optional<bool>;
    /// Publish the tab encoder slot; false leaves it empty.
    encoder_slot: optional<bool>;
}

/// Broadcast wiring submod configuration.
struct broadcast_config {
    /// Tick interval between world-time broadcasts; 0 is rejected.
    world_time_interval_ticks: optional<u32>;
}

/// Chunk streaming submod configuration.
struct chunks_config {
    /// Tick interval between chunk ticks; 0 is rejected.
    tick_interval: optional<u32>;
}

/// Command bridge submod configuration.
struct commands_config {
    /// Publish the network command bridge slot; false leaves it empty.
    bridge: optional<bool>;
}
