// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: eec49579f2be44bc

#ifndef REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_SIM_ABI_H
#define REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_SIM_ABI_H

#include <refrain/contracts/abi.h>
#include <refrain/contracts/event_dispatch.h>
#include <refrain/contracts/core_abi.h>
#include <refrain/contracts/services/storage_abi.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct refrain_services_sim_sim_config refrain_services_sim_sim_config;
typedef struct refrain_services_sim_sim_capabilities refrain_services_sim_sim_capabilities;
typedef struct refrain_services_sim_sim_aggregate refrain_services_sim_sim_aggregate;
typedef struct refrain_services_sim_player_info refrain_services_sim_player_info;
typedef struct refrain_services_sim_player_registration refrain_services_sim_player_registration;
typedef struct refrain_services_sim_item_rule refrain_services_sim_item_rule;
typedef struct refrain_services_sim_player_move_result refrain_services_sim_player_move_result;
typedef struct refrain_services_sim_entity_info refrain_services_sim_entity_info;
typedef struct refrain_services_sim_light_section_change refrain_services_sim_light_section_change;
typedef struct refrain_services_sim_block_edit_batch refrain_services_sim_block_edit_batch;
typedef struct refrain_services_sim_light_change_batch refrain_services_sim_light_change_batch;
typedef struct refrain_services_sim_inventory_enchantment refrain_services_sim_inventory_enchantment;
typedef struct refrain_services_sim_inventory_item refrain_services_sim_inventory_item;

typedef uint32_t refrain_services_sim_sim_error; // enum 'sim_error'
#define REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE ((refrain_services_sim_sim_error)(1))
#define REFRAIN_SERVICES_SIM_SIM_ERROR_ALREADY_OPEN ((refrain_services_sim_sim_error)(2))
#define REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND ((refrain_services_sim_sim_error)(3))
#define REFRAIN_SERVICES_SIM_SIM_ERROR_IO_ERROR ((refrain_services_sim_sim_error)(4))
#define REFRAIN_SERVICES_SIM_SIM_ERROR_INTERNAL ((refrain_services_sim_sim_error)(5))
#define REFRAIN_SERVICES_SIM_SIM_ERROR_OUT_OF_BOUNDS ((refrain_services_sim_sim_error)(6))
#define REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT ((refrain_services_sim_sim_error)(7))
#define REFRAIN_SERVICES_SIM_SIM_ERROR_STORAGE_UNAVAILABLE ((refrain_services_sim_sim_error)(8))

// Outcome of one use of an inventory stack.
typedef uint8_t refrain_services_sim_damage_result; // enum 'damage_result'
#define REFRAIN_SERVICES_SIM_DAMAGE_RESULT_UNCHANGED ((refrain_services_sim_damage_result)(0))
#define REFRAIN_SERVICES_SIM_DAMAGE_RESULT_DAMAGED ((refrain_services_sim_damage_result)(1))
#define REFRAIN_SERVICES_SIM_DAMAGE_RESULT_BROKEN ((refrain_services_sim_damage_result)(2))

typedef uint64_t refrain_services_sim_handle_sim_world;
#define REFRAIN_SERVICES_SIM_HANDLE_SIM_WORLD_INVALID ((refrain_services_sim_handle_sim_world)(REFRAIN_HANDLE_INVALID))

// Notification callback for the events one sim world publishes. `payload`
// points at the generated C ABI struct for `event_type` and is borrowed for
// the duration of the callback. A null listener clears the previous one.
typedef void (*refrain_services_sim_sim_event_listener)(void * userdata, uint64_t event_type, void * payload, uint64_t size);

// Published once per tick, after the player/RNG step.
typedef struct refrain_services_sim_tick_event {
    int64_t tick;
} refrain_services_sim_tick_event; // event tick_event size = 8
#define REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_SIZE ((uint32_t)sizeof(refrain_services_sim_tick_event))
#define REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_ID "refrain:event/refrain/services/sim/tick_event"
#define REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_TYPE ((uint64_t)0x66bfb309ee05273aULL)
#define REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_DISPATCH REFRAIN_EVENT_DISPATCH_EMIT
#define REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_DISPATCH_NAME "emit"

