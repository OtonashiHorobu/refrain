// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include "entity_store.hpp"

#include <algorithm>
#include <cstddef>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace refrain::sim::detail {

namespace {

/// Assign only when the value differs, so a boundary synchronisation of an
/// unchanged field never allocates or touches a string/vector payload.
template <typename T> void sync_field(T &destination, const T &source) {
    if (!(destination == source)) {
        destination = source;
    }
}

/// Copy one player entity's components into the boundary projection, assigning
/// only fields whose value changed.
void extract_player(const entt::registry &registry, entt::entity handle,
                    player_state &state) {
    const auto &identity{registry.get<component::identity>(handle)};
    const auto &transform{registry.get<component::transform>(handle)};
    const auto &rotation{registry.get<component::rotation>(handle)};
    const auto &movement{registry.get<component::movement>(handle)};
    const auto &survival{registry.get<component::survival>(handle)};
    const auto &inventory{registry.get<component::inventory>(handle)};
    const auto &mode{registry.get<component::game_mode_state>(handle)};
    const auto &session{registry.get<component::session_link>(handle)};

    sync_field(state.id, identity.id);
    sync_field(state.connection, session.connection);
    sync_field(state.client_driven, session.client_driven);
    sync_field(state.profile_id, session.profile_id);
    sync_field(state.name, session.name);
    sync_field(state.world, session.world);
    sync_field(state.x, transform.x);
    sync_field(state.y, transform.y);
    sync_field(state.z, transform.z);
    sync_field(state.vx, movement.vx);
    sync_field(state.vy, movement.vy);
    sync_field(state.vz, movement.vz);
    sync_field(state.yaw, rotation.yaw);
    sync_field(state.pitch, rotation.pitch);
    sync_field(state.on_ground, movement.on_ground);
    sync_field(state.game_mode, mode.mode);
    sync_field(state.view_distance, mode.view_distance);
    sync_field(state.inventory, inventory.slots);
    sync_field(state.selected_slot, inventory.selected_slot);
    sync_field(state.input, movement.input);
    sync_field(state.flying, movement.flying);
    sync_field(state.ground_y, movement.ground_y);
    sync_field(state.health, survival.health);
    sync_field(state.food_level, survival.food_level);
    sync_field(state.saturation, survival.saturation);
    sync_field(state.exhaustion, survival.exhaustion);
    sync_field(state.food_timer, survival.food_timer);
    sync_field(state.air_supply, survival.air_supply);
    sync_field(state.fall_distance, survival.fall_distance);
    sync_field(state.invulnerable_time, survival.invulnerable_time);
    sync_field(state.last_hurt, survival.last_hurt);
    sync_field(state.experience_progress, survival.experience_progress);
    sync_field(state.experience_level, survival.experience_level);
    sync_field(state.total_experience, survival.total_experience);
    sync_field(state.dead, survival.dead);
    sync_field(state.death_time, survival.death_time);
    sync_field(state.last_damage, survival.last_damage);
    sync_field(state.last_attacker, survival.last_attacker);
    sync_field(state.age, survival.age);
    sync_field(state.has_move_request, movement.has_move_request);
    sync_field(state.move_x, movement.move_x);
    sync_field(state.move_y, movement.move_y);
    sync_field(state.move_z, movement.move_z);
    sync_field(state.move_on_ground, movement.move_on_ground);
}

/// Copy one boundary projection into the entity's components.
void apply_player(entt::registry &registry, entt::entity handle,
                  const player_state &state) {
    auto &transform{registry.get<component::transform>(handle)};
    auto &rotation{registry.get<component::rotation>(handle)};
    auto &movement{registry.get<component::movement>(handle)};
    auto &survival{registry.get<component::survival>(handle)};
    auto &inventory{registry.get<component::inventory>(handle)};
    auto &mode{registry.get<component::game_mode_state>(handle)};
    auto &session{registry.get<component::session_link>(handle)};

    sync_field(session.connection, state.connection);
    sync_field(session.client_driven, state.client_driven);
    sync_field(session.profile_id, state.profile_id);
    sync_field(session.name, state.name);
    sync_field(session.world, state.world);
    sync_field(transform.x, state.x);
    sync_field(transform.y, state.y);
    sync_field(transform.z, state.z);
    sync_field(movement.vx, state.vx);
    sync_field(movement.vy, state.vy);
    sync_field(movement.vz, state.vz);
    sync_field(rotation.yaw, state.yaw);
    sync_field(rotation.pitch, state.pitch);
    sync_field(movement.on_ground, state.on_ground);
    sync_field(mode.mode, state.game_mode);
    sync_field(mode.view_distance, state.view_distance);
    sync_field(inventory.slots, state.inventory);
    sync_field(inventory.selected_slot, state.selected_slot);
    sync_field(movement.input, state.input);
    sync_field(movement.flying, state.flying);
    sync_field(movement.ground_y, state.ground_y);
    sync_field(survival.health, state.health);
    sync_field(survival.food_level, state.food_level);
    sync_field(survival.saturation, state.saturation);
    sync_field(survival.exhaustion, state.exhaustion);
    sync_field(survival.food_timer, state.food_timer);
    sync_field(survival.air_supply, state.air_supply);
    sync_field(survival.fall_distance, state.fall_distance);
    sync_field(survival.invulnerable_time, state.invulnerable_time);
    sync_field(survival.last_hurt, state.last_hurt);
    sync_field(survival.experience_progress, state.experience_progress);
    sync_field(survival.experience_level, state.experience_level);
    sync_field(survival.total_experience, state.total_experience);
    sync_field(survival.dead, state.dead);
    sync_field(survival.death_time, state.death_time);
    sync_field(survival.last_damage, state.last_damage);
    sync_field(survival.last_attacker, state.last_attacker);
    sync_field(survival.age, state.age);
    sync_field(movement.has_move_request, state.has_move_request);
    sync_field(movement.move_x, state.move_x);
    sync_field(movement.move_y, state.move_y);
    sync_field(movement.move_z, state.move_z);
    sync_field(movement.move_on_ground, state.move_on_ground);
}

/// Flatten the components of one non-player entity into the read projection.
[[nodiscard]] auto project(const entt::registry &registry,
                           const string_pool &strings, entt::entity handle)
    -> entity_state {
    const auto &identity{registry.get<component::identity>(handle)};
    const auto &transform{registry.get<component::transform>(handle)};
    const auto &rotation{registry.get<component::rotation>(handle)};
    const auto &movement{registry.get<component::movement>(handle)};
    entity_state state{};
    state.id = identity.id;
    state.type = std::string{strings.view(identity.type)};
    state.x = transform.x;
    state.y = transform.y;
    state.z = transform.z;
    state.vx = movement.vx;
    state.vy = movement.vy;
    state.vz = movement.vz;
    state.yaw = rotation.yaw;
    state.pitch = rotation.pitch;
    state.on_ground = movement.on_ground;
    state.pinned = registry.all_of<component::pinned>(handle);
    if (const auto *presentation =
            registry.try_get<entity_presentation>(handle)) {
        state.presentation = *presentation;
    }
    return state;
}

/// Insert a handle into an order sorted by ascending logical id. In normal
/// simulation the id is the highest so far and this appends; inserting by id
/// keeps the order valid even when a caller creates ids out of sequence.
void insert_sorted(std::vector<entt::entity> &order, entt::entity handle,
                   const entt::registry &registry, std::uint64_t &allocations) {
    const auto id{registry.get<component::identity>(handle).id};
    const auto position{std::lower_bound(
        order.begin(), order.end(), id,
        [&registry](entt::entity other, entity_id key) {
            return registry.get<component::identity>(other).id < key;
        })};
    if (order.size() == order.capacity()) {
        ++allocations;
    }
    order.insert(position, handle);
}

} // namespace

