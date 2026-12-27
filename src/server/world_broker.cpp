// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/world_broker.hpp>

#include <refrain/core/error.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/store.hpp>

#include <map>
#include <memory>
#include <mutex>
#include <utility>

namespace {

struct broker_state {
    std::mutex mutex{};
    std::map<refrain::server::world_share_key,
             std::shared_ptr<refrain::sim::world>>
        worlds{};
    std::map<const void *, refrain::server::shared_store_resolver> resolvers{};
};

auto state() -> broker_state & {
    static broker_state shared{};
    return shared;
}

} // namespace

namespace refrain::server {

auto world_share_key_of(
    const services::storage::storage_handle &storage) noexcept
    -> world_share_key {
    return world_share_key{
        .handle = storage.world,
        .provider_vtable = storage.owner.vtable,
        .provider_self = storage.owner.self,
        .store = storage.store,
    };
}

void register_shared_store_resolver(const void *provider_vtable,
                                    shared_store_resolver resolver) {
    if (provider_vtable == nullptr) {
        return;
    }
    auto &broker{state()};
    const std::lock_guard lock{broker.mutex};
    if (resolver == nullptr) {
        broker.resolvers.erase(provider_vtable);
    } else {
        broker.resolvers.insert_or_assign(provider_vtable, resolver);
    }
}

auto resolve_shared_store(const services::storage::storage_handle &storage)
    -> result<world::world_store *> {
    if (storage.store == nullptr) {
        return std::unexpected{make_error(
            error_code::unsupported,
            "the active storage provider keeps its store private; the "
            "first-party world view needs an in-process store")};
    }
    shared_store_resolver resolver{nullptr};
    {
        auto &broker{state()};
        const std::lock_guard lock{broker.mutex};
        if (storage.owner.vtable != nullptr) {
            const auto found{broker.resolvers.find(storage.owner.vtable)};
            if (found != broker.resolvers.end()) {
                resolver = found->second;
            }
        }
    }
    if (resolver == nullptr) {
        return std::unexpected{
            make_error(error_code::unsupported,
                       "the storage handle does not belong to a first-party "
                       "in-process storage provider")};
    }
    auto *store{resolver(storage.owner.self,
                         static_cast<std::uint64_t>(storage.world),
                         storage.store)};
    if (store == nullptr) {
        return std::unexpected{make_error(
            error_code::unsupported,
            "the storage handle carries a store that does not belong to its "
            "registered first-party provider instance")};
    }
    return store;
}

auto acquire_shared_sim_world(const services::storage::storage_handle &storage,
                              std::uint64_t seed)
    -> result<std::shared_ptr<sim::world>> {
    auto resolved{resolve_shared_store(storage)};
    if (!resolved) {
        return std::unexpected{std::move(resolved.error())};
    }
    auto &broker{state()};
    const auto key{world_share_key_of(storage)};
    const std::lock_guard lock{broker.mutex};
    if (const auto found{broker.worlds.find(key)};
        found != broker.worlds.end()) {
        return found->second;
    }
    auto created{std::make_shared<sim::world>(sim::world::attach(**resolved))};
    created->seed(seed);
    broker.worlds.emplace(key, created);
    return created;
}

void release_shared_sim_world(const services::storage::storage_handle &storage,
                              std::shared_ptr<sim::world> &held) noexcept {
    auto &broker{state()};
    const auto key{world_share_key_of(storage)};
    std::shared_ptr<sim::world> released{};
    {
        const std::lock_guard lock{broker.mutex};
        const auto found{broker.worlds.find(key)};
        if (found == broker.worlds.end() || found->second != held) {
            held.reset();
            return;
        }
        held.reset();
        if (found->second.use_count() == 1) {
            released = std::move(found->second);
            broker.worlds.erase(found);
        }
    }
    // `released` drops after the lock is free so the world and its event bus
    // are not destroyed while the broker lock is held.
    static_cast<void>(released);
}

} // namespace refrain::server
