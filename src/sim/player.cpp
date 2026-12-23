// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/sim/player.hpp>

#include "entity_store.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace refrain::sim {

namespace detail {

struct player_table_impl {
    entity_store *store{nullptr};
    std::unique_ptr<entity_store> owned{};
    /// Boundary projections keyed by ascending logical id. Nodes are updated
    /// in place on refresh, so a pointer handed to a caller stays valid across
    /// a tick as long as the player remains registered.
    mutable std::map<entity_id, player_state> projections{};
    /// Projections whose mutable pointer was handed to a caller. Writes through
    /// such a pointer cannot be observed by value, so these projections stay in
    /// the write-back set until the player is removed; every boundary commits
    /// only fields that actually changed.
    mutable std::unordered_set<entity_id> writeback{};
    /// Connection to entity id. Maintained on registration and removal and
    /// rebuilt on a full refresh; it never decides iteration order.
    mutable std::unordered_map<std::uint64_t, entity_id> by_connection{};

    void rebind() noexcept {
        if (owned != nullptr) {
            store = owned.get();
        }
    }

    void flush_one(entity_id id) const {
        const auto found{projections.find(id)};
        if (found != projections.end()) {
            store->write_player(found->second);
        }
    }

    /// Field-diffed refresh of one projection; skips unchanged fields with no
    /// allocation. Non-writeback projections have no adapter writes to protect.
    void refresh_one(entity_id id) const {
        const auto found{projections.find(id)};
        if (found != projections.end()) {
            store->read_player(found->second);
        }
    }

    /// Commit pending adapter writes for every projection with a live mutable
    /// pointer. Field-level diffing keeps this allocation-free when unchanged.
    void flush() const {
        for (const auto id : writeback) {
            flush_one(id);
        }
    }

    /// Refresh every projection from its components with field-level diffing,
    /// including projections that were never handed out through a mutable
    /// lookup. Indexes are maintained incrementally by `add()` and `remove()`.
    void refresh() const {
        for (const auto &[id, value] : projections) {
            static_cast<void>(value);
            refresh_one(id);
        }
    }

    void sync() const {
        flush();
        refresh();
    }

    [[nodiscard]] auto find_const(entity_id id) const -> const player_state * {
        const auto found{projections.find(id)};
        if (found == projections.end()) {
            return nullptr;
        }
        // Only a projection with a handed-out mutable pointer can carry
        // uncommitted adapter writes; refresh first otherwise so direct
        // component writes are never overwritten by a stale projection.
        if (writeback.contains(id)) {
            flush_one(id);
        }
        refresh_one(id);
        return &found->second;
    }
};

} // namespace detail

auto detail::id_sequence::allocate() -> result<entity_id> {
    // Entity ids travel as VarInts, so the representable ceiling is the signed
    // 32-bit maximum rather than the width of entity_id.
    if (next_ >
        static_cast<entity_id>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "entity id space exhausted")};
    }
    return next_++;
}

player_table::player_table()
    : impl_{std::make_unique<detail::player_table_impl>()} {
    impl_->owned = std::make_unique<detail::entity_store>();
    impl_->store = impl_->owned.get();
}

player_table::player_table(detail::entity_store &store)
    : impl_{std::make_unique<detail::player_table_impl>()} {
    impl_->store = &store;
}

player_table::player_table(player_table &&other)
    : impl_{std::move(other.impl_)} {
    if (impl_ != nullptr) {
        impl_->rebind();
    }
    // The moved-from table keeps pointing at its own store so any remaining
    // calls on it are harmless.
    other.impl_ = std::make_unique<detail::player_table_impl>();
    other.impl_->owned = std::make_unique<detail::entity_store>();
    other.impl_->store = other.impl_->owned.get();
}

auto player_table::operator=(player_table &&other) -> player_table & {
    if (this != &other) {
        impl_ = std::move(other.impl_);
        if (impl_ != nullptr) {
            impl_->rebind();
        }
        other.impl_ = std::make_unique<detail::player_table_impl>();
        other.impl_->owned = std::make_unique<detail::entity_store>();
        other.impl_->store = other.impl_->owned.get();
    }
    return *this;
}

