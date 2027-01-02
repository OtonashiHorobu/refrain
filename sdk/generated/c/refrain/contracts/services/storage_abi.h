// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: aa61f3addfc0471c

#ifndef REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_STORAGE_ABI_H
#define REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_STORAGE_ABI_H

#include <refrain/contracts/abi.h>
#include <refrain/contracts/core_abi.h>
#include <refrain/contracts/host/core_abi.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct refrain_services_storage_world_open_config refrain_services_storage_world_open_config;
typedef struct refrain_services_storage_storage_handle refrain_services_storage_storage_handle;
typedef struct refrain_services_storage_chunk_key refrain_services_storage_chunk_key;
typedef struct refrain_services_storage_chunk_read_result refrain_services_storage_chunk_read_result;
typedef struct refrain_services_storage_in_process_store refrain_services_storage_in_process_store;
typedef struct refrain_services_storage_storage_capabilities refrain_services_storage_storage_capabilities;

typedef uint32_t refrain_services_storage_storage_error; // enum 'storage_error'
#define REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_OPEN_FAILED ((refrain_services_storage_storage_error)(1))
#define REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_NOT_FOUND ((refrain_services_storage_storage_error)(2))
#define REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_CORRUPT_DATA ((refrain_services_storage_storage_error)(3))
#define REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR ((refrain_services_storage_storage_error)(4))
#define REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_VERSION_MISMATCH ((refrain_services_storage_storage_error)(5))
#define REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_READ_ONLY ((refrain_services_storage_storage_error)(6))
#define REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_ALREADY_OPEN ((refrain_services_storage_storage_error)(7))

struct refrain_services_storage_world_open_config {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    refrain_str world_path;
    refrain_str gamepack_id;
    uint32_t flags;
    uint8_t reserved_1[4];
}; // refrain_services_storage_world_open_config size = 48
#define REFRAIN_SERVICES_STORAGE_WORLD_OPEN_CONFIG_SIZE ((uint32_t)sizeof(refrain_services_storage_world_open_config))

// An opened store, as handed from the runtime to the providers that use it.
// 
// The runtime opens one store per level directory and passes this handle to
// the world and sim providers, so a fully composed provider set shares a
// single open store instead of each provider opening the directory itself.
struct refrain_services_storage_storage_handle {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    // The open store inside the provider named by `owner`.
    refrain_core_handle_storage_world world;
    // Provider table and instance that own `world`. A consumer passes the
    // handle and this owner back to every storage call, so it resolves no
    // service of its own.
    refrain_host_core_provider_ref owner;
    // Nonce the owning provider minted for this open. `resolve_store` and
    // every later use succeed only while this handle names a live open of
    // the owning instance with the same nonce, so a recycled or forged
    // handle cannot name a different store. Opaque to consumers.
    uint64_t store_token;
}; // refrain_services_storage_storage_handle size = 56
#define REFRAIN_SERVICES_STORAGE_STORAGE_HANDLE_SIZE ((uint32_t)sizeof(refrain_services_storage_storage_handle))

struct refrain_services_storage_chunk_key {
    uint32_t struct_size;
    refrain_core_chunk_pos pos;
    uint32_t format_version;
}; // refrain_services_storage_chunk_key size = 20
#define REFRAIN_SERVICES_STORAGE_CHUNK_KEY_SIZE ((uint32_t)sizeof(refrain_services_storage_chunk_key))

struct refrain_services_storage_chunk_read_result {
    uint32_t struct_size;
    uint32_t bytes_read;
    uint32_t format_version;
    uint8_t reserved_0[4];
    uint64_t record_version;
}; // refrain_services_storage_chunk_read_result size = 24
#define REFRAIN_SERVICES_STORAGE_CHUNK_READ_RESULT_SIZE ((uint32_t)sizeof(refrain_services_storage_chunk_read_result))

// The provider's in-process store object, reached through the contract.
// 
// A provider that runs the runtime's storage type in this process answers
// `resolve_store` for its own open handles; a provider whose store is not an
// in-process object leaves the `resolve_store` slot empty, and every
// consumer marshals chunks through `read_chunk`/`write_chunk` instead.
struct refrain_services_storage_in_process_store {
    uint32_t struct_size;
    uint8_t reserved_0[4];
    // The store object owned by the provider. It stays valid until the
    // handle's `close_world` returns. The contract, not an out-of-band
    // registry, is what binds this pointer to the open handle.
    void * store;
    // Layout stamp of the pointed-to object. `1` is the `world_store`
    // layout the runtime's storage layer describes; a consumer built
    // against a different layout refuses the store instead of casting it.
    uint32_t layout;
    uint8_t reserved_1[4];
}; // refrain_services_storage_in_process_store size = 24
#define REFRAIN_SERVICES_STORAGE_IN_PROCESS_STORE_SIZE ((uint32_t)sizeof(refrain_services_storage_in_process_store))

