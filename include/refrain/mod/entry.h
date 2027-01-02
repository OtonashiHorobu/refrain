// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Stable entry ABI for external native mods. A shared library exports
// `refrain_mod_main` (or the symbol named by `[entry].symbol`) with
// `REFRAIN_MOD_MAIN`; the host calls it during mod loading and reads the
// returned descriptor. The descriptor exports a table of submod descriptors;
// each submod is activated only through its `apply(scope, config)` entry,
// which registers reversible effects over the versioned host scope API.
//
// There is no load or unload callback and no per-mod user pointer: activation
// lasts as long as the effects registered by `apply`, and stopping the
// activation unwinds those effects last-in-first-out. A mod built against
// entry ABI version 1 exported callback fields and is rejected by this host.
//
// Include guard is the classic C form because the header is part of the
// public C ABI (C11 consumers), like <refrain/contracts/abi.h>.

#ifndef REFRAIN_MOD_ENTRY_H
#define REFRAIN_MOD_ENTRY_H

#include <refrain/contracts/abi.h>
#include <refrain/contracts/host/core_abi.h>
#include <refrain/platform/export.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define REFRAIN_MOD_ABI_MAJOR 2u
/// Version of the host scope view defined by this entry ABI header.
#define REFRAIN_MOD_SCOPE_ABI_MAJOR REFRAIN_MOD_ABI_MAJOR

/// Scope capability bit: the host records registrations made through the
/// `refrain:host.core` table as effects of the active submod, exposes
/// `register_effect`/`release_effect`, and unwinds them on stop.
#define REFRAIN_MOD_SCOPE_CAPABILITY_EFFECTS 1u
/// The scope includes a borrowed built-in image for bundled modules.
#define REFRAIN_MOD_SCOPE_CAPABILITY_BUILTIN_IMAGE 2u

/// Process-owned host runtime table passed to the mod entry point. Strings
/// are borrowed from the host for the duration of the call; the mod must
/// copy anything it keeps.
typedef struct refrain_mod_init {
    uint32_t struct_size;
    uint32_t abi_major;
    refrain_str mod_id;
    refrain_str mod_version;
    /// Sealed `refrain:host.core` table and its context. Both stay valid for
    /// the process lifetime.
    const refrain_host_core_vtable *host_core;
    void *host_core_self;
    /// Host allocator. Memory that outlives a call and crosses the boundary
    /// in either direction comes from here: the host frees only what this
    /// table allocated, so a buffer from any other allocator is not valid
    /// input to `free`.
    refrain_allocator allocator;
} refrain_mod_init;

typedef struct refrain_mod_scope refrain_mod_scope;
typedef struct refrain_mod_service_requirement refrain_mod_service_requirement;
typedef struct refrain_mod_submod_desc refrain_mod_submod_desc;

/// Activation entry of one submod. `scope` exposes the sealed host core
/// table and the identity of the activation; `config` is the effective
/// configuration table text of the submod, empty when none applies. Both
/// arguments are borrowed for the duration of the call. Every registration
/// made through `scope` belongs to the activation and is removed when the
/// activation stops; returning a non-zero status rolls the activation back
/// in last-in-first-out order without publishing a new generation.
typedef refrain_status (*refrain_mod_apply)(const refrain_mod_scope *scope,
                                            refrain_str config);

/// Versioned host scope view passed to one `apply` call.
typedef struct refrain_mod_scope {
    uint32_t struct_size;
    /// `REFRAIN_MOD_SCOPE_ABI_MAJOR`, the entry ABI major that defines this
    /// scope layout.
    uint32_t abi_major;
    /// `REFRAIN_MOD_SCOPE_CAPABILITY_*` bits the host provides.
    uint32_t capabilities;
    uint32_t reserved;
    refrain_str mod_id;
    refrain_str mod_version;
    refrain_str submod_id;
    /// Sealed `refrain:host.core` table and context; both stay valid for the
    /// process lifetime. Registrations are effects of this activation.
    const refrain_host_core_vtable *host_core;
    void *host_core_self;
    /// Optional tail, valid only during apply. Check struct_size and the
    /// BUILTIN_IMAGE capability before reading; copy any bytes to retain.
    refrain_bytes builtin_image;
} refrain_mod_scope;

