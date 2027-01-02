// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: 8d1fec304c2c9a5d

#ifndef REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_WORLD_ABI_H
#define REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_WORLD_ABI_H

#include <refrain/contracts/abi.h>
#include <refrain/contracts/core_abi.h>
#include <refrain/contracts/services/sim_abi.h>
#include <refrain/contracts/services/storage_abi.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct refrain_services_world_world_config refrain_services_world_world_config;
typedef struct refrain_services_world_world_capabilities refrain_services_world_world_capabilities;
typedef struct refrain_services_world_level_info refrain_services_world_level_info;
typedef struct refrain_services_world_level_projection refrain_services_world_level_projection;
typedef struct refrain_services_world_zstd_policy refrain_services_world_zstd_policy;
typedef struct refrain_services_world_spawn_check refrain_services_world_spawn_check;
typedef struct refrain_services_world_surface_spawn refrain_services_world_surface_spawn;
typedef struct refrain_services_world_resident_column refrain_services_world_resident_column;
typedef struct refrain_services_world_chunk_payload refrain_services_world_chunk_payload;
typedef struct refrain_services_world_snapshot_payload refrain_services_world_snapshot_payload;
typedef struct refrain_services_world_snapshot_batch refrain_services_world_snapshot_batch;
typedef struct refrain_services_world_snapshot_capture_entry refrain_services_world_snapshot_capture_entry;
typedef struct refrain_services_world_snapshot_capture_batch refrain_services_world_snapshot_capture_batch;
typedef struct refrain_services_world_snapshot_encoded refrain_services_world_snapshot_encoded;
typedef struct refrain_services_world_snapshot_ack refrain_services_world_snapshot_ack;
typedef struct refrain_services_world_gameplay_settings refrain_services_world_gameplay_settings;
typedef struct refrain_services_world_clock_state refrain_services_world_clock_state;
typedef struct refrain_services_world_item_rule refrain_services_world_item_rule;
typedef struct refrain_services_world_object_store_stats refrain_services_world_object_store_stats;
typedef struct refrain_services_world_world_compact refrain_services_world_world_compact;
typedef struct refrain_services_world_palette_maintenance_report refrain_services_world_palette_maintenance_report;

typedef uint32_t refrain_services_world_world_error; // enum 'world_error'
#define REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED ((refrain_services_world_world_error)(1))
#define REFRAIN_SERVICES_WORLD_WORLD_ERROR_OUT_OF_BOUNDS ((refrain_services_world_world_error)(2))
#define REFRAIN_SERVICES_WORLD_WORLD_ERROR_NOT_IMPLEMENTED ((refrain_services_world_world_error)(3))
#define REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL ((refrain_services_world_world_error)(4))
#define REFRAIN_SERVICES_WORLD_WORLD_ERROR_ALREADY_OPEN ((refrain_services_world_world_error)(5))
#define REFRAIN_SERVICES_WORLD_WORLD_ERROR_OPEN_FAILED ((refrain_services_world_world_error)(6))
#define REFRAIN_SERVICES_WORLD_WORLD_ERROR_STORAGE_UNAVAILABLE ((refrain_services_world_world_error)(7))
#define REFRAIN_SERVICES_WORLD_WORLD_ERROR_ALREADY_EXISTS ((refrain_services_world_world_error)(8))

// Kind of residency ticket held on a chunk column.
typedef uint32_t refrain_services_world_ticket_kind; // enum 'ticket_kind'
#define REFRAIN_SERVICES_WORLD_TICKET_KIND_PLAYER ((refrain_services_world_ticket_kind)(0))
#define REFRAIN_SERVICES_WORLD_TICKET_KIND_SPAWN ((refrain_services_world_ticket_kind)(1))
#define REFRAIN_SERVICES_WORLD_TICKET_KIND_FORCED ((refrain_services_world_ticket_kind)(2))
#define REFRAIN_SERVICES_WORLD_TICKET_KIND_PORTAL ((refrain_services_world_ticket_kind)(3))

typedef struct refrain_services_world_slice_snapshot_payload {
    const refrain_services_world_snapshot_payload *data;
    uint64_t len;
} refrain_services_world_slice_snapshot_payload; // slice<snapshot_payload>

