// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: a707115dd11573a5

#ifndef REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_HOOKS_ABI_H
#define REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_HOOKS_ABI_H

#include <refrain/contracts/abi.h>
#include <refrain/contracts/event_dispatch.h>

#ifdef __cplusplus
extern "C" {
#endif


// Ask the active policy listeners whether one command source holds one
// permission node. The first listener returning a non-empty decision wins;
// no decision leaves the caller's default fallback in charge.
typedef struct refrain_services_hooks_permission_check {
    // Opaque command-source key the caller uses to resolve profile details.
    uint64_t source_key;
    // 1 for a player subject, 0 for the server console or another subject.
    uint8_t player;
    uint8_t reserved_0[3];
    // Vanilla permission ladder level of the subject.
    uint32_t op_level;
    // Subject display name.
    refrain_str name;
    // Permission node being queried.
    refrain_str node;
} refrain_services_hooks_permission_check; // event permission_check size = 48
#define REFRAIN_SERVICES_HOOKS_EVENT_PERMISSION_CHECK_SIZE ((uint32_t)sizeof(refrain_services_hooks_permission_check))
#define REFRAIN_SERVICES_HOOKS_EVENT_PERMISSION_CHECK_ID "refrain:event/refrain/services/hooks/permission_check"
#define REFRAIN_SERVICES_HOOKS_EVENT_PERMISSION_CHECK_TYPE ((uint64_t)0xfc1e44f64051b615ULL)
#define REFRAIN_SERVICES_HOOKS_EVENT_PERMISSION_CHECK_DISPATCH REFRAIN_EVENT_DISPATCH_DECIDE
#define REFRAIN_SERVICES_HOOKS_EVENT_PERMISSION_CHECK_DISPATCH_NAME "decide"

// Decide whether one inbound packet may enter its state handler. No listener
// decision accepts the packet; a veto rejects it with the listener's error
// message and skips lower-priority listeners.
typedef struct refrain_services_hooks_packet_filter {
    uint64_t connection;
    uint32_t packet_id;
    uint8_t reserved_0[4];
    uint64_t payload_size;
} refrain_services_hooks_packet_filter; // event packet_filter size = 24
#define REFRAIN_SERVICES_HOOKS_EVENT_PACKET_FILTER_SIZE ((uint32_t)sizeof(refrain_services_hooks_packet_filter))
#define REFRAIN_SERVICES_HOOKS_EVENT_PACKET_FILTER_ID "refrain:event/refrain/services/hooks/packet_filter"
#define REFRAIN_SERVICES_HOOKS_EVENT_PACKET_FILTER_TYPE ((uint64_t)0x9a3b19e30d72a7b0ULL)
#define REFRAIN_SERVICES_HOOKS_EVENT_PACKET_FILTER_DISPATCH REFRAIN_EVENT_DISPATCH_DECIDE
#define REFRAIN_SERVICES_HOOKS_EVENT_PACKET_FILTER_DISPATCH_NAME "decide"

// Middleware around one gameplay command execution. A listener may rewrite
// `command`, call `next` to run the wrapped execution, or return without
// calling `next` to short-circuit and supply the feedback fields.
typedef struct refrain_services_hooks_command_intercept {
    uint64_t connection;
    // Command line without the leading slash; a listener may replace it.
    refrain_str command;
    // 1 when the command produced feedback.
    uint8_t handled;
    // 1 when the wrapped execution reported success.
    uint8_t success;
    uint8_t reserved_0[6];
    // Feedback message; empty when the command produced none.
    refrain_str message;
} refrain_services_hooks_command_intercept; // event command_intercept size = 48
#define REFRAIN_SERVICES_HOOKS_EVENT_COMMAND_INTERCEPT_SIZE ((uint32_t)sizeof(refrain_services_hooks_command_intercept))
#define REFRAIN_SERVICES_HOOKS_EVENT_COMMAND_INTERCEPT_ID "refrain:event/refrain/services/hooks/command_intercept"
#define REFRAIN_SERVICES_HOOKS_EVENT_COMMAND_INTERCEPT_TYPE ((uint64_t)0xd35603b2f653e8b3ULL)
#define REFRAIN_SERVICES_HOOKS_EVENT_COMMAND_INTERCEPT_DISPATCH REFRAIN_EVENT_DISPATCH_AROUND
#define REFRAIN_SERVICES_HOOKS_EVENT_COMMAND_INTERCEPT_DISPATCH_NAME "around"

// Transform pipeline for one reported player movement. Listeners receive the
// previous pose and return the pose the next listener sees; the final pose is
// returned to the caller.
typedef struct refrain_services_hooks_movement_transform {
    uint64_t connection;
    double x;
    double y;
    double z;
    float yaw;
    float pitch;
    uint8_t on_ground;
    uint8_t reserved_0[7];
} refrain_services_hooks_movement_transform; // event movement_transform size = 48
#define REFRAIN_SERVICES_HOOKS_EVENT_MOVEMENT_TRANSFORM_SIZE ((uint32_t)sizeof(refrain_services_hooks_movement_transform))
#define REFRAIN_SERVICES_HOOKS_EVENT_MOVEMENT_TRANSFORM_ID "refrain:event/refrain/services/hooks/movement_transform"
#define REFRAIN_SERVICES_HOOKS_EVENT_MOVEMENT_TRANSFORM_TYPE ((uint64_t)0xcdf3062e81cb5987ULL)
#define REFRAIN_SERVICES_HOOKS_EVENT_MOVEMENT_TRANSFORM_DISPATCH REFRAIN_EVENT_DISPATCH_PIPELINE
#define REFRAIN_SERVICES_HOOKS_EVENT_MOVEMENT_TRANSFORM_DISPATCH_NAME "pipeline"

// Transform pipeline for one accepted teleport acknowledgement. Listeners
// receive the server pose, the reported pose and the confirmation policy and
// return the request the next listener sees.
typedef struct refrain_services_hooks_teleport_transform {
    uint64_t connection;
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
    // 1 for the hardened confirmation policy, 0 for vanilla.
    uint8_t hardened;
    uint8_t reserved_0[7];
} refrain_services_hooks_teleport_transform; // event teleport_transform size = 80
#define REFRAIN_SERVICES_HOOKS_EVENT_TELEPORT_TRANSFORM_SIZE ((uint32_t)sizeof(refrain_services_hooks_teleport_transform))
#define REFRAIN_SERVICES_HOOKS_EVENT_TELEPORT_TRANSFORM_ID "refrain:event/refrain/services/hooks/teleport_transform"
#define REFRAIN_SERVICES_HOOKS_EVENT_TELEPORT_TRANSFORM_TYPE ((uint64_t)0x6d0cdfbe536a5d91ULL)
#define REFRAIN_SERVICES_HOOKS_EVENT_TELEPORT_TRANSFORM_DISPATCH REFRAIN_EVENT_DISPATCH_PIPELINE
#define REFRAIN_SERVICES_HOOKS_EVENT_TELEPORT_TRANSFORM_DISPATCH_NAME "pipeline"

#ifdef __cplusplus
} // extern "C"
#endif

#endif // REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_HOOKS_ABI_H
