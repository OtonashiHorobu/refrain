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
    /// Projections whose fields may have been mutated through a caller pointer.
    mutable std::unordered_set<entity_id> dirty{};
    /// Connection to entity id. Maintained on registration and removal and
    /// rebuilt on a full sync; it never decides iteration order.
    mutable std::unordered_map<std::uint64_t, entity_id> by_connection{};

    void rebind() noexcept {
        if (owned != nullptr) {
            store = owned.get();
        }
    }

    void flush() const {
        // A projection whose pointer was handed out may be mutated at any time
        // until the player is removed. Keep it in the write-back set so every
        // simulation boundary commits the latest adapter writes into the
        // components before reading them.
        for (const auto id : dirty) {
            const auto found{projections.find(id)};
            if (found != projections.end()) {
                store->write_player(found->second);
            }
        }
    }

    void refresh_one(entity_id id) const {
        const auto found{projections.find(id)};
        if (found != projections.end()) {
            store->read_player(found->second);
        }
    }

    void refresh() const {
        const auto &ids{store->select<component::player_entity>()};
        for (auto it{projections.begin()}; it != projections.end();) {
            if (!store->has<component::player_entity>(it->first)) {
                it = projections.erase(it);
            } else {
                ++it;
            }
        }
        by_connection.clear();
        for (const auto id : ids) {
            auto [it, inserted] = projections.try_emplace(id);
            static_cast<void>(inserted);
            store->read_player(it->second);
            by_connection.emplace(it->second.connection, id);
        }
    }

    void sync() const {
        flush();
        refresh();
    }

    [[nodiscard]] auto find_const(entity_id id) const -> const player_state * {
        flush();
        const auto found{projections.find(id)};
        if (found == projections.end()) {
            return nullptr;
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

player_table::player_table() noexcept
    : impl_{std::make_unique<detail::player_table_impl>()} {
    impl_->owned = std::make_unique<detail::entity_store>();
    impl_->store = impl_->owned.get();
}

player_table::player_table(detail::entity_store &store) noexcept
    : impl_{std::make_unique<detail::player_table_impl>()} {
    impl_->store = &store;
}

player_table::~player_table() = default;

player_table::player_table(player_table &&other) noexcept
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

auto player_table::operator=(player_table &&other) noexcept -> player_table & {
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

void player_table::flush() const { impl_->flush(); }

void player_table::refresh() const { impl_->refresh(); }

auto player_table::size() const noexcept -> std::size_t {
    return impl_->projections.size();
}

void player_table::sync() const { impl_->sync(); }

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
        impl_->dirty.insert(id);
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
    impl_->dirty.erase(id);
    impl_->by_connection.erase(found);
    return true;
}

auto player_table::find(entity_id id) -> player_state * {
    impl_->flush();
    const auto found{impl_->projections.find(id)};
    if (found == impl_->projections.end()) {
        return nullptr;
    }
    impl_->refresh_one(id);
    impl_->dirty.insert(id);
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
            impl_->dirty.insert(id);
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
    impl_->dirty.insert(id);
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