// One block mutation that changed the world, published once per applied
// position in ascending position order.
typedef struct refrain_services_sim_block_changed {
    int32_t x;
    int32_t y;
    int32_t z;
    uint32_t old_state;
    uint32_t new_state;
} refrain_services_sim_block_changed; // event block_changed size = 20
#define REFRAIN_SERVICES_SIM_EVENT_BLOCK_CHANGED_SIZE ((uint32_t)sizeof(refrain_services_sim_block_changed))
#define REFRAIN_SERVICES_SIM_EVENT_BLOCK_CHANGED_ID "refrain:event/refrain/services/sim/block_changed"
#define REFRAIN_SERVICES_SIM_EVENT_BLOCK_CHANGED_TYPE ((uint64_t)0xd6414cf41965c306ULL)
#define REFRAIN_SERVICES_SIM_EVENT_BLOCK_CHANGED_DISPATCH REFRAIN_EVENT_DISPATCH_EMIT
#define REFRAIN_SERVICES_SIM_EVENT_BLOCK_CHANGED_DISPATCH_NAME "emit"

// An entity was added to the world.
typedef struct refrain_services_sim_entity_spawned {
    // Process-local entity id.
    uint64_t id;
    // Namespaced entity type key, for example `minecraft:pig`.
    refrain_str type;
    double x;
    double y;
    double z;
} refrain_services_sim_entity_spawned; // event entity_spawned size = 48
#define REFRAIN_SERVICES_SIM_EVENT_ENTITY_SPAWNED_SIZE ((uint32_t)sizeof(refrain_services_sim_entity_spawned))
#define REFRAIN_SERVICES_SIM_EVENT_ENTITY_SPAWNED_ID "refrain:event/refrain/services/sim/entity_spawned"
#define REFRAIN_SERVICES_SIM_EVENT_ENTITY_SPAWNED_TYPE ((uint64_t)0x001789c64fa4b85aULL)
#define REFRAIN_SERVICES_SIM_EVENT_ENTITY_SPAWNED_DISPATCH REFRAIN_EVENT_DISPATCH_EMIT
#define REFRAIN_SERVICES_SIM_EVENT_ENTITY_SPAWNED_DISPATCH_NAME "emit"

// An entity was removed from the world.
typedef struct refrain_services_sim_entity_removed {
    // Process-local entity id.
    uint64_t id;
} refrain_services_sim_entity_removed; // event entity_removed size = 8
#define REFRAIN_SERVICES_SIM_EVENT_ENTITY_REMOVED_SIZE ((uint32_t)sizeof(refrain_services_sim_entity_removed))
#define REFRAIN_SERVICES_SIM_EVENT_ENTITY_REMOVED_ID "refrain:event/refrain/services/sim/entity_removed"
#define REFRAIN_SERVICES_SIM_EVENT_ENTITY_REMOVED_TYPE ((uint64_t)0xa8d216d1efdcebd0ULL)
#define REFRAIN_SERVICES_SIM_EVENT_ENTITY_REMOVED_DISPATCH REFRAIN_EVENT_DISPATCH_EMIT
#define REFRAIN_SERVICES_SIM_EVENT_ENTITY_REMOVED_DISPATCH_NAME "emit"

typedef struct refrain_services_sim_slice_item_rule {
    const refrain_services_sim_item_rule *data;
    uint64_t len;
} refrain_services_sim_slice_item_rule; // slice<item_rule>

typedef struct refrain_services_sim_slice_light_section_change {
    const refrain_services_sim_light_section_change *data;
    uint64_t len;
} refrain_services_sim_slice_light_section_change; // slice<light_section_change>

typedef struct refrain_services_sim_slice_inventory_enchantment {
    const refrain_services_sim_inventory_enchantment *data;
    uint64_t len;
} refrain_services_sim_slice_inventory_enchantment; // slice<inventory_enchantment>