typedef struct refrain_services_world_slice_snapshot_capture_entry {
    const refrain_services_world_snapshot_capture_entry *data;
    uint64_t len;
} refrain_services_world_slice_snapshot_capture_entry; // slice<snapshot_capture_entry>

typedef struct refrain_services_world_slice_snapshot_ack {
    const refrain_services_world_snapshot_ack *data;
    uint64_t len;
} refrain_services_world_slice_snapshot_ack; // slice<snapshot_ack>

typedef struct refrain_services_world_slice_item_rule {
    const refrain_services_world_item_rule *data;
    uint64_t len;
} refrain_services_world_slice_item_rule; // slice<item_rule>

struct refrain_services_world_world_config {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    // The store the world persists through. The runtime opened it once from
    // the level directory and passes the same handle to every provider of the
    // composition; the provider never opens the directory itself.
    refrain_services_storage_storage_handle storage;
    // Deterministic seed for the provider's RNG stream.
    int64_t seed;
    // The live aggregate this provider borrows from the simulation provider
    // the runtime opened first. The simulation provider owns it: it created
    // the aggregate for this composition and destroys it when its own world
    // closes, which the runtime guarantees happens after `close_world` here.
    // A provider that keeps its own copy of the world ignores this field; a
    // provider that cannot run on the aggregate it was handed fails
    // `open_world` with `storage_unavailable` instead of opening a second
    // world over the same store. Appended at a minor version: a provider
    // built against the older layout never sees it.
    refrain_services_sim_sim_aggregate aggregate;
}; // refrain_services_world_world_config size = 96
#define REFRAIN_SERVICES_WORLD_WORLD_CONFIG_SIZE ((uint32_t)sizeof(refrain_services_world_world_config))

// What the world provider declares about how its state is served.
struct refrain_services_world_world_capabilities {
    uint32_t struct_size;
    // True when the provider's world state is the runtime's own in-process
    // aggregate, so the runtime may serve world operations on that object
    // without marshalling every call through this table. A provider that
    // keeps state a borrowed aggregate cannot see — its own caches,
    // per-world overlays, out-of-process storage — must report false, or the
    // direct path would hide that state.
    uint8_t in_process_world;
    uint8_t reserved_0[3];
}; // refrain_services_world_world_capabilities size = 8
#define REFRAIN_SERVICES_WORLD_WORLD_CAPABILITIES_SIZE ((uint32_t)sizeof(refrain_services_world_world_capabilities))

// Read-only projection of the world's level record. A provider resolves it
// from the store it was handed; nothing here lets a provider open the level
// directory itself.
struct refrain_services_world_level_info {
    uint32_t struct_size;
    // `DataVersion` of the saved level.
    int32_t data_version;
    // World generation seed.
    int64_t seed;
    // Spawn position in block coordinates.
    int32_t spawn_x;
    int32_t spawn_y;
    int32_t spawn_z;
    uint8_t reserved_0[4];
    // `Time` of the saved level.
    int64_t time;
    // `LevelName` as stored; empty when the tag is absent.
    refrain_str level_name;
    // `GameType`: 0 survival, 1 creative, 2 adventure, 3 spectator.
    int32_t game_mode;
    // `hardcore` (vanilla stores it as a byte).
    uint8_t hardcore;
    uint8_t reserved_1[3];
    // `Difficulty`: 0 peaceful, 1 easy, 2 normal, 3 hard.
    int32_t difficulty;
    // `DifficultyLocked` (vanilla stores it as a byte).
    uint8_t difficulty_locked;
    uint8_t reserved_2[3];
}; // refrain_services_world_level_info size = 72
#define REFRAIN_SERVICES_WORLD_LEVEL_INFO_SIZE ((uint32_t)sizeof(refrain_services_world_level_info))

// Boot projection of the world level. `has_chunks` is true once the store
// holds a chunk, which tells the runtime that the spawn area does not need to
// be filled.
struct refrain_services_world_level_projection {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_services_world_level_info level;
    uint8_t has_chunks;
    uint8_t reserved_1[7];
}; // refrain_services_world_level_projection size = 88
#define REFRAIN_SERVICES_WORLD_LEVEL_PROJECTION_SIZE ((uint32_t)sizeof(refrain_services_world_level_projection))

