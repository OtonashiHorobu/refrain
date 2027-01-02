// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/sim/ecs.hpp>
#include <refrain/sim/player.hpp>
#include <refrain/world/model.hpp>

#include <entt/entt.hpp>

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace refrain::sim {

class world;

namespace detail {

/// Interned canonical key. Zero is the empty key; other ids are assigned in
/// first-seen order and never removed, so a borrowed view stays valid for the
/// lifetime of the pool. A size_t id cannot narrow the pool's index.
using string_id = std::size_t;

/// Stable intern pool for canonical strings. Components store ids, never a
/// per-entity copy of a type key; string values are materialised only when a
/// caller asks for a boundary projection.
class string_pool {
  public:
    [[nodiscard]] auto intern(std::string_view value) -> string_id;
    [[nodiscard]] auto view(string_id id) const -> std::string_view;
    [[nodiscard]] auto size() const -> std::size_t;

  private:
    struct transparent_hash {
        using is_transparent = void;
        [[nodiscard]] auto operator()(std::string_view value) const noexcept
            -> std::size_t {
            return std::hash<std::string_view>{}(value);
        }
        [[nodiscard]] auto operator()(const std::string &value) const noexcept
            -> std::size_t {
            return std::hash<std::string_view>{}(value);
        }
    };

    std::unordered_map<std::string, string_id, transparent_hash,
                       std::equal_to<>>
        ids_{};
    /// Deque storage keeps views stable across later interning, including for
    /// short strings that would otherwise move on vector growth.
    std::deque<std::string> values_{""};
    mutable std::shared_mutex mutex_{};
};

class entity_store;

/// Components of one runtime entity, grouped by the write set that accesses
/// them. Every entity is identified by its logical id inside `identity`; the
/// EnTT handle never leaves the store.
namespace component {

/// Logical id and interned canonical type key.
struct identity {
    entity_id id{0};
    string_id type{0};
};

/// Feet position in world space.
struct transform {
    double x{0.0};
    double y{0.0};
    double z{0.0};
};

/// Body rotation in degrees.
struct rotation {
    float yaw{0.0F};
    float pitch{0.0F};
};

/// Velocity, ground contact, held input, flight and pending validated move.
struct movement {
    double vx{0.0};
    double vy{0.0};
    double vz{0.0};
    double ground_y{0.0};
    player_input input{player_input::none};
    bool on_ground{false};
    bool flying{false};
    bool has_move_request{false};
    double move_x{0.0};
    double move_y{0.0};
    double move_z{0.0};
    bool move_on_ground{false};
};

/// Health, food, air, experience, death and damage bookkeeping.
struct survival {
    float health{20.0F};
    std::int32_t food_level{20};
    float saturation{5.0F};
    float exhaustion{0.0F};
    std::int32_t food_timer{0};
    std::int32_t air_supply{300};
    double fall_distance{0.0};
    std::int32_t invulnerable_time{0};
    float last_hurt{0.0F};
    float experience_progress{0.0F};
    std::int32_t experience_level{0};
    std::int32_t total_experience{0};
    bool dead{false};
    std::int32_t death_time{0};
    damage_source last_damage{damage_source::generic};
    std::uint64_t last_attacker{0};
    std::int32_t age{0};
};

/// Item stacks and selected hotbar slot; the held stack is
/// `slots[selected_slot]` when that slot exists.
struct inventory {
    std::vector<item_stack> slots{};
    std::uint8_t selected_slot{0};
};

/// Game mode and client view distance.
struct game_mode_state {
    std::uint32_t mode{0};
    std::int32_t view_distance{10};
};

/// Link from a player entity to its session and profile.
struct session_link {
    std::uint64_t connection{synthetic_connection};
    bool client_driven{false};
    std::array<std::uint8_t, profile_uuid_size> profile_id{};
    std::string name{};
    std::string world{};
};

/// Tag of an entity a loaded column carries. Such an entity keeps the position
/// the structure wrote; point-entity physics does not move it.
struct pinned {};

/// The loaded column that spawned the entity and owns its stored record.
struct column_origin {
    ::refrain::world::chunk_pos pos{};
};

/// Tag of an entity that participates in the point-entity gravity system.
struct point_physics {};

/// Tag of a non-player runtime entity (spawned or carried by a column).
struct runtime_entity {};

/// Tag of an entity driven by player physics, survival and session adapters.
struct player_entity {};

/// The canonical component tuple. Its index is the bit position in a
/// `component_mask`, so required-component queries need no runtime type lookup.
using tuple = std::tuple<identity, transform, rotation, movement, survival,
                         inventory, game_mode_state, session_link, pinned,
                         column_origin, point_physics, runtime_entity,
                         player_entity, entity_presentation>;

} // namespace component

/// Index of `T` in the canonical component tuple.
template <typename T, typename Tuple, std::size_t I = 0>
struct component_index_of
    : std::conditional_t<std::is_same_v<T, std::tuple_element_t<I, Tuple>>,
                         std::integral_constant<std::size_t, I>,
                         component_index_of<T, Tuple, I + 1>> {};

using component_mask = std::bitset<std::tuple_size_v<component::tuple>>;

/// Component mask with one bit set for each required component type.
template <typename... Cs>
[[nodiscard]] constexpr auto mask_of() noexcept -> component_mask {
    component_mask mask{};
    ((mask.set(component_index_of<Cs, component::tuple>::value)), ...);
    return mask;
}

struct component_mask_hash {
    [[nodiscard]] auto operator()(const component_mask &mask) const noexcept
        -> std::size_t {
        return static_cast<std::size_t>(mask.to_ullong());
    }
};

/// EnTT's storage returns `void` for empty tag types, so a query passes only
/// payload (non-empty) components to the visitor; tags participate in the
/// required-component filter.
template <typename... Cs>
using payload_tuple = decltype(std::tuple_cat(
    std::conditional_t<std::is_empty_v<Cs>, std::tuple<>,
                       std::tuple<Cs>>{}...));

template <typename Tuple> struct payload_invoker;

template <typename... Payload> struct payload_invoker<std::tuple<Payload...>> {
    template <typename F>
    static void invoke(entt::registry &registry, entt::entity handle,
                       entity_id id, F &&visit) {
        if constexpr (sizeof...(Payload) == 0) {
            visit(id);
        } else {
            visit(id, registry.get<Payload>(handle)...);
        }
    }
    template <typename F>
    static void invoke(const entt::registry &registry, entt::entity handle,
                       entity_id id, F &&visit) {
        if constexpr (sizeof...(Payload) == 0) {
            visit(id);
        } else {
            visit(id, std::as_const(registry.get<Payload>(handle))...);
        }
    }
};

/// Mutable view over one player entity's components, with the field names of
/// the boundary `player_state` projection. Systems bind this view directly to
/// the component storage, so no `player_state` is built or copied per tick.
struct player_components_view {
    entity_id &id;
    std::uint64_t &connection;
    bool &client_driven;
    std::array<std::uint8_t, profile_uuid_size> &profile_id;
    std::string &name;
    std::string &world;
    double &x;
    double &y;
    double &z;
    double &vx;
    double &vy;
    double &vz;
    float &yaw;
    float &pitch;
    bool &on_ground;
    std::uint32_t &game_mode;
    std::int32_t &view_distance;
    std::vector<item_stack> &inventory;
    std::uint8_t &selected_slot;
    player_input &input;
    bool &flying;
    double &ground_y;
    float &health;
    std::int32_t &food_level;
    float &saturation;
    float &exhaustion;
    std::int32_t &food_timer;
    std::int32_t &air_supply;
    double &fall_distance;
    std::int32_t &invulnerable_time;
    float &last_hurt;
    float &experience_progress;
    std::int32_t &experience_level;
    std::int32_t &total_experience;
    bool &dead;
    std::int32_t &death_time;
    damage_source &last_damage;
    std::uint64_t &last_attacker;
    std::int32_t &age;
    bool &has_move_request;
    double &move_x;
    double &move_y;
    double &move_z;
    bool &move_on_ground;
};

/// Fixed phase order of simulation systems. The order is a contract: a phase
/// reads the writes of every earlier phase and never runs before them.
enum class system_phase : std::uint8_t {
    player = 0,
    point_physics = 1,
};

/// One system's declared component sets and entry point. Read/write masks are
/// static metadata used by the query layer and by tests; scheduling is the
/// fixed phase table, not runtime reflection.
struct system_stage {
    std::string_view name{};
    system_phase phase{system_phase::player};
    component_mask reads{};
    component_mask writes{};
    void (*run)(::refrain::sim::world &, entity_store &){nullptr};
};

/// EnTT-backed entity storage and the deterministic query layer over it.
///
/// The registry is the only entity storage. `all_order_` is the canonical
/// ascending logical-id order of every live entity, including players, and is
/// the only order any query returns. `order_` and `player_order_` are the
/// ascending partitions backing the non-player `entity_view` and the player
/// index; component pools are never walked directly. The `player_table`
/// adapter is a boundary member of the store, not a component of an entity.
///
/// Cached filtered lists are keyed by required-component mask and rebuilt from
/// `all_order_` on structural change, so a recycled EnTT handle can never
/// change iteration order. Structural listeners only mark the cache stale;
/// they perform no gameplay work.
class entity_store {
  public:
    entity_store();
    entity_store(const entity_store &) = delete;
    auto operator=(const entity_store &) -> entity_store & = delete;
    entity_store(entity_store &&) = delete;
    auto operator=(entity_store &&) -> entity_store & = delete;
    ~entity_store();

    [[nodiscard]] auto size() const noexcept -> std::size_t {
        return order_.size();
    }
    [[nodiscard]] auto empty() const noexcept -> bool { return order_.empty(); }
    [[nodiscard]] auto player_count() const noexcept -> std::size_t {
        return player_order_.size();
    }
    [[nodiscard]] auto total_count() const noexcept -> std::size_t {
        return all_order_.size();
    }

    /// Player index adapter attached to this store.
    [[nodiscard]] auto players() noexcept -> player_table &;
    [[nodiscard]] auto players() const noexcept -> const player_table &;

    /// Canonical string pool backing interned type ids.
    [[nodiscard]] auto strings() noexcept -> string_pool & { return strings_; }
    [[nodiscard]] auto strings() const noexcept -> const string_pool & {
        return strings_;
    }

    /// Allocate the next logical id from the sequence player registration and
    /// entity spawn share. Fails when the signed 32-bit wire range is
    /// exhausted.
    [[nodiscard]] auto allocate_id() -> result<entity_id>;

    /// Handle of the live entity with `id`; `entt::null` when it is absent.
    [[nodiscard]] auto find(entity_id id) const noexcept -> entt::entity;

    /// Create one point entity with the given components and insert it into the
    /// sorted orders. Returns `entt::null` when `id` is already live.
    /// `column` marks an entity a loaded column owns.
    auto
    create(entity_id id, std::string type, double x, double y, double z,
           float yaw, float pitch, bool pinned,
           std::optional<::refrain::world::chunk_pos> column = std::nullopt)
        -> entt::entity;

    /// Create one player entity with all player components attached.
    auto create_player(const player_table::registration &record)
        -> result<entity_id>;

    [[nodiscard]] auto set_entity_presentation(entity_id id,
                                               entity_presentation value)
        -> bool;

    /// Destroy the entity with `id`, keeping the orders sorted; false when the
    /// id is not live.
    auto destroy(entity_id id) -> bool;

    /// Destroy a batch in one pass over the order. Removing entries from a
    /// sorted list preserves the relative order, so no re-sort is needed.
    void destroy(std::span<const entity_id> ids) noexcept;

    /// Rebuild the orders from the live identities and sort them by logical id.
    /// Used after a bulk load; the incremental spawn path does not need it.
    void rebuild_order();

    /// The single deterministic query entry point. `select<Cs...>()` returns
    /// the cached ascending logical ids of entities carrying every required
    /// component; `for_each<Cs...>()` visits `(id, Cs&...)` in that order.
    /// Structural changes while iterating a query are not supported: systems
    /// defer spawn/despawn to the end of their phase.
    template <typename... Cs>
    [[nodiscard]] auto select() const -> const std::vector<entity_id> & {
        return select_mask(mask_of<Cs...>());
    }

    template <typename... Cs, typename F> void for_each(F &&visit) {
        walk_query<Cs...>(iteration_scratch_, visit);
    }

    template <typename... Cs, typename F> void for_each(F &&visit) const {
        walk_query<Cs...>(iteration_scratch_, visit);
    }

    /// True when `id` carries every required component.
    template <typename... Cs>
    [[nodiscard]] auto has(entity_id id) const noexcept -> bool {
        const auto handle{find(id)};
        return handle != entt::null && registry_.all_of<Cs...>(handle);
    }

    /// Feet position of the player with the lowest logical id, for systems
    /// that need one reference position without reading the adapter table.
    [[nodiscard]] auto primary_player_position() const noexcept
        -> std::optional<std::pair<double, double>>;

    /// Loaded column that owns `id`, when the entity came from a column.
    [[nodiscard]] auto column_origin_of(entity_id id) const noexcept
        -> std::optional<::refrain::world::chunk_pos>;

    /// Bind a mutable view to one player entity's components, or return
    /// nullopt when `id` is not a live player.
    [[nodiscard]] auto player_view(entity_id id) noexcept
        -> std::optional<player_components_view>;

    /// Materialise a boundary `player_state` projection from components.
    [[nodiscard]] auto read_player(entity_id id) const
        -> std::optional<player_state>;
    /// Refresh an existing boundary projection from components with field-level
    /// diffing; unchanged fields are not assigned.
    void read_player(player_state &state) const;
    /// Write a boundary projection back into its entity's components.
    void write_player(const player_state &state);

    /// Number of query-cache rebuilds and order resizes since construction.
    /// Exposed for the deterministic allocation baseline.
    [[nodiscard]] auto query_rebuilds() const noexcept -> std::uint64_t {
        return query_rebuilds_;
    }
    [[nodiscard]] auto allocation_count() const noexcept -> std::uint64_t {
        return allocations_;
    }

    /// Components of the live entities. Only `entity_store` and the system
    /// layer may touch this: systems read and write through `for_each<Cs...>`.
    [[nodiscard]] auto registry() noexcept -> entt::registry & {
        return registry_;
    }
    [[nodiscard]] auto registry() const noexcept -> const entt::registry & {
        return registry_;
    }

    /// Flat projection of the non-player entity at `index` in the order. The
    /// caller checks the index.
    [[nodiscard]] auto projection_at(std::size_t index) const -> entity_state;
    /// Flat projection of the non-player entity with `id`, or nullopt when it
    /// is absent.
    [[nodiscard]] auto projection(entity_id id) const
        -> std::optional<entity_state>;

    /// Run the fixed-phase system table once.
    void run_systems(world &owner);

  private:
    /// Structural listener: bookkeeping only, no gameplay side effects.
    void on_structural_change(entt::registry &, entt::entity);

    /// Walk cached ids through a buffer that a nested query cannot overwrite.
    /// Structural changes abort the walk; systems defer spawn/despawn to the
    /// end of their phase.
    template <typename... Cs, typename F>
    void walk_query(std::vector<entity_id> &scratch, F &&visit) {
        const auto &ids{select<Cs...>()};
        const auto version{structural_version_};
        std::vector<entity_id> nested{};
        auto *walk{&scratch};
        if (query_depth_ != 0) {
            nested.assign(ids.begin(), ids.end());
            walk = &nested;
        } else {
            scratch.assign(ids.begin(), ids.end());
        }
        ++query_depth_;
        for (const auto id : *walk) {
            if (structural_version_ != version) {
                break;
            }
            payload_invoker<payload_tuple<Cs...>>::invoke(registry_, find(id),
                                                          id, visit);
        }
        --query_depth_;
        if (version != structural_version_) {
            query_cache_dirty_ = true;
        }
    }

    template <typename... Cs, typename F>
    void walk_query(std::vector<entity_id> &scratch, F &&visit) const {
        const auto &ids{select<Cs...>()};
        const auto version{structural_version_};
        std::vector<entity_id> nested{};
        auto *walk{&scratch};
        if (query_depth_ != 0) {
            nested.assign(ids.begin(), ids.end());
            walk = &nested;
        } else {
            scratch.assign(ids.begin(), ids.end());
        }
        ++query_depth_;
        for (const auto id : *walk) {
            if (structural_version_ != version) {
                break;
            }
            payload_invoker<payload_tuple<Cs...>>::invoke(registry_, find(id),
                                                          id, visit);
        }
        --query_depth_;
        if (version != structural_version_) {
            query_cache_dirty_ = true;
        }
    }

    [[nodiscard]] auto select_mask(const component_mask &mask) const
        -> const std::vector<entity_id> &;

    template <std::size_t... Is>
    [[nodiscard]] auto mask_of_handle(entt::entity handle,
                                      std::index_sequence<Is...>) const noexcept
        -> component_mask {
        component_mask mask{};
        ((mask[Is] =
              registry_.all_of<std::tuple_element_t<Is, component::tuple>>(
                  handle)),
         ...);
        return mask;
    }

    /// One sequence for player registration and entity spawn. Declared before
    /// the registry so the player table component that refers to it is
    /// destroyed first.
    detail::id_sequence ids_{};
    string_pool strings_{};
    entt::registry registry_{};
    /// Every live handle in ascending logical-id order. Canonical query order.
    std::vector<entt::entity> all_order_{};
    /// Non-player handles in ascending logical-id order (`entity_view`).
    std::vector<entt::entity> order_{};
    /// Player handles in ascending logical-id order (`player_table`).
    std::vector<entt::entity> player_order_{};
    /// Compatibility boundary adapter for session, command and network callers.
    /// Declared after the registry so its projections outlive component writes
    /// during store destruction.
    player_table players_;
    /// Logical id to handle. Only asked for lookups, never iterated.
    std::unordered_map<entity_id, entt::entity> by_id_{};
    /// Cached filtered id lists, keyed by required-component mask.
    mutable std::unordered_map<component_mask, std::vector<entity_id>,
                               component_mask_hash>
        query_cache_{};
    /// Reused id buffer for `for_each`, so iteration never holds a reference
    /// into a cache that a visitor could invalidate.
    mutable std::vector<entity_id> iteration_scratch_{};
    mutable std::size_t query_depth_{0};
    mutable bool query_cache_dirty_{true};
    mutable std::uint64_t structural_version_{0};
    mutable std::uint64_t query_rebuilds_{0};
    mutable std::uint64_t allocations_{0};
};

} // namespace detail
} // namespace refrain::sim