struct refrain_services_sim_sim_config {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    // The store the sim persists through. The runtime opened it once from the
    // level directory and passes the same handle to every provider of the
    // composition; the provider never opens the directory itself.
    refrain_services_storage_storage_handle storage;
    // World seed; providers use it for their deterministic RNG stream.
    int64_t seed;
}; // refrain_services_sim_sim_config size = 72
#define REFRAIN_SERVICES_SIM_SIM_CONFIG_SIZE ((uint32_t)sizeof(refrain_services_sim_sim_config))

// What the simulation provider declares about the live aggregate it owns.
struct refrain_services_sim_sim_capabilities {
    uint32_t struct_size;
    // True when every open `sim_world` of this provider is backed by one
    // in-process aggregate object that `acquire_aggregate` can name, so the
    // world provider of the same composition may borrow it instead of
    // holding a second copy of the world. A provider that keeps its state
    // private or out of process reports false and is reached only through
    // this contract.
    uint8_t in_process_aggregate;
    uint8_t reserved_0[3];
}; // refrain_services_sim_sim_capabilities size = 8
#define REFRAIN_SERVICES_SIM_SIM_CAPABILITIES_SIZE ((uint32_t)sizeof(refrain_services_sim_sim_capabilities))

// A borrowed reference to the aggregate behind one open sim world.
// 
// The simulation provider owns the aggregate: it creates the world object in
// `open_world` and destroys it in `close_world`. A consumer holds this struct
// only while the sim world stays open, never frees it, and cannot use it
// after the provider closed that world.
struct refrain_services_sim_sim_aggregate {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    // The aggregate object. The contract names the layout it points to, so
    // this is not an untyped handle into an out-of-band registry.
    void * aggregate;
    // Object-layout stamp. `1` names the `refrain::sim::world` layout the
    // runtime's simulation layer describes; no other value is defined, and a
    // consumer built against a different layout refuses the aggregate
    // instead of casting it.
    uint32_t layout;
    uint8_t reserved_1[4];
}; // refrain_services_sim_sim_aggregate size = 24
#define REFRAIN_SERVICES_SIM_SIM_AGGREGATE_SIZE ((uint32_t)sizeof(refrain_services_sim_sim_aggregate))

// Read-only projection of one player record. A provider fills it from the
// record it owns; the name and the profile uuid are borrowed for the duration
// of the call, like the level projection's level name.
struct refrain_services_sim_player_info {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    // Network connection that owns the player, or the reserved synthetic
    // connection for the player the console and replay scripts drive.
    uint64_t connection;
    // Profile uuid in wire byte order, 16 bytes; empty when the record has
    // none.
    refrain_bytes profile_id;
    // Player name.
    refrain_str name;
    // World the player is in.
    refrain_str world;
    // Process-local entity id, unique across players and spawned entities.
    uint64_t entity_id;
    // Feet position in block coordinates.
    double x;
    double y;
    double z;
    // View angles in degrees.
    float yaw;
    float pitch;
    // True when the player stands on a block.
    uint8_t on_ground;
    uint8_t reserved_1[3];
    // Game mode: 0 survival, 1 creative, 2 adventure, 3 spectator.
    uint32_t game_mode;
    // Health points.
    float health;
    // View distance in chunks the provider keeps for the player.
    int32_t view_distance;
    // True when a network client drives the player's position.
    uint8_t client_driven;
    // True while the player is dead and awaiting a respawn.
    uint8_t dead;
    uint8_t reserved_2[2];
    // Hunger points, 0..20.
    int32_t food_level;
    // Saturation points, 0..food_level.
    float saturation;
    // Progress toward the next experience level, 0..1.
    float experience_progress;
    // Experience level.
    int32_t experience_level;
    // Total experience points accumulated.
    int32_t total_experience;
    // Connection of the player that dealt the last damaging hit, or zero for
    // environmental damage.
    uint64_t last_attacker;
    // Damage source of the last hit: 0 generic, 1 fall, 2 drown, 3 starve,
    // 4 out of world, 5 in wall, 6 player attack, 7 mob attack.
    uint32_t last_damage;
    // Selected hotbar slot, 0..8.
    uint8_t selected_slot;
    uint8_t reserved_3[3];
}; // refrain_services_sim_player_info size = 160
#define REFRAIN_SERVICES_SIM_PLAYER_INFO_SIZE ((uint32_t)sizeof(refrain_services_sim_player_info))