auto string_pool::intern(std::string_view value) -> string_id {
    if (value.empty()) {
        return 0;
    }
    {
        const std::shared_lock lock{mutex_};
        const auto found{ids_.find(value)};
        if (found != ids_.end()) {
            return found->second;
        }
    }
    // A string not yet interned takes the write lock and re-checks, so two
    // readers never see two ids for one key. The read lock is released first:
    // upgrading a shared lock in place would deadlock on the same thread.
    std::unique_lock unique{mutex_};
    const auto again{ids_.find(value)};
    if (again != ids_.end()) {
        return again->second;
    }
    const auto id{static_cast<string_id>(values_.size())};
    values_.emplace_back(value);
    ids_.emplace(values_.back(), id);
    return id;
}

auto string_pool::view(string_id id) const -> std::string_view {
    const std::shared_lock lock{mutex_};
    if (id >= values_.size()) {
        return {};
    }
    return values_[id];
}

auto string_pool::size() const -> std::size_t {
    const std::shared_lock lock{mutex_};
    return values_.size();
}

entity_store::entity_store() : players_{*this} {
    // Structural listeners maintain cache staleness only. No gameplay side
    // effect is allowed in a listener.
    const auto connect =
        [this]<typename... Cs>(std::type_identity<std::tuple<Cs...>>) {
            (registry_.on_construct<Cs>()
                 .template connect<&entity_store::on_structural_change>(this),
             ...);
            (registry_.on_destroy<Cs>()
                 .template connect<&entity_store::on_structural_change>(this),
             ...);
        };
    connect(std::type_identity<component::tuple>{});
}