// Distance-adaptive zstd settings a provider applies to the chunks it stores.
// Levels are zstd compression levels; radii are horizontal chunk distances
// from the player. A chunk inside `near_radius` is stored with `near_level`,
// one inside `mid_radius` with `mid_level`, and everything beyond with
// `far_level`.
struct refrain_services_world_zstd_policy {
    uint32_t struct_size;
    int32_t near_level;
    int32_t mid_level;
    int32_t far_level;
    int32_t near_radius;
    int32_t mid_radius;
}; // refrain_services_world_zstd_policy size = 24
#define REFRAIN_SERVICES_WORLD_ZSTD_POLICY_SIZE ((uint32_t)sizeof(refrain_services_world_zstd_policy))

// Result of checking the stored column that holds a position for a spawn
// body. `stored` is false when no stored column holds the position.
struct refrain_services_world_spawn_check {
    uint32_t struct_size;
    uint8_t stored;
    uint8_t free;
    uint8_t reserved_0[2];
}; // refrain_services_world_spawn_check size = 8
#define REFRAIN_SERVICES_WORLD_SPAWN_CHECK_SIZE ((uint32_t)sizeof(refrain_services_world_spawn_check))

// Surface spawn position selected from stored columns, or `found = false`
// when no supported cell exists in the search square.
struct refrain_services_world_surface_spawn {
    uint32_t struct_size;
    uint8_t found;
    uint8_t reserved_0[3];
    int32_t x;
    int32_t y;
    int32_t z;
}; // refrain_services_world_surface_spawn size = 20
#define REFRAIN_SERVICES_WORLD_SURFACE_SPAWN_SIZE ((uint32_t)sizeof(refrain_services_world_surface_spawn))

// One loaded column that holds no ticket, as the residency sweep sees it.
struct refrain_services_world_resident_column {
    uint32_t struct_size;
    refrain_core_chunk_pos pos;
    uint8_t dirty;
    uint8_t reserved_0[3];
}; // refrain_services_world_resident_column size = 20
#define REFRAIN_SERVICES_WORLD_RESIDENT_COLUMN_SIZE ((uint32_t)sizeof(refrain_services_world_resident_column))

// One loaded column encoded for a consumer that keeps no in-process world.
// The payload is the canonical RWF chunk TLV with inline palette keys; the
// consumer resolves the palette keys to its runtime ids through `intern_block`.
struct refrain_services_world_chunk_payload {
    uint32_t struct_size;
    refrain_core_chunk_pos pos;
    uint64_t revision;
    uint8_t dirty;
    uint8_t reserved_0[7];
    refrain_bytes payload;
}; // refrain_services_world_chunk_payload size = 48
#define REFRAIN_SERVICES_WORLD_CHUNK_PAYLOAD_SIZE ((uint32_t)sizeof(refrain_services_world_chunk_payload))

// One detached dirty column queued for the store writer. The payload is the
// canonical RWF chunk TLV with inline palette keys.
struct refrain_services_world_snapshot_payload {
    uint32_t struct_size;
    refrain_core_chunk_pos pos;
    uint64_t revision;
    int32_t zstd_level;
    uint8_t reserved_0[4];
    refrain_bytes payload;
}; // refrain_services_world_snapshot_payload size = 48
#define REFRAIN_SERVICES_WORLD_SNAPSHOT_PAYLOAD_SIZE ((uint32_t)sizeof(refrain_services_world_snapshot_payload))

// Borrowed batch of dirty columns; valid until the next snapshot call.
struct refrain_services_world_snapshot_batch {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_services_world_slice_snapshot_payload entries;
}; // refrain_services_world_snapshot_batch size = 24
#define REFRAIN_SERVICES_WORLD_SNAPSHOT_BATCH_SIZE ((uint32_t)sizeof(refrain_services_world_snapshot_batch))