// What the provider declares about in-process reachability of its state.
struct refrain_services_storage_storage_capabilities {
    uint32_t struct_size;
    // True when the provider answers `resolve_store` for its own open
    // handles and returns layout `1`. A runtime that reuses the resolved
    // store as its own object treats a set of providers as interchangeable
    // only when every provider of the set declares this; it never infers
    // the answer from a provider id.
    uint8_t in_process_store;
    uint8_t reserved_0[3];
}; // refrain_services_storage_storage_capabilities size = 8
#define REFRAIN_SERVICES_STORAGE_STORAGE_CAPABILITIES_SIZE ((uint32_t)sizeof(refrain_services_storage_storage_capabilities))

#define REFRAIN_SERVICES_STORAGE_SERVICE_ID "refrain:storage"
#define REFRAIN_SERVICES_STORAGE_ABI_MAJOR 2u
#define REFRAIN_SERVICES_STORAGE_ABI_MINOR 0u
#define REFRAIN_SERVICES_STORAGE_ABI_PATCH 0u
#define REFRAIN_SERVICES_STORAGE_SIDE REFRAIN_SIDE_SERVER
#define REFRAIN_SERVICES_STORAGE_THREAD REFRAIN_THREAD_IO
#define REFRAIN_SERVICES_STORAGE_COMPOSITION REFRAIN_COMPOSITION_EXCLUSIVE
#define REFRAIN_SERVICES_STORAGE_SCOPE "global"
#define REFRAIN_SERVICES_STORAGE_ISOLATABLE 1u
#define REFRAIN_SERVICES_STORAGE_CAPABILITIES "transactions,compaction,anvil-import,anvil-export,restart-required"
#define REFRAIN_SERVICES_STORAGE_REQUIRES "refrain:core>=1.0.0"
#define REFRAIN_SERVICES_STORAGE_SERVICE_IDS "refrain:storage"

typedef struct refrain_services_storage_vtable {
    uint32_t struct_size;
    uint32_t abi_major;
    uint32_t abi_minor;
    uint32_t abi_patch;
    // Open (or create) a world store. The returned handle is owned by the
    // caller and released with close_world. A level directory is opened at
    // most once per process: opening it again while a handle is open fails
    // with `already_open` rather than opening a second store over the same
    // files.
    // attributes: #[thread(main)] #[can_fail]
    refrain_status (*open_world)(void *self, const refrain_services_storage_world_open_config *config, refrain_services_storage_storage_handle *out_value);
    // attributes: #[thread(main)] #[can_fail]
    refrain_status (*close_world)(void *self, refrain_core_handle_storage_world world);
    // Read one chunk record into a caller provided buffer. The buffer's
    // word_count is updated to the actual size.
    // attributes: #[thread(worker)] #[can_fail]
    refrain_status (*read_chunk)(void *self, refrain_core_handle_storage_world world, const refrain_services_storage_chunk_key *key, refrain_core_chunk_buffer *buffer, refrain_services_storage_chunk_read_result *out_value);
    // Write one chunk record; the payload is borrowed for the duration of
    // the call (the provider copies before returning).
    // attributes: #[thread(worker)] #[can_fail]
    refrain_status (*write_chunk)(void *self, refrain_core_handle_storage_world world, const refrain_services_storage_chunk_key *key, refrain_bytes payload);
    // Flush pending writes (group commit). Called at tick boundaries.
    // attributes: #[thread(worker)] #[can_fail]
    refrain_status (*sync)(void *self, refrain_core_handle_storage_world world);
    // attributes: #[thread(any)]
    uint8_t (*is_open)(void *self, refrain_core_handle_storage_world world);
    // Optional. Write one chunk record at an explicit zstd level in [1, 19]
    // for adaptive snapshot writes. A provider that does not expose a level
    // choice leaves the slot empty, and the caller falls back to
    // `write_chunk`.
    // attributes: #[thread(worker)] #[can_fail]
    refrain_status (*write_chunk_level)(void *self, refrain_core_handle_storage_world world, const refrain_services_storage_chunk_key *key, refrain_bytes payload, int32_t zstd_level);
    // What the provider declares about in-process reachability of its
    // stores. Consumers ask the provider instead of inferring it from the
    // provider id; the answer is stable for the provider's lifetime.
    // attributes: #[thread(any)] #[can_fail]
    refrain_status (*capabilities)(void *self, refrain_services_storage_storage_capabilities *out_value);
    // Optional. Resolve the provider's own open handle to its in-process
    // store. The provider validates the handle against its own instance,
    // the live open, and the minted token: a closed handle, a foreign
    // instance, or a mismatched token fails with `not_found` rather than
    // naming any store. A provider whose store is not an in-process object
    // leaves this slot empty.
    // attributes: #[thread(any)] #[can_fail]
    refrain_status (*resolve_store)(void *self, const refrain_services_storage_storage_handle *handle, refrain_services_storage_in_process_store *out_value);
} refrain_services_storage_vtable; // service refrain:storage

#define REFRAIN_SERVICES_STORAGE_VTABLE_SIZE ((uint32_t)sizeof(refrain_services_storage_vtable))

#ifdef __cplusplus
} // extern "C"
#endif

#endif // REFRAIN_GENERATED_C_REFRAIN_CONTRACTS_SERVICES_STORAGE_ABI_H