entity_store::~entity_store() = default;

void entity_store::on_structural_change(entt::registry &, entt::entity) {
    ++structural_version_;
    query_cache_dirty_ = true;
}

auto entity_store::players() noexcept -> player_table & { return players_; }

auto entity_store::players() const noexcept -> const player_table & {
    return players_;
}

auto entity_store::allocate_id() -> result<entity_id> {
    return ids_.allocate();
}

auto entity_store::find(entity_id id) const noexcept -> entt::entity {
    const auto found{by_id_.find(id)};
    return found == by_id_.end() ? entt::null : found->second;
}

auto entity_store::create(entity_id id, std::string type, double x, double y,
                          double z, float yaw, float pitch, bool pinned,
                          std::optional<::refrain::world::chunk_pos> column)
    -> entt::entity {
    if (by_id_.contains(id)) {
        return entt::null;
    }
    const auto handle{registry_.create()};
    registry_.emplace<component::identity>(
        handle, component::identity{.id = id, .type = strings_.intern(type)});
    registry_.emplace<component::transform>(
        handle, component::transform{.x = x, .y = y, .z = z});
    registry_.emplace<component::rotation>(
        handle, component::rotation{.yaw = yaw, .pitch = pitch});
    registry_.emplace<component::movement>(handle);
    registry_.emplace<component::runtime_entity>(handle);
    if (pinned) {
        registry_.emplace<component::pinned>(handle);
    } else {
        registry_.emplace<component::point_physics>(handle);
        registry_.emplace<entity_presentation>(handle);
    }
    if (column.has_value()) {
        registry_.emplace<component::column_origin>(
            handle, component::column_origin{.pos = *column});
    }
    by_id_.emplace(id, handle);
    insert_sorted(all_order_, handle, registry_, allocations_);
    insert_sorted(order_, handle, registry_, allocations_);
    return handle;
}

auto entity_store::set_entity_presentation(entity_id id,
                                           entity_presentation value) -> bool {
    const auto handle{find(id)};
    if (handle == entt::null)
        return false;
    auto *current{registry_.try_get<entity_presentation>(handle)};
    if (current == nullptr)
        return false;
    *current = value;
    return true;
}

auto entity_store::create_player(const player_table::registration &record)
    -> result<entity_id> {
    auto id{ids_.allocate()};
    if (!id) {
        return std::unexpected{std::move(id.error())};
    }
    if (by_id_.contains(*id)) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "logical entity id already live")};
    }
    const auto handle{registry_.create()};
    registry_.emplace<component::identity>(
        handle, component::identity{
                    .id = *id, .type = strings_.intern("minecraft:player")});
    registry_.emplace<component::transform>(handle, component::transform{
                                                        .x = record.x,
                                                        .y = record.y,
                                                        .z = record.z,
                                                    });
    registry_.emplace<component::rotation>(handle);
    registry_.emplace<component::movement>(
        handle, component::movement{.ground_y = record.y});
    registry_.emplace<component::survival>(handle);
    registry_.emplace<component::inventory>(
        handle, component::inventory{
                    .slots = std::vector<item_stack>(record.inventory_slots)});
    registry_.emplace<component::game_mode_state>(
        handle, component::game_mode_state{.mode = record.game_mode});
    registry_.emplace<component::session_link>(
        handle, component::session_link{
                    .connection = record.connection,
                    .client_driven = record.client_driven,
                    .profile_id = record.profile_id,
                    .name = record.name,
                    .world = record.world,
                });
    registry_.emplace<component::player_entity>(handle);
    by_id_.emplace(*id, handle);
    insert_sorted(all_order_, handle, registry_, allocations_);
    insert_sorted(player_order_, handle, registry_, allocations_);
    ++allocations_;
    return *id;
}