// Lightweight descriptor of one captured dirty column. The provider keeps
// the detached copy behind `token` until `snapshot_encode` or
// `snapshot_release` consumes it.
struct refrain_services_world_snapshot_capture_entry {
    uint32_t struct_size;
    refrain_core_chunk_pos pos;
    uint64_t revision;
    int32_t zstd_level;
    uint8_t reserved_0[4];
    uint64_t token;
}; // refrain_services_world_snapshot_capture_entry size = 40
#define REFRAIN_SERVICES_WORLD_SNAPSHOT_CAPTURE_ENTRY_SIZE ((uint32_t)sizeof(refrain_services_world_snapshot_capture_entry))

// Borrowed batch of dirty column descriptors; valid until the next snapshot
// capture call.
struct refrain_services_world_snapshot_capture_batch {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_services_world_slice_snapshot_capture_entry entries;
}; // refrain_services_world_snapshot_capture_batch size = 24
#define REFRAIN_SERVICES_WORLD_SNAPSHOT_CAPTURE_BATCH_SIZE ((uint32_t)sizeof(refrain_services_world_snapshot_capture_batch))

// One captured dirty column encoded for the store writer. The payload is the
// canonical RWF chunk TLV with inline palette keys.
struct refrain_services_world_snapshot_encoded {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_bytes payload;
}; // refrain_services_world_snapshot_encoded size = 24
#define REFRAIN_SERVICES_WORLD_SNAPSHOT_ENCODED_SIZE ((uint32_t)sizeof(refrain_services_world_snapshot_encoded))

// Written snapshot ack: clears the dirty flag while the revision matches.
struct refrain_services_world_snapshot_ack {
    uint32_t struct_size;
    refrain_core_chunk_pos pos;
    uint64_t revision;
}; // refrain_services_world_snapshot_ack size = 24
#define REFRAIN_SERVICES_WORLD_SNAPSHOT_ACK_SIZE ((uint32_t)sizeof(refrain_services_world_snapshot_ack))

// Editable gameplay subset of the level record.
struct refrain_services_world_gameplay_settings {
    uint32_t struct_size;
    int32_t game_mode;
    uint8_t hardcore;
    uint8_t reserved_0[3];
    int32_t difficulty;
    uint8_t difficulty_locked;
    uint8_t reserved_1[3];
}; // refrain_services_world_gameplay_settings size = 20
#define REFRAIN_SERVICES_WORLD_GAMEPLAY_SETTINGS_SIZE ((uint32_t)sizeof(refrain_services_world_gameplay_settings))

// Clock and weather projection of the overworld level.
struct refrain_services_world_clock_state {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    int64_t game_time;
    int64_t total_ticks;
    float partial_tick;
    float rate;
    uint8_t paused;
    uint8_t raining;
    uint8_t thundering;
    uint8_t reserved_1[1];
    int32_t rain_time;
    int32_t thunder_time;
    int32_t clear_weather_time;
    float rain_level;
    float thunder_level;
}; // refrain_services_world_clock_state size = 56
#define REFRAIN_SERVICES_WORLD_CLOCK_STATE_SIZE ((uint32_t)sizeof(refrain_services_world_clock_state))

// One item rule passed by the runtime so a provider can apply the same stack
// limits and durability the first-party item model uses.
struct refrain_services_world_item_rule {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_str name;
    uint16_t max_stack_size;
    uint8_t reserved_1[2];
    uint32_t max_damage;
}; // refrain_services_world_item_rule size = 32
#define REFRAIN_SERVICES_WORLD_ITEM_RULE_SIZE ((uint32_t)sizeof(refrain_services_world_item_rule))

// Statistics of one aux object store after compaction.
struct refrain_services_world_object_store_stats {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    uint64_t objects;
    uint64_t segments;
    uint64_t live_bytes;
    uint64_t garbage_bytes;
}; // refrain_services_world_object_store_stats size = 40
#define REFRAIN_SERVICES_WORLD_OBJECT_STORE_STATS_SIZE ((uint32_t)sizeof(refrain_services_world_object_store_stats))

struct refrain_services_world_world_compact {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_services_world_object_store_stats objects;
    refrain_services_world_object_store_stats blobs;
    uint8_t repaired;
    uint8_t reserved_1[7];
}; // refrain_services_world_world_compact size = 96
#define REFRAIN_SERVICES_WORLD_WORLD_COMPACT_SIZE ((uint32_t)sizeof(refrain_services_world_world_compact))