// Everything needed to register one player. The provider allocates the
// entity id and keeps the record; the caller reads it back through the
// projection.
struct refrain_services_sim_player_registration {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    // Network connection that will own the player, or the reserved synthetic
    // connection.
    uint64_t connection;
    // Profile uuid in wire byte order, 16 bytes; empty when the record has
    // none.
    refrain_bytes profile_id;
    refrain_str name;
    refrain_str world;
    // Feet position in block coordinates.
    double x;
    double y;
    double z;
    // Game mode: 0 survival, 1 creative, 2 adventure, 3 spectator.
    uint32_t game_mode;
    // Preallocated empty inventory slots. The state hash covers their count,
    // so a registration carries it even though item operations stay out of
    // this contract.
    uint32_t inventory_slots;
    // True when a network client drives the player's position.
    uint8_t client_driven;
    uint8_t reserved_1[7];
}; // refrain_services_sim_player_registration size = 104
#define REFRAIN_SERVICES_SIM_PLAYER_REGISTRATION_SIZE ((uint32_t)sizeof(refrain_services_sim_player_registration))

// One item rule passed by the runtime so a provider can apply the same stack
// limits and durability the runtime content tables describe.
struct refrain_services_sim_item_rule {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_str name;
    uint16_t max_stack_size;
    uint8_t reserved_1[2];
    uint32_t max_damage;
}; // refrain_services_sim_item_rule size = 32
#define REFRAIN_SERVICES_SIM_ITEM_RULE_SIZE ((uint32_t)sizeof(refrain_services_sim_item_rule))

// Outcome of one reported player movement.
struct refrain_services_sim_player_move_result {
    uint32_t struct_size;
    // True when the provider rejected the report and kept its authoritative
    // position.
    uint8_t corrected;
    uint8_t reserved_0[3];
    double x;
    double y;
    double z;
    float yaw;
    float pitch;
    int32_t view_distance;
    uint8_t reserved_1[4];
}; // refrain_services_sim_player_move_result size = 48
#define REFRAIN_SERVICES_SIM_PLAYER_MOVE_RESULT_SIZE ((uint32_t)sizeof(refrain_services_sim_player_move_result))

// Read-only projection of one runtime entity.
struct refrain_services_sim_entity_info {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    // Process-local entity id.
    uint64_t id;
    // Namespaced entity type key, for example `minecraft:pig`.
    refrain_str type;
    double x;
    double y;
    double z;
}; // refrain_services_sim_entity_info size = 56
#define REFRAIN_SERVICES_SIM_ENTITY_INFO_SIZE ((uint32_t)sizeof(refrain_services_sim_entity_info))

// One light section changed since the previous drain.
struct refrain_services_sim_light_section_change {
    uint32_t struct_size;
    refrain_core_chunk_pos pos;
    int8_t section_y;
    uint8_t reserved_0[3];
}; // refrain_services_sim_light_section_change size = 20
#define REFRAIN_SERVICES_SIM_LIGHT_SECTION_CHANGE_SIZE ((uint32_t)sizeof(refrain_services_sim_light_section_change))

// Borrowed batch of block mutations drained since the previous call, in
// application order.
struct refrain_services_sim_block_edit_batch {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_core_slice_block_change entries;
}; // refrain_services_sim_block_edit_batch size = 24
#define REFRAIN_SERVICES_SIM_BLOCK_EDIT_BATCH_SIZE ((uint32_t)sizeof(refrain_services_sim_block_edit_batch))

// Borrowed batch of changed light sections, in ascending column position and
// section order.
struct refrain_services_sim_light_change_batch {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_services_sim_slice_light_section_change entries;
}; // refrain_services_sim_light_change_batch size = 24
#define REFRAIN_SERVICES_SIM_LIGHT_CHANGE_BATCH_SIZE ((uint32_t)sizeof(refrain_services_sim_light_change_batch))