auto entity_store::destroy(entity_id id) -> bool {
    const auto found{by_id_.find(id)};
    if (found == by_id_.end()) {
        return false;
    }
    const auto handle{found->second};
    by_id_.erase(found);
    registry_.destroy(handle);
    auto remove = [handle](std::vector<entt::entity> &order) {
        const auto position{std::find(order.begin(), order.end(), handle)};
        if (position != order.end()) {
            order.erase(position);
        }
    };
    remove(all_order_);
    remove(order_);
    remove(player_order_);
    return true;
}

void entity_store::destroy(std::span<const entity_id> ids) noexcept {
    auto removed{false};
    for (const auto id : ids) {
        const auto found{by_id_.find(id)};
        if (found == by_id_.end()) {
            continue;
        }
        registry_.destroy(found->second);
        by_id_.erase(found);
        removed = true;
    }
    if (!removed) {
        return;
    }
    // Removing entries from the sorted orders keeps the relative order, so a
    // single pass compacting the dead handles is enough.
    auto compact = [this](std::vector<entt::entity> &order) {
        order.erase(std::remove_if(order.begin(), order.end(),
                                   [this](entt::entity handle) {
                                       return !registry_.valid(handle);
                                   }),
                    order.end());
    };
    compact(all_order_);
    compact(order_);
    compact(player_order_);
}

void entity_store::rebuild_order() {
    // A rebuild only re-sorts: `create` always appends and `destroy` always
    // removes, so the orders hold exactly the live handles at every point.
    const auto by_logical_id = [this](entt::entity left, entt::entity right) {
        return registry_.get<component::identity>(left).id <
               registry_.get<component::identity>(right).id;
    };
    std::sort(all_order_.begin(), all_order_.end(), by_logical_id);
    std::sort(order_.begin(), order_.end(), by_logical_id);
    std::sort(player_order_.begin(), player_order_.end(), by_logical_id);
}

auto entity_store::select_mask(const component_mask &mask) const
    -> const std::vector<entity_id> & {
    if (!query_cache_dirty_) {
        const auto found{query_cache_.find(mask)};
        if (found != query_cache_.end()) {
            return found->second;
        }
    } else {
        query_cache_.clear();
        query_cache_dirty_ = false;
    }
    std::vector<entity_id> ids{};
    ids.reserve(all_order_.size());
    const auto indices{
        std::make_index_sequence<std::tuple_size_v<component::tuple>>{}};
    for (const auto handle : all_order_) {
        if ((mask_of_handle(handle, indices) & mask) == mask) {
            ids.push_back(registry_.get<component::identity>(handle).id);
        }
    }
    ++query_rebuilds_;
    ++allocations_;
    return query_cache_.emplace(mask, std::move(ids)).first->second;
}

auto entity_store::primary_player_position() const noexcept
    -> std::optional<std::pair<double, double>> {
    const auto &ids{select<component::player_entity, component::transform>()};
    if (ids.empty()) {
        return std::nullopt;
    }
    const auto &transform{
        registry_.get<component::transform>(find(ids.front()))};
    return std::pair{transform.x, transform.z};
}

auto entity_store::column_origin_of(entity_id id) const noexcept
    -> std::optional<::refrain::world::chunk_pos> {
    const auto handle{find(id)};
    if (handle == entt::null) {
        return std::nullopt;
    }
    const auto *origin{registry_.try_get<component::column_origin>(handle)};
    if (origin == nullptr) {
        return std::nullopt;
    }
    return origin->pos;
}