// Outcome of a completed in-place palette rebuild.
struct refrain_services_world_palette_maintenance_report {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    uint64_t entries_before;
    uint64_t entries_after;
    uint64_t chunks;
    uint64_t regions;
    uint64_t bytes_before;
    uint64_t bytes_after;
    uint8_t recovered;
    uint8_t reserved_1[7];
}; // refrain_services_world_palette_maintenance_report size = 64
#define REFRAIN_SERVICES_WORLD_PALETTE_MAINTENANCE_REPORT_SIZE ((uint32_t)sizeof(refrain_services_world_palette_maintenance_report))

#define REFRAIN_SERVICES_WORLD_SERVICE_ID "refrain:world"
#define REFRAIN_SERVICES_WORLD_ABI_MAJOR 1u
#define REFRAIN_SERVICES_WORLD_ABI_MINOR 7u
#define REFRAIN_SERVICES_WORLD_ABI_PATCH 0u
#define REFRAIN_SERVICES_WORLD_SIDE REFRAIN_SIDE_SERVER
#define REFRAIN_SERVICES_WORLD_THREAD REFRAIN_THREAD_SIM
#define REFRAIN_SERVICES_WORLD_COMPOSITION REFRAIN_COMPOSITION_EXCLUSIVE
#define REFRAIN_SERVICES_WORLD_SCOPE "per_world"
#define REFRAIN_SERVICES_WORLD_ISOLATABLE 1u
#define REFRAIN_SERVICES_WORLD_CAPABILITIES "lighting,heightmaps,block_entities,restart-required"
#define REFRAIN_SERVICES_WORLD_REQUIRES "refrain:core>=1.0.0,refrain:data.packs>=1.0.0,refrain:storage>=2.0.0,refrain:sim>=1.4.0"
#define REFRAIN_SERVICES_WORLD_SERVICE_IDS "refrain:world"