// One enchantment entry in an inventory stack projection.
struct refrain_services_sim_inventory_enchantment {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_str name;
    uint32_t level;
    uint8_t reserved_1[4];
}; // refrain_services_sim_inventory_enchantment size = 32
#define REFRAIN_SERVICES_SIM_INVENTORY_ENCHANTMENT_SIZE ((uint32_t)sizeof(refrain_services_sim_inventory_enchantment))

// Projection of one inventory stack. The item, custom name and enchantment
// strings are borrowed for the duration of the call.
struct refrain_services_sim_inventory_item {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_str item;
    uint32_t count;
    uint32_t damage;
    refrain_str custom_name;
    refrain_services_sim_slice_inventory_enchantment enchantments;
}; // refrain_services_sim_inventory_item size = 64
#define REFRAIN_SERVICES_SIM_INVENTORY_ITEM_SIZE ((uint32_t)sizeof(refrain_services_sim_inventory_item))

#define REFRAIN_SERVICES_SIM_SERVICE_ID "refrain:sim"
#define REFRAIN_SERVICES_SIM_ABI_MAJOR 1u
#define REFRAIN_SERVICES_SIM_ABI_MINOR 4u
#define REFRAIN_SERVICES_SIM_ABI_PATCH 0u
#define REFRAIN_SERVICES_SIM_SIDE REFRAIN_SIDE_SERVER
#define REFRAIN_SERVICES_SIM_THREAD REFRAIN_THREAD_SIM
#define REFRAIN_SERVICES_SIM_COMPOSITION REFRAIN_COMPOSITION_EXCLUSIVE
#define REFRAIN_SERVICES_SIM_SCOPE "global"
#define REFRAIN_SERVICES_SIM_ISOLATABLE 1u
#define REFRAIN_SERVICES_SIM_CAPABILITIES "tick,replay,deterministic-rng,block-events,entity-events,restart-required"
#define REFRAIN_SERVICES_SIM_REQUIRES "refrain:core>=1.0.0,refrain:world>=1.0.0,refrain:storage>=2.0.0"
#define REFRAIN_SERVICES_SIM_SERVICE_IDS "refrain:sim"