player_table::~player_table() = default;

void player_table::flush() const { impl_->flush(); }

void player_table::refresh() const { impl_->refresh(); }

void player_table::sync() const { impl_->sync(); }

auto player_table::size() const noexcept -> std::size_t {
    return impl_->projections.size();
}

auto player_table::records_impl() const
    -> const std::map<entity_id, player_state> & {
    sync();
    return impl_->projections;
}

auto player_table::mutable_records() -> std::map<entity_id, player_state> & {
    sync();
    return impl_->projections;
}

void player_table::mark_all_dirty() const {
    for (const auto &[id, value] : impl_->projections) {
        static_cast<void>(value);
        impl_->writeback.insert(id);
    }
}

auto player_table::add(registration record) -> result<entity_id> {
    sync();
    if (record.name.empty()) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "player name must not be empty")};
    }
    const auto connection{record.connection};
    if (impl_->by_connection.contains(connection)) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("connection {} already owns a player", connection))};
    }
    auto id{impl_->store->create_player(record)};
    if (!id) {
        return std::unexpected{std::move(id.error())};
    }
    player_state projected{};
    projected.id = *id;
    impl_->store->read_player(projected);
    impl_->projections.emplace(*id, std::move(projected));
    impl_->by_connection.emplace(connection, *id);
    return *id;
}

auto player_table::remove(std::uint64_t connection) -> bool {
    sync();
    const auto found{impl_->by_connection.find(connection)};
    if (found == impl_->by_connection.end()) {
        return false;
    }
    const auto id{found->second};
    impl_->store->destroy(id);
    impl_->projections.erase(id);
    impl_->writeback.erase(id);
    impl_->by_connection.erase(found);
    return true;
}

auto player_table::find(entity_id id) -> player_state * {
    const auto found{impl_->projections.find(id)};
    if (found == impl_->projections.end()) {
        return nullptr;
    }
    if (impl_->writeback.contains(id)) {
        impl_->flush_one(id);
    }
    impl_->refresh_one(id);
    impl_->writeback.insert(id);
    return &found->second;
}

auto player_table::find(entity_id id) const -> const player_state * {
    return impl_->find_const(id);
}

auto player_table::find_by_connection(std::uint64_t connection)
    -> player_state * {
    const auto found{impl_->by_connection.find(connection)};
    if (found == impl_->by_connection.end()) {
        return nullptr;
    }
    return find(found->second);
}

auto player_table::find_by_connection(std::uint64_t connection) const
    -> const player_state * {
    const auto found{impl_->by_connection.find(connection)};
    if (found == impl_->by_connection.end()) {
        return nullptr;
    }
    return impl_->find_const(found->second);
}

auto player_table::find_by_name(std::string_view name) -> player_state * {
    sync();
    for (auto &[id, value] : impl_->projections) {
        if (value.name == name) {
            impl_->writeback.insert(id);
            return &value;
        }
    }
    return nullptr;
}

auto player_table::find_by_name(std::string_view name) const
    -> const player_state * {
    sync();
    for (const auto &[id, value] : impl_->projections) {
        static_cast<void>(id);
        if (value.name == name) {
            return &value;
        }
    }
    return nullptr;
}

auto player_table::first() -> player_state * {
    sync();
    if (impl_->projections.empty()) {
        return nullptr;
    }
    const auto id{impl_->projections.begin()->first};
    impl_->writeback.insert(id);
    return &impl_->projections.begin()->second;
}

auto player_table::first() const -> const player_state * {
    sync();
    return impl_->projections.empty() ? nullptr
                                      : &impl_->projections.begin()->second;
}

auto player_table::nth(std::size_t index) const -> const player_state * {
    sync();
    if (index >= impl_->projections.size()) {
        return nullptr;
    }
    auto it{impl_->projections.begin()};
    std::advance(it, static_cast<std::ptrdiff_t>(index));
    return &it->second;
}

auto player_table::allocate_entity_id() -> result<entity_id> {
    return impl_->store->allocate_id();
}

} // namespace refrain::sim