typedef struct refrain_services_world_vtable {
    uint32_t struct_size;
    uint32_t abi_major;
    uint32_t abi_minor;
    uint32_t abi_patch;
    // Open the singleton world over the given store. The provider owns the
    // world until `close_world`; the server hosts exactly one world.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*open_world)(void *self, const refrain_services_world_world_config *config);
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*close_world)(void *self);
    // Borrowed view of a loaded chunk; invalid after the chunk unloads.
    // attributes: #[thread(sim)] #[borrow] #[can_fail]
    refrain_status (*chunk_at)(void *self, const refrain_core_chunk_pos *pos, refrain_core_chunk_view *out_value);
    // Block state id at `pos`; 0 is the provider's air id.
    // attributes: #[thread(sim)]
    uint32_t (*block_at)(void *self, const refrain_core_block_pos *pos);
    // Maximum motion-blocking height at the column, in world Y coordinates.
    // attributes: #[thread(sim)]
    int32_t (*height_at)(void *self, const refrain_core_block_pos *pos);
    // True once the chunk reached the provider's "full" status.
    // attributes: #[thread(any)]
    uint8_t (*is_chunk_loaded)(void *self, const refrain_core_chunk_pos *pos);
    // Batched block mutation; returns the number of applied changes. Changes
    // are committed at the next tick boundary, not immediately.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*apply_block_changes)(void *self, refrain_core_slice_block_change changes, uint32_t *out_value);
    // World tick counter (monotonic, survives save/load).
    // attributes: #[thread(sim)]
    int64_t (*world_tick)(void *self);
    // Read-only boot projection: the level record and whether the world
    // already holds a chunk. The provider answers from the store it was
    // opened over; the level directory stays private to the storage provider.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*level)(void *self, refrain_services_world_level_projection *out_value);
    // Optional. Effective zstd level the provider stores chunks with; a
    // provider that does not apply compression settings leaves the slot
    // empty.
    // attributes: #[thread(sim)]
    int32_t (*zstd_level)(void *self);
    // Optional. Replace the zstd level chunks are stored with. A provider
    // that does not apply compression settings leaves the slot empty, which
    // means the setting does not apply to it rather than that the call
    // failed.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_zstd_level)(void *self, int32_t level);
    // Optional. Replace the distance-adaptive zstd policy. A provider that
    // does not apply compression settings leaves the slot empty, which means
    // the setting does not apply to it rather than that the call failed.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_zstd_policy)(void *self, const refrain_services_world_zstd_policy *policy);
    // Number of chunks the provider keeps resident.
    // attributes: #[thread(sim)]
    uint64_t (*loaded_chunks)(void *self);
    // True when the column is resident in the provider's live world.
    // attributes: #[thread(sim)]
    uint8_t (*column_loaded)(void *self, const refrain_core_chunk_pos *pos);
    // True when the store holds a saved column at `pos`.
    // attributes: #[thread(sim)]
    uint8_t (*chunk_stored)(void *self, const refrain_core_chunk_pos *pos);
    // Add one residency ticket and load the column.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*add_ticket)(void *self, const refrain_core_chunk_pos *pos, refrain_services_world_ticket_kind kind);
    // attributes: #[thread(sim)]
    uint32_t (*ticket_count)(void *self, const refrain_core_chunk_pos *pos);
    // Record one residency ticket without requiring the column to exist.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*hold_ticket)(void *self, const refrain_core_chunk_pos *pos, refrain_services_world_ticket_kind kind);
    // Release one residency ticket.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*remove_ticket)(void *self, const refrain_core_chunk_pos *pos);
    // Flush every dirty column of `positions` and drop it from memory.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*unload_chunks)(void *self, refrain_core_slice_chunk_pos positions, uint8_t commit);
    // Loaded column count in ascending position order.
    // attributes: #[thread(sim)]
    uint64_t (*resident_count)(void *self);
    // Loaded column at `index` in ascending position order.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*resident_at)(void *self, uint64_t index, refrain_core_chunk_pos *pos);
    // Loaded column count with no ticket, in ascending position order.
    // attributes: #[thread(sim)]
    uint64_t (*unticketed_count)(void *self);
    // Unticketed column at `index` in ascending position order.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*unticketed_at)(void *self, uint64_t index, refrain_services_world_resident_column *column);
    // Load or adopt one column and encode its current runtime state as a
    // self-contained payload for a consumer without an in-process world.
    // attributes: #[thread(sim)] #[borrow] #[can_fail]
    refrain_status (*chunk_payload)(void *self, const refrain_core_chunk_pos *pos, refrain_services_world_chunk_payload *out_value);
    // Adopt a generated column encoded by the runtime. Fails with
    // `already_exists` when the column is already loaded.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*chunk_insert)(void *self, const refrain_core_chunk_pos *pos, refrain_bytes payload);
    // Canonical state key for a runtime block-state id; empty when unknown.
    // attributes: #[thread(sim)]
    refrain_str (*block_key)(void *self, uint32_t state);
    // Intern a canonical state key and return its runtime block-state id.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*intern_block)(void *self, refrain_str key, uint32_t *out_value);
    // Number of block-state ids in the provider's registry.
    // attributes: #[thread(sim)]
    uint32_t (*block_state_count)(void *self);
    // Detached encoded snapshot of every dirty column.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*snapshot_pending)(void *self, refrain_services_world_snapshot_batch *out_value);
    // Clear the dirty flag of each acknowledged column whose revision still
    // matches.
    // attributes: #[thread(sim)]
    void (*mark_clean)(void *self, refrain_services_world_slice_snapshot_ack entries);
    // Compact the auxiliary object and blob stores.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*compact_stores)(void *self, refrain_services_world_world_compact *out_value);
    // Compact region files reaching the garbage thresholds.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*compact_regions)(void *self, uint64_t min_bytes, uint32_t min_percent, uint64_t *out_value);
    // Rebuild the world palette in place and return the report.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*rebuild_palette)(void *self, uint32_t threads, refrain_services_world_palette_maintenance_report *out_value);
    // Read the editable gameplay subset of the level record.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*read_gameplay)(void *self, refrain_services_world_gameplay_settings *out_value);
    // Write the editable gameplay subset of the level record.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*write_gameplay)(void *self, const refrain_services_world_gameplay_settings *settings);
    // Reseed the provider's deterministic RNG and weather streams.
    // attributes: #[thread(sim)]
    void (*seed)(void *self, uint64_t value);
    // Optional. Apply the runtime's item rules so the provider's stack
    // limits and durability match the content tables. A provider that owns
    // its item model leaves the slot empty, which means the call does not
    // apply to it rather than that the call failed.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_item_table)(void *self, refrain_services_world_slice_item_rule entries);
    // True while the level record carries an unfinished fresh-world surface
    // spawn resolution.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*spawn_resolution_pending)(void *self, uint8_t *out_value);
    // Set or clear the pending fresh-world spawn resolution marker.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_spawn_resolution_pending)(void *self, uint8_t pending);
    // Check the stored column for a spawn body at `pos`.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*stored_spawn_free)(void *self, const refrain_core_block_pos *pos, refrain_services_world_spawn_check *out_value);
    // Select a safe surface spawn around `center` from stored columns.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*locate_surface_spawn)(void *self, const refrain_core_chunk_pos *center, int32_t chunk_radius, refrain_services_world_surface_spawn *out_value);
    // Replace the persisted spawn position.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*write_spawn)(void *self, int32_t x, int32_t y, int32_t z);
    // Replace the persisted spawn position and clear the pending resolution
    // marker in one rewrite.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*write_resolved_spawn)(void *self, int32_t x, int32_t y, int32_t z);
    // Lightweight revision query for one loaded or stored column. Resolves
    // the column when necessary without encoding its payload.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*chunk_revision)(void *self, const refrain_core_chunk_pos *pos, uint64_t *out_value);
    // Detach a copy of every dirty column on the simulation thread and return
    // descriptors that the store writer can encode later.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*snapshot_capture)(void *self, refrain_services_world_snapshot_capture_batch *out_value);
    // Encode and consume one captured dirty column on the calling thread.
    // attributes: #[thread(worker)] #[can_fail]
    refrain_status (*snapshot_encode)(void *self, uint64_t token, refrain_services_world_snapshot_encoded *out_value);
    // Drop one captured dirty column without encoding it.
    // attributes: #[thread(any)]
    void (*snapshot_release)(void *self, uint64_t token);
    // Persist the world clock and weather saved data and commit the store.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*store_clock_state)(void *self);
    // Install a serialized block-light table in the world provider's chunk
    // and light state. The payload is the provider-independent form produced
    // by the simulation's light table serializer.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_block_light_table)(void *self, refrain_bytes payload);
    // True when the loaded or stored column at `pos` has unsaved edits.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*chunk_dirty)(void *self, const refrain_core_chunk_pos *pos, uint8_t *out_value);
    // Read the overworld clock and weather snapshot.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*clock_state)(void *self, refrain_services_world_clock_state *out_value);
    // Move the daylight clock to `ticks` and reset its fractional carry.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_clock_ticks)(void *self, int64_t ticks);
    // Advance the daylight clock by `ticks` and reset its fractional carry.
    // The total never drops below zero.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*add_clock_ticks)(void *self, int64_t ticks);
    // Pause or resume the daylight clock.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_clock_paused)(void *self, uint8_t paused);
    // Set the weather flags and transition timers. A negative duration is
    // stored as zero so the state machine resamples that timer.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_weather)(void *self, uint8_t raining, uint8_t thundering, int32_t clear_time, int32_t rain_duration, int32_t thunder_duration);
    // What this provider declares about how its world state is served. The
    // runtime asks the provider instead of inferring the answer from a
    // provider id; the answer is stable for the provider's lifetime.
    // Appended after the 1.5.0 slots: a consumer built against the older
    // layout keeps dispatching every slot at its recorded offset, and the
    // probe is offered only when `struct_size` reaches this declaration.
    // attributes: #[thread(any)] #[can_fail]
    refrain_status (*capabilities)(void *self, refrain_services_world_world_capabilities *out_value);
} refrain_services_world_vtable; // service refrain:world

#define REFRAIN_SERVICES_WORLD_VTABLE_SIZE ((uint32_t)sizeof(refrain_services_world_vtable))

#ifdef __cplusplus
} // extern "C"
#endif

#endif // REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_WORLD_ABI_H