typedef struct refrain_services_sim_vtable {
    uint32_t struct_size;
    uint32_t abi_major;
    uint32_t abi_minor;
    uint32_t abi_patch;
    // Open a sim world over the given store. The provider never opens the
    // level directory itself; the store was opened once by the runtime.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*open_world)(void *self, const refrain_services_sim_sim_config *config, refrain_services_sim_handle_sim_world *out_value);
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*close_world)(void *self, refrain_services_sim_handle_sim_world world);
    // Advance exactly one tick.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*tick)(void *self, refrain_services_sim_handle_sim_world world);
    // attributes: #[thread(any)]
    int64_t (*ticks)(void *self, refrain_services_sim_handle_sim_world world);
    // Lowercase hex BLAKE3 of the deterministic replay state.
    // attributes: #[thread(sim)]
    refrain_str (*state_hash)(void *self, refrain_services_sim_handle_sim_world world);
    // Apply a batch of block mutations and publish one `block_changed` event
    // per applied change. Returns the number of changes that modified the
    // world; a change that writes the current state is skipped.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_blocks)(void *self, refrain_services_sim_handle_sim_world world, refrain_core_slice_block_change changes, uint32_t *out_value);
    // Spawn an entity at the given feet position and publish
    // `entity_spawned`. The id is allocated in ascending order.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*spawn_entity)(void *self, refrain_services_sim_handle_sim_world world, refrain_str type, double x, double y, double z, uint64_t *out_value);
    // Remove one entity and publish `entity_removed`. Returns false when the
    // id is unknown.
    // attributes: #[thread(sim)]
    uint8_t (*remove_entity)(void *self, refrain_services_sim_handle_sim_world world, uint64_t id);
    // Number of player records. `player_at` enumerates them in ascending
    // entity id order, which is the order the state hash covers.
    // 
    // A count plus an indexed accessor is the read shape because every field
    // but the name and the profile uuid is a fixed-size value: a packed
    // buffer would need either a per-call buffer whose size the consumer must
    // guess or an allocation the provider owns, and neither carries a
    // borrowed string without a second layout. A provider callback per player
    // would put provider code on the runtime's call stack for a read the
    // runtime already batches once per tick. The indexed form keeps one
    // dispatch per record, lets a caller stop at the count it read, and
    // leaves the string lifetime rule identical to the level projection.
    // attributes: #[thread(sim)]
    uint32_t (*player_count)(void *self, refrain_services_sim_handle_sim_world world);
    // One player record by index, in ascending entity id order. The name and
    // the profile uuid are borrowed for the duration of the call, like the
    // level projection's level name.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*player_at)(void *self, refrain_services_sim_handle_sim_world world, uint32_t index, refrain_services_sim_player_info *out_value);
    // One player record by connection. The write calls are connection
    // addressed because a packet names a connection, not a table index; this
    // is the read a caller uses to refresh one record after a write.
    // attributes: #[thread(sim)] #[can_fail] #[hot_path]
    refrain_status (*player_by_connection)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, refrain_services_sim_player_info *out_value);
    // Register a player record and allocate its entity id. Fails with
    // `invalid_argument` for an empty name or a connection that already owns
    // a player.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*add_player)(void *self, refrain_services_sim_handle_sim_world world, const refrain_services_sim_player_registration *record, uint64_t *out_value);
    // Remove the player owned by `connection`. Returns false when the
    // connection owns no record.
    // attributes: #[thread(sim)]
    uint8_t (*remove_player)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection);
    // Set position and rotation in one call, the way a movement packet
    // updates both at once. Velocity is left untouched.
    // attributes: #[thread(sim)] #[can_fail] #[hot_path]
    refrain_status (*set_player_transform)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, double x, double y, double z, float yaw, float pitch);
    // Set position and clear velocity and the ground flag, the teleport
    // semantics the console move command uses.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_player_position)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, double x, double y, double z);
    // Replace the view distance the provider keeps for the player.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_player_view_distance)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, int32_t distance);
    // Move by a relative offset with the provider's collision response.
    // Returns false when the move was fully blocked.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*move_player)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, double dx, double dy, double dz, uint8_t *out_value);
    // Make the player jump when it stands on the ground.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*jump)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection);
    // Reseed the provider's deterministic RNG stream.
    // attributes: #[thread(sim)]
    void (*seed)(void *self, refrain_services_sim_handle_sim_world world, uint64_t value);
    // Set the spawn point the provider respawns players at.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_spawn_point)(void *self, refrain_services_sim_handle_sim_world world, double x, double y, double z, float yaw, float pitch);
    // Set the difficulty level (0 peaceful .. 3 hard).
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_difficulty)(void *self, refrain_services_sim_handle_sim_world world, uint32_t value);
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_hardcore)(void *self, refrain_services_sim_handle_sim_world world, uint8_t value);
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_player_on_ground)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, uint8_t value);
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_player_health)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, float health);
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_player_game_mode)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, uint32_t mode);
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_player_input)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, uint8_t flags);
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_player_flying)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, uint8_t value);
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_player_selected_slot)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, uint8_t slot);
    // Apply one damage hit and report whether it changed health.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*damage_player)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, uint32_t source, float amount, uint64_t attacker, uint8_t *out_value);
    // Respawn one dead player at the given position.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*respawn_player)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, double x, double y, double z, float yaw, float pitch);
    // Number of inventory slots the player record holds.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*player_inventory_count)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, uint32_t *out_value);
    // One inventory stack by slot index.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*player_inventory_at)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, uint32_t index, refrain_services_sim_inventory_item *entry);
    // Replace one inventory stack by slot index.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_player_inventory_at)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, uint32_t index, const refrain_services_sim_inventory_item *entry);
    // Add items to the player's inventory.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*add_item)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, refrain_str item, uint32_t count);
    // Remove plain items from the player's inventory; returns false when the
    // inventory cannot supply the whole count.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*remove_item)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, refrain_str item, uint32_t count, uint8_t *out_value);
    // Apply one use to the stack in `index` and report the damage outcome.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*damage_item)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, uint32_t index, uint32_t amount, refrain_services_sim_damage_result *out_value);
    // Optional. Apply the runtime's item rules to this world so stack limits
    // and durability match the content tables. A provider that owns its item
    // model leaves the slot empty, which means the call does not apply to it
    // rather than that the call failed.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_item_table)(void *self, refrain_services_sim_handle_sim_world world, refrain_services_sim_slice_item_rule entries);
    // Optional. Install a serialized block-light table for this world. The
    // payload is the provider-independent form produced by the simulation's
    // light table serializer.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_block_light_table)(void *self, refrain_services_sim_handle_sim_world world, refrain_bytes payload);
    // Validate one reported movement and return the authoritative pose.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*submit_player_move)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, double x, double y, double z, float yaw, float pitch, uint8_t on_ground, refrain_services_sim_player_move_result *out_value);
    // One player record by entity id.
    // attributes: #[thread(sim)] #[can_fail] #[hot_path]
    refrain_status (*player_by_entity)(void *self, refrain_services_sim_handle_sim_world world, uint64_t entity_id, refrain_services_sim_player_info *out_value);
    // Set hunger points and clamp saturation to the new level. Fails with
    // `invalid_argument` outside 0..20 and `not_found` when the connection
    // owns no player.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_player_food)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, int32_t food_level);
    // Add experience points and return the resulting experience level.
    // attributes: #[thread(sim)] #[can_fail] #[hot_path]
    refrain_status (*add_player_experience)(void *self, refrain_services_sim_handle_sim_world world, uint64_t connection, int32_t points, int32_t *out_value);
    // Number of live runtime entities.
    // attributes: #[thread(sim)]
    uint32_t (*entity_count)(void *self, refrain_services_sim_handle_sim_world world);
    // One live entity by index in ascending entity id order. The type string
    // is borrowed for the duration of the call.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*entity_at)(void *self, refrain_services_sim_handle_sim_world world, uint32_t index, refrain_services_sim_entity_info *out_value);
    // Block mutations applied since the previous call, in application order.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*take_block_edits)(void *self, refrain_services_sim_handle_sim_world world, refrain_services_sim_block_edit_batch *out_value);
    // Light sections changed since the previous call, in ascending column
    // position and section order.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*take_light_changes)(void *self, refrain_services_sim_handle_sim_world world, refrain_services_sim_light_change_batch *out_value);
    // Optional. Install the listener receiving the events this world
    // publishes: tick, block change, entity spawn and entity removal. A null
    // listener clears the previous one.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*set_event_listener)(void *self, refrain_services_sim_handle_sim_world world, refrain_services_sim_sim_event_listener listener, void * userdata);
    // What this provider declares about the live aggregate behind its open
    // worlds. The runtime asks the provider instead of inferring the answer
    // from a provider id; the answer is stable for the provider's lifetime.
    // attributes: #[thread(any)] #[can_fail]
    refrain_status (*capabilities)(void *self, refrain_services_sim_sim_capabilities *out_value);
    // Optional. Name the in-process aggregate behind one open world of this
    // provider. The provider validates the handle against its own instance
    // and its live worlds: `invalid_handle` for a closed or foreign handle.
    // The aggregate stays alive until `close_world` returns for that handle,
    // and the provider keeps sole ownership of it. A provider whose state is
    // private or out of process leaves this slot empty.
    // attributes: #[thread(sim)] #[can_fail]
    refrain_status (*acquire_aggregate)(void *self, refrain_services_sim_handle_sim_world world, refrain_services_sim_sim_aggregate *out_value);
} refrain_services_sim_vtable; // service refrain:sim

#define REFRAIN_SERVICES_SIM_VTABLE_SIZE ((uint32_t)sizeof(refrain_services_sim_vtable))

#ifdef __cplusplus
} // extern "C"
#endif

#endif // REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_SIM_ABI_H