/// One required service of a submod. `mode` uses the `REFRAIN_COMPOSITION_*`
/// values of the stable C ABI; `version_range` is a SemVer range, empty for
/// any version; `instance` is empty for the default instance.
typedef struct refrain_mod_service_requirement {
    uint32_t struct_size;
    uint32_t mode;
    uint32_t optional;
    uint32_t reserved;
    refrain_str service;
    refrain_str version_range;
    refrain_str instance;
} refrain_mod_service_requirement;

/// One activation unit exported by a native mod. `id` is a local name or the
/// full `<mod_id>[:<local-name>]` id; the table must match the metadata
/// declared in the manifest's `[submods]` table (or the single default submod
/// carrying the mod id when the manifest declares none).
typedef struct refrain_mod_submod_desc {
    uint32_t struct_size;
    uint32_t reserved;
    refrain_str id;
    const refrain_mod_service_requirement *requirements;
    uint32_t requirement_count;
    uint32_t reserved2;
    const refrain_str *provides;
    uint32_t provides_count;
    uint32_t reserved3;
    refrain_str config_schema;
    refrain_mod_apply apply;
} refrain_mod_submod_desc;

/// Mod entry descriptor. `submods` is the exported descriptor table. When
/// `submod_count` is zero the mod has one default submod whose id equals the
/// mod id and whose activation entry is `apply`; otherwise `apply` is ignored
/// and every submod descriptor carries its own entry.
typedef struct refrain_mod_desc {
    uint32_t struct_size;
    /// Must equal `REFRAIN_MOD_ABI_MAJOR`.
    uint32_t abi_major;
    const refrain_mod_submod_desc *submods;
    uint32_t submod_count;
    uint32_t reserved;
    refrain_mod_apply apply;
} refrain_mod_desc;

/// Smallest accepted `refrain_mod_desc::struct_size` for entry ABI 2.
/// A legacy callback descriptor (entry ABI 1) has a different layout and is
/// rejected by its `abi_major` before any field after it is read.
#define REFRAIN_MOD_DESC_MIN_SIZE                                              \
    (offsetof(refrain_mod_desc, apply) + sizeof(refrain_mod_apply))
#ifdef __cplusplus
static_assert(REFRAIN_MOD_DESC_MIN_SIZE == sizeof(refrain_mod_desc),
              "refrain_mod_desc layout changed");
#else
_Static_assert(REFRAIN_MOD_DESC_MIN_SIZE == sizeof(refrain_mod_desc),
               "refrain_mod_desc layout changed");
#endif

typedef const refrain_mod_desc *(*refrain_mod_main_fn)(
    const refrain_mod_init *init);

#ifdef __cplusplus
#define REFRAIN_MOD_EXTERN_C extern "C"
#else
#define REFRAIN_MOD_EXTERN_C
#endif

/// Define the exported entry point:
///
/// \code{.cpp}
/// static refrain_status apply(const refrain_mod_scope *scope,
///                             refrain_str config) {
///     /* register effects through scope->host_core */
///     return REFRAIN_STATUS_OK;
/// }
///
/// REFRAIN_MOD_MAIN(refrain_mod_main) {
///     static const refrain_mod_desc desc = {
///         .struct_size = sizeof(refrain_mod_desc),
///         .abi_major = REFRAIN_MOD_ABI_MAJOR,
///         .apply = &apply,
///     };
///     return &desc;
/// }
/// \endcode
#define REFRAIN_MOD_MAIN(name)                                                 \
    REFRAIN_MOD_EXTERN_C REFRAIN_EXPORT const refrain_mod_desc *name(          \
        const refrain_mod_init *init)

#ifdef __cplusplus
} // extern "C"
#endif

#endif // REFRAIN_MOD_ENTRY_H