auto entity_store::player_view(entity_id id) noexcept
    -> std::optional<player_components_view> {
    const auto handle{find(id)};
    if (handle == entt::null ||
        !registry_.all_of<component::player_entity>(handle)) {
        return std::nullopt;
    }
    auto &identity{registry_.get<component::identity>(handle)};
    auto &transform{registry_.get<component::transform>(handle)};
    auto &rotation{registry_.get<component::rotation>(handle)};
    auto &movement{registry_.get<component::movement>(handle)};
    auto &survival{registry_.get<component::survival>(handle)};
    auto &inventory{registry_.get<component::inventory>(handle)};
    auto &mode{registry_.get<component::game_mode_state>(handle)};
    auto &session{registry_.get<component::session_link>(handle)};
    return player_components_view{
        .id = identity.id,
        .connection = session.connection,
        .client_driven = session.client_driven,
        .profile_id = session.profile_id,
        .name = session.name,
        .world = session.world,
        .x = transform.x,
        .y = transform.y,
        .z = transform.z,
        .vx = movement.vx,
        .vy = movement.vy,
        .vz = movement.vz,
        .yaw = rotation.yaw,
        .pitch = rotation.pitch,
        .on_ground = movement.on_ground,
        .game_mode = mode.mode,
        .view_distance = mode.view_distance,
        .inventory = inventory.slots,
        .selected_slot = inventory.selected_slot,
        .input = movement.input,
        .flying = movement.flying,
        .ground_y = movement.ground_y,
        .health = survival.health,
        .food_level = survival.food_level,
        .saturation = survival.saturation,
        .exhaustion = survival.exhaustion,
        .food_timer = survival.food_timer,
        .air_supply = survival.air_supply,
        .fall_distance = survival.fall_distance,
        .invulnerable_time = survival.invulnerable_time,
        .last_hurt = survival.last_hurt,
        .experience_progress = survival.experience_progress,
        .experience_level = survival.experience_level,
        .total_experience = survival.total_experience,
        .dead = survival.dead,
        .death_time = survival.death_time,
        .last_damage = survival.last_damage,
        .last_attacker = survival.last_attacker,
        .age = survival.age,
        .has_move_request = movement.has_move_request,
        .move_x = movement.move_x,
        .move_y = movement.move_y,
        .move_z = movement.move_z,
        .move_on_ground = movement.move_on_ground,
    };
}

auto entity_store::read_player(entity_id id) const
    -> std::optional<player_state> {
    const auto handle{find(id)};
    if (handle == entt::null ||
        !registry_.all_of<component::player_entity>(handle)) {
        return std::nullopt;
    }
    player_state state{};
    extract_player(registry_, handle, state);
    return state;
}

void entity_store::read_player(player_state &state) const {
    const auto handle{find(state.id)};
    if (handle != entt::null &&
        registry_.all_of<component::player_entity>(handle)) {
        extract_player(registry_, handle, state);
    }
}

void entity_store::write_player(const player_state &state) {
    const auto handle{find(state.id)};
    if (handle != entt::null &&
        registry_.all_of<component::player_entity>(handle)) {
        apply_player(registry_, handle, state);
    }
}

auto entity_store::projection_at(std::size_t index) const -> entity_state {
    return project(registry_, strings_, order_[index]);
}

auto entity_store::projection(entity_id id) const
    -> std::optional<entity_state> {
    const auto handle{find(id)};
    if (handle == entt::null ||
        !registry_.all_of<component::identity>(handle) ||
        registry_.all_of<component::player_entity>(handle)) {
        return std::nullopt;
    }
    return project(registry_, strings_, handle);
}

} // namespace refrain::sim::detail

namespace refrain::sim {

auto entity_view::size() const noexcept -> std::size_t {
    return store_ == nullptr ? 0 : store_->size();
}

auto entity_view::empty() const noexcept -> bool { return size() == 0; }

auto entity_view::at(std::size_t index) const -> std::optional<entity_state> {
    if (store_ == nullptr || index >= store_->size()) {
        return std::nullopt;
    }
    return store_->projection_at(index);
}

auto entity_view::find(entity_id id) const -> std::optional<entity_state> {
    if (store_ == nullptr) {
        return std::nullopt;
    }
    return store_->projection(id);
}

} // namespace refrain::sim
