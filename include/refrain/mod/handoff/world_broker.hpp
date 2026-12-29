// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

// Public handoff surface for first-party mods; symbols stay in refrain::server.

#include <refrain/contracts/services/storage.hpp>
#include <refrain/core/error.hpp>

#include <cstdint>
#include <memory>

namespace refrain::sim {
class world;
} // namespace refrain::sim

namespace refrain::world {
class world_store;
} // namespace refrain::world

namespace refrain::server {

/// Identity of one storage handle for the process-local shared world.
struct world_share_key {
    std::uint64_t handle{0};
    const void *provider_vtable{nullptr};
    void *provider_self{nullptr};
    const void *store{nullptr};

    friend auto operator<=>(const world_share_key &,
                            const world_share_key &) = default;
};

/// Key of the live world a first-party world or sim provider attaches to.
[[nodiscard]] auto
world_share_key_of(const services::storage::storage_handle &storage) noexcept
    -> world_share_key;

/// Acquire the process-local live world shared by the first-party world and
/// sim providers over `storage`. The first caller creates and seeds it; later
/// callers receive the same instance. Every successful acquire must be paired
/// with `release_shared_sim_world`; the world is destroyed when the last
/// holder releases it.
[[nodiscard]] auto
acquire_shared_sim_world(const services::storage::storage_handle &storage,
                         std::uint64_t seed)
    -> result<std::shared_ptr<sim::world>>;

/// Resolver registered by the first-party storage provider for its own
/// provider table. It validates the owning instance and returns the open
/// in-process store that belongs to that handle, or null.
using shared_store_resolver = world::world_store *(*)(
    void *provider_self, std::uint64_t world_handle, void *opaque_store);

/// Register the resolver for one first-party storage provider table. A null
/// resolver removes the registration.
void register_shared_store_resolver(const void *provider_vtable,
                                    shared_store_resolver resolver);

/// Resolve the validated in-process store of a storage handle. Refuses a
/// private store or an in-process pointer whose owner is not a registered
/// first-party storage provider.
[[nodiscard]] auto
resolve_shared_store(const services::storage::storage_handle &storage)
    -> result<world::world_store *>;

/// Drop one provider's reference to the shared world. The world is destroyed
/// when no provider holds it any more.
void release_shared_sim_world(const services::storage::storage_handle &storage,
                              std::shared_ptr<sim::world> &held) noexcept;

} // namespace refrain::server
