// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Component split, deterministic query layer and adapter equivalence for the
// runtime entity registry. These tests pin the invariants that let systems
// read components directly without an entity_state copy while the external
// player projection stays behaviourally identical.

#include "sim/entity_store.hpp"
#include "sim/systems.hpp"

#include <refrain/data/checksum.hpp>
#include <refrain/data/nbt.hpp>
#include <refrain/sim/player_physics.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/create.hpp>
#include <refrain/world/model.hpp>
#include <refrain/world/store.hpp>

#include "support/scratch_directory.hpp"

#include <boost/ut.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace data = refrain::data;
namespace detail = refrain::sim::detail;
namespace sim = refrain::sim;
namespace world_ns = refrain::world;

[[nodiscard]] auto open_empty_world(const std::filesystem::path &root)
    -> std::optional<sim::world> {
    if (!world_ns::create_world(root.string(), 1, "ecs-components")) {
        return std::nullopt;
    }
    auto opened{sim::world::open(root.string())};
    if (!opened) {
        return std::nullopt;
    }
    return std::optional<sim::world>{std::move(*opened)};
}

[[nodiscard]] auto make_column(std::vector<world_ns::entity_record> entities)
    -> world_ns::chunk {
    world_ns::chunk value{};
    value.format_version = world_ns::chunk_format_version;
    value.status = world_ns::chunk_status::full;
    value.y_pos = 0;
    world_ns::section_record section{};
    section.y = 0;
    section.kind = world_ns::section_kind::single_value;
    section.bits_per_entry = 0;
    section.palette.push_back(world_ns::palette_entry{
        .key = "minecraft:stone", .count = 4096, .state = 0});
    section.biome_kind = world_ns::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    value.sections.push_back(std::move(section));
    world_ns::canonicalize_entities(entities);
    value.entities = std::move(entities);
    return value;
}

[[nodiscard]] auto make_entity_record(std::string id, double x)
    -> world_ns::entity_record {
    world_ns::entity_record record{};
    record.id = std::move(id);
    record.x = x;
    record.y = 65.0;
    record.z = 0.5;
    record.yaw = 90.0F;
    record.pitch = 0.0F;
    record.pos =
        world_ns::block_pos{.x = static_cast<std::int32_t>(x), .y = 65, .z = 0};
    return record;
}

[[nodiscard]] auto read_source(std::string_view relative) -> std::string {
    const auto path{std::filesystem::path{REFRAIN_SOURCE_DIR} / relative};
    std::ifstream file{path};
    if (!file) {
        return {};
    }
    return std::string{std::istreambuf_iterator<char>{file},
                       std::istreambuf_iterator<char>{}};
}

[[nodiscard]] auto sim_sources() -> std::vector<std::string> {
    std::vector<std::string> contents{};
    const auto directory{std::filesystem::path{REFRAIN_SOURCE_DIR} / "src/sim"};
    for (const auto &entry : std::filesystem::directory_iterator{directory}) {
        if (entry.path().extension() != ".cpp") {
            continue;
        }
        std::ifstream file{entry.path()};
        if (file) {
            contents.emplace_back(std::istreambuf_iterator<char>{file},
                                  std::istreambuf_iterator<char>{});
        }
    }
    return contents;
}

} // namespace

suite<"sim/ecs-components"> ecs_components_tests = [] {
    "player state splits into components and the table acts as an index"_test =
        [] {
            const refrain::test_support::scratch_directory scratch;
            auto level{open_empty_world(scratch.path() / "world")};
            expect(level.has_value());
            if (!level) {
                return;
            }
            auto &store{level->entity_store()};
            const auto id{level->add_player(sim::player_table::registration{
                .connection = 7,
                .client_driven = true,
                .name = "Alice",
                .world = "overworld",
                .x = 1.0,
                .y = 64.0,
                .z = 2.0,
                .game_mode = sim::game_mode_creative,
                .inventory_slots = 36,
            })};
            expect(id.has_value());
            if (!id) {
                return;
            }
            expect(store.total_count() == 1U);
            expect(store.player_count() == 1U);
            expect(store.size() == 0U);
            expect(store.has<detail::component::identity>(*id));
            expect(store.has<detail::component::transform>(*id));
            expect(store.has<detail::component::rotation>(*id));
            expect(store.has<detail::component::movement>(*id));
            expect(store.has<detail::component::survival>(*id));
            expect(store.has<detail::component::inventory>(*id));
            expect(store.has<detail::component::game_mode_state>(*id));
            expect(store.has<detail::component::session_link>(*id));
            expect(store.has<detail::component::player_entity>(*id));
            expect(!store.has<detail::component::point_physics>(*id));
            expect(!store.has<detail::component::runtime_entity>(*id));

            // Type keys are interned in the component, not copied per entity.
            const auto &identity{
                store.registry().get<detail::component::identity>(
                    store.find(*id))};
            expect(identity.type != 0U);
            expect(store.strings().view(identity.type) == "minecraft:player");
            expect(!level->entity(*id).has_value());

            auto view{store.player_view(*id)};
            expect(view.has_value());
            if (view) {
                expect(view->x == 1.0 && view->y == 64.0 && view->z == 2.0);
                expect(view->connection == 7U);
                expect(view->client_driven);
                expect(view->name == "Alice");
                expect(view->game_mode == sim::game_mode_creative);
                expect(view->inventory.size() == 36U);
                expect(view->health == 20.0F);
                expect(view->air_supply == 300);
                view->health = 13.0F;
            }
            // A component-bound system write is visible through the projection
            // adapter once the boundary refreshes it.
            level->players().refresh();
            expect(level->player(*id) != nullptr);
            if (auto *projected{level->player(*id)}) {
                expect(projected->health == 13.0F);
                projected->food_level = 11;
            }
            level->players().sync();
            expect(view.has_value());
            if (view) {
                expect(view->food_level == 11);
            }
        };

    "queries visit ascending logical ids regardless of creation order or handle reuse"_test =
        [] {
            detail::entity_store store{};
            const auto make = [&store](sim::entity_id id, std::string_view type,
                                       bool with_origin) {
                static_cast<void>(store.create(
                    id, std::string{type}, static_cast<double>(id), 10.0, 0.0,
                    0.0F, 0.0F, false,
                    with_origin ? std::optional<
                                      world_ns::chunk_pos>{world_ns::chunk_pos{
                                      .x = 0, .z = 0}}
                                : std::nullopt));
            };
            // Insert in non-ascending logical-id order; the query must not
            // follow the EnTT creation sequence.
            make(7, "minecraft:pig", false);
            make(3, "minecraft:cow", true);
            make(9, "minecraft:sheep", false);
            make(1, "minecraft:pig", true);
            make(5, "minecraft:cow", false);

            expect(store.select<detail::component::identity>() ==
                   std::vector<sim::entity_id>{1, 3, 5, 7, 9});
            expect(store.select<detail::component::column_origin>() ==
                   std::vector<sim::entity_id>{1, 3});
            expect(store.select<detail::component::runtime_entity>() ==
                   std::vector<sim::entity_id>{1, 3, 5, 7, 9});

            // Destroying and creating recycles EnTT handles out of logical-id
            // order, which is the negative case for raw pool iteration.
            expect(store.destroy(3));
            expect(store.destroy(7));
            make(2, "minecraft:pig", true);
            make(4, "minecraft:cow", false);
            expect(store.select<detail::component::identity>() ==
                   std::vector<sim::entity_id>{1, 2, 4, 5, 9});
            expect(store.select<detail::component::column_origin>() ==
                   std::vector<sim::entity_id>{1, 2});
            std::vector<sim::entity_id> visited{};
            store.for_each<detail::component::runtime_entity,
                           detail::component::transform>(
                [&visited](sim::entity_id id,
                           detail::component::transform &tf) {
                    visited.push_back(id);
                    tf.y += 1.0;
                });
            expect(visited == std::vector<sim::entity_id>{1, 2, 4, 5, 9});
            expect(store.registry()
                       .get<detail::component::transform>(store.find(9))
                       .y == 11.0);
        };

    "component presence filters rebuild deterministically on structural change"_test =
        [] {
            detail::entity_store store{};
            for (const auto id : {5U, 1U, 4U, 2U, 3U}) {
                static_cast<void>(store.create(id, "minecraft:pig", 0.0, 0.0,
                                               0.0, 0.0F, 0.0F, false));
            }
            const auto before{store.query_rebuilds()};
            const auto initial{store.select<detail::component::pinned>()};
            expect(initial.empty());
            expect(store.query_rebuilds() > before);

            // Adding and removing a tag invalidates the cached filtered list.
            store.registry().emplace<detail::component::pinned>(store.find(4));
            store.registry().emplace<detail::component::pinned>(store.find(2));
            expect(store.select<detail::component::pinned>() ==
                   std::vector<sim::entity_id>{2, 4});
            store.registry().remove<detail::component::pinned>(store.find(2));
            expect(store.select<detail::component::pinned>() ==
                   std::vector<sim::entity_id>{4});
            expect(store.select<detail::component::transform,
                                detail::component::rotation>() ==
                   std::vector<sim::entity_id>{1, 2, 3, 4, 5});
            expect(store.destroy(1));
            expect(store.select<detail::component::pinned>() ==
                   std::vector<sim::entity_id>{4});
            expect(store.select<detail::component::identity>() ==
                   std::vector<sim::entity_id>{2, 3, 4, 5});
        };

    "systems declare read and write sets and run in fixed phase order"_test =
        [] {
            const auto stages{detail::system_stages()};
            expect(stages.size() == 2U);
            for (std::size_t index{1}; index < stages.size(); ++index) {
                expect(stages[index - 1].phase < stages[index].phase);
            }
            for (const auto &stage : stages) {
                expect(stage.name.size() > 0U);
                expect(stage.run != nullptr);
                expect(stage.reads.any());
                expect(stage.writes.any());
            }
            // The player phase declares every component the player view can
            // touch; the point-physics phase declares only transform/movement.
            expect(stages[0].reads.test(
                detail::component_index_of<detail::component::survival,
                                           detail::component::tuple>::value));
            expect(stages[0].writes ==
                   detail::mask_of<detail::component::transform,
                                   detail::component::movement,
                                   detail::component::survival>());
            expect(stages[1].writes ==
                   detail::mask_of<detail::component::transform,
                                   detail::component::movement>());
            expect((stages[0].writes & stages[1].writes) ==
                   detail::mask_of<detail::component::transform,
                                   detail::component::movement>());
        };

    "type keys are interned and never affect the state hash"_test = [] {
        const refrain::test_support::scratch_directory scratch;
        auto first{open_empty_world(scratch.path() / "first")};
        auto second{open_empty_world(scratch.path() / "second")};
        expect(first.has_value() && second.has_value());
        if (!first || !second) {
            return;
        }
        // Pre-intern in opposite orders so the same type string gets different
        // ids in the two stores while the spawned entities are identical.
        static_cast<void>(
            first->entity_store().strings().intern("minecraft:cow"));
        static_cast<void>(
            second->entity_store().strings().intern("minecraft:pig"));
        for (auto *level : {&*first, &*second}) {
            expect(level->spawn_entity("minecraft:pig", 0.5, 20.0, 0.5)
                       .has_value());
            expect(level->spawn_entity("minecraft:cow", 1.5, 20.0, 1.5)
                       .has_value());
        }
        const auto &first_ids{first->entity_store()
                                  .select<detail::component::runtime_entity,
                                          detail::component::identity>()};
        expect(first_ids == std::vector<sim::entity_id>{1, 2});
        const auto first_pig{
            first->entity_store()
                .registry()
                .get<detail::component::identity>(first->entity_store().find(1))
                .type};
        const auto second_pig{second->entity_store()
                                  .registry()
                                  .get<detail::component::identity>(
                                      second->entity_store().find(1))
                                  .type};
        expect(first_pig != second_pig);
        expect(data::to_hex(first->state_hash()) ==
               data::to_hex(second->state_hash()));
        const auto projected{first->entity(1)};
        expect(projected.has_value());
        if (projected) {
            expect(projected->type == "minecraft:pig");
        }
        // Interning a canonical key twice yields one id.
        const auto pool_size{first->entity_store().strings().size()};
        expect(first->entity_store().strings().intern("minecraft:pig") ==
               first_pig);
        expect(first->entity_store().strings().size() == pool_size);
    };

    "simulation sources keep one query entry and no ctx or reflection"_test =
        [] {
            const auto sources{sim_sources()};
            expect(!sources.empty());
            for (const auto &source : sources) {
                expect(source.find("registry.ctx") == std::string::npos);
                expect(source.find("entt::meta") == std::string::npos);
                expect(source.find("entt::reflect") == std::string::npos);
            }
            // Every gameplay translation unit outside the store and system
            // table reaches entities only through the query layer; raw pool
            // iteration, raw views and single-component player storage are
            // forbidden in gameplay code.
            for (const auto &name :
                 {"player_physics.cpp", "world.cpp", "player.cpp",
                  "systems.cpp", "item.cpp", "light.cpp", "block_light.cpp",
                  "replay.cpp", "rng.cpp", "world_clock.cpp"}) {
                const auto source{read_source(std::string{"src/sim/"} + name)};
                expect(!source.empty());
                expect(source.find("registry.view") == std::string::npos);
                expect(source.find("registry.each") == std::string::npos);
                expect(source.find(".storage<") == std::string::npos);
                expect(source.find("entities_->registry()") ==
                       std::string::npos);
                expect(source.find("component::players") == std::string::npos);
            }
            const auto world_source{read_source("src/sim/world.cpp")};
            expect(world_source.find("players().first()") == std::string::npos);
            // Structural listeners only maintain the query cache; gameplay
            // events go through core::events.
            const auto store_source{read_source("src/sim/entity_store.cpp")};
            expect(store_source.find("on_construct") != std::string::npos);
            expect(store_source.find("on_structural_change") !=
                   std::string::npos);
            expect(store_source.find("tick_player") == std::string::npos);
        };

    "query-layer accessors replace direct registry and player-table reads"_test =
        [] {
            static_assert(std::tuple_size_v<detail::component::tuple> == 14U);
            detail::entity_store store{};
            expect(store.total_count() == 0U);
            expect(!store.primary_player_position().has_value());
            expect(!store.column_origin_of(1).has_value());

            const auto first{store.create_player(
                sim::player_table::registration{.connection = 1,
                                                .name = "Alice",
                                                .world = "overworld",
                                                .x = 11.0,
                                                .y = 64.0,
                                                .z = 22.0})};
            const auto second{store.create_player(
                sim::player_table::registration{.connection = 2,
                                                .name = "Bob",
                                                .world = "overworld",
                                                .x = 33.0,
                                                .y = 64.0,
                                                .z = 44.0})};
            expect(first.has_value() && second.has_value());
            if (!first || !second) {
                return;
            }
            // No synthetic entity carries the adapter any more.
            expect(store.total_count() == 2U);
            expect(store.player_count() == 2U);
            expect(store.size() == 0U);
            expect(store.select<detail::component::identity>() ==
                   std::vector<sim::entity_id>{*first, *second});

            // The reference player is the lowest logical id, never an adapter
            // map or creation-order artifact.
            const auto reference{store.primary_player_position()};
            expect(reference.has_value());
            if (reference) {
                expect(reference->first == 11.0);
                expect(reference->second == 22.0);
            }
            expect(store.destroy(*first));
            const auto after_removal{store.primary_player_position()};
            expect(after_removal.has_value());
            if (after_removal) {
                expect(after_removal->first == 33.0);
                expect(after_removal->second == 44.0);
            }

            static_cast<void>(
                store.create(9, "minecraft:cow", 0.0, 10.0, 0.0, 0.0F, 0.0F,
                             true, world_ns::chunk_pos{.x = 3, .z = -4}));
            static_cast<void>(store.create(5, "minecraft:pig", 0.0, 10.0, 0.0,
                                           0.0F, 0.0F, false));
            expect(store.select<detail::component::column_origin>() ==
                   std::vector<sim::entity_id>{9});
            expect(store.select<detail::component::point_physics,
                                detail::component::transform>() ==
                   std::vector<sim::entity_id>{5});
            expect(store.select<sim::entity_presentation>() ==
                   std::vector<sim::entity_id>{5});
            const auto origin{store.column_origin_of(9)};
            expect(origin.has_value());
            if (origin) {
                expect(origin->x == 3 && origin->z == -4);
            }
            expect(!store.column_origin_of(5).has_value());
            expect(!store.column_origin_of(*second).has_value());
            expect(store.destroy(9));
            expect(!store.column_origin_of(9).has_value());
            expect(store.select<detail::component::column_origin>().empty());
        };

    "player adapters stay equivalent across spawn, despawn, movement and column adoption"_test =
        [] {
            const refrain::test_support::scratch_directory scratch;
            const auto root{scratch.path() / "world"};
            auto level{open_empty_world(root)};
            expect(level.has_value());
            if (!level) {
                return;
            }
            const auto alice{level->add_player(sim::player_table::registration{
                .connection = 1,
                .name = "Alice",
                .world = "overworld",
                .x = 0.5,
                .y = 64.0,
                .z = 0.5,
                .game_mode = sim::game_mode_survival,
                .inventory_slots = 36,
            })};
            expect(alice.has_value());
            if (!alice) {
                return;
            }
            auto *record{level->player(*alice)};
            expect(record != nullptr);
            if (record == nullptr) {
                return;
            }

            // Adopt a column carrying two generated entities while a player
            // and a spawned point entity already exist.
            const auto pig{
                level->spawn_entity("minecraft:pig", 2.5, 20.0, 2.5)};
            expect(pig.has_value());
            auto adopted{level->insert_chunk(
                {0, 0},
                make_column(
                    {make_entity_record("minecraft:shulker", 4.5),
                     make_entity_record("minecraft:item_frame", 5.5)}))};
            expect(adopted.has_value());
            if (!adopted) {
                return;
            }
            expect(level->entity_store().total_count() == 4U);
            expect(level->entity_store().player_count() == 1U);
            expect(level->entities().size() == 3U);
            expect(level->chunk_entities({0, 0}).size() == 2U);
            const auto column_ids{(*adopted)->entity_ids};
            expect(column_ids.size() == 2U);
            expect(level->entity_store().select<detail::component::pinned>() ==
                   column_ids);

            // Adapter mutations flow into the components and into the hash.
            record->input = sim::player_input::forward;
            expect(level->add_item(*record, "minecraft:stone", 3).has_value());
            const auto before{data::to_hex(level->state_hash())};
            for (int step{0}; step < 5; ++step) {
                level->tick();
            }
            expect(data::to_hex(level->state_hash()) != before);
            expect(record->age == 5);
            expect(level->entity_store()
                       .registry()
                       .get<detail::component::survival>(
                           level->entity_store().find(*alice))
                       .age == 5);

            // A palette rebuild reloads the column with the same logical ids;
            // the player projection pointer stays valid across the reload.
            const auto before_reload{data::to_hex(level->state_hash())};
            const auto reloaded{level->rebuild_palette_in_place(1, 1)};
            expect(reloaded.has_value());
            if (reloaded) {
                expect(level->chunk_entities({0, 0}).size() == 2U);
                expect(level->entity_store().total_count() == 4U);
                expect(level->player(*alice) == record);
                expect(record->age == 5);
                expect(data::to_hex(level->state_hash()) == before_reload);
            }

            // Unloading removes the column's entities; loading it again
            // re-adopts them into the same component storage.
            expect(static_cast<bool>(level->unload_chunk({0, 0})));
            expect(level->entity_store().total_count() == 2U);
            expect(level->chunk_entities({0, 0}).empty());
            expect(level->player(*alice) == record);
            expect(level->ensure_chunk({0, 0}).has_value());
            expect(level->chunk_entities({0, 0}).size() == 2U);
            expect(level->entity_store().total_count() == 4U);

            // Removing and re-registering the same connection keeps the
            // component index and the adapter in step.
            expect(level->remove_player(1));
            expect(level->player(*alice) == nullptr);
            expect(level->entity_store().player_count() == 0U);
            const auto again{level->add_player(
                sim::player_table::registration{.connection = 1,
                                                .name = "Alice Again",
                                                .world = "overworld",
                                                .y = 64.0})};
            expect(again.has_value() && *again > *alice);
            expect(level->player(*again) != nullptr);
            expect(level->players().find_by_connection(1) != nullptr);
            expect(level->players().find_by_connection(1)->name ==
                   "Alice Again");
            expect(level->remove_entity(*pig));
            expect(level->entity_store().has<detail::component::transform>(
                       *pig) == false);
        };

    "two runs with the same fixed inputs and different despawn history hash alike"_test =
        [] {
            const refrain::test_support::scratch_directory scratch;
            auto first{open_empty_world(scratch.path() / "first")};
            auto second{open_empty_world(scratch.path() / "second")};
            expect(first.has_value() && second.has_value());
            if (!first || !second) {
                return;
            }
            // The first run churns through two temporary point entities before
            // reaching the final set; the second spawns only the final set.
            // Logical ids are monotonic, so drive both runs through the same
            // allocation sequence with different component histories.
            const auto tmp_first{
                first->spawn_entity("minecraft:pig", 1.0, 30.0, 1.0)};
            const auto tmp_second{
                second->spawn_entity("minecraft:cow", 9.0, 30.0, 9.0)};
            expect(tmp_first.has_value() && tmp_second.has_value());
            expect(first->remove_entity(*tmp_first));
            expect(second->remove_entity(*tmp_second));
            for (auto *level : {&*first, &*second}) {
                expect(level
                           ->add_player(sim::player_table::registration{
                               .connection = 1,
                               .name = "Alice",
                               .world = "overworld",
                               .x = 0.5,
                               .y = 16.0,
                               .z = 0.5})
                           .has_value());
                expect(level->spawn_entity("minecraft:pig", 0.5, 20.0, 0.5)
                           .has_value());
                for (int step{0}; step < 10; ++step) {
                    level->tick();
                }
            }
            expect(data::to_hex(first->state_hash()) ==
                   data::to_hex(second->state_hash()));
        };

    "allocating sim boundaries do not claim noexcept"_test = [] {
        static_assert(!noexcept(std::declval<sim::world &>().tick()));
        static_assert(!noexcept(std::declval<sim::world &>().tick_entities()));
        static_assert(!noexcept(sim::player_table{}));
        static_assert(!noexcept(std::declval<sim::player_table &>().find(1)));
        static_assert(!noexcept(
            std::declval<sim::player_table &>().find_by_connection(1)));
        static_assert(!noexcept(
            std::declval<const sim::player_table &>().find_by_name("Alice")));
        static_assert(!noexcept(std::declval<sim::player_table &>().first()));
        static_assert(
            !noexcept(std::declval<const sim::player_table &>().nth(0)));
        expect(true);
    };

    "duplicate logical ids and structural writes during queries are rejected"_test =
        [] {
            detail::entity_store store{};
            static_cast<void>(store.create(1, "minecraft:pig", 0.0, 1.0, 0.0,
                                           0.0F, 0.0F, false));
            expect(store.create(1, "minecraft:cow", 0.0, 2.0, 0.0, 0.0F, 0.0F,
                                false) == entt::null);
            expect(store.total_count() == 1U);
            expect(store.select<detail::component::identity>() ==
                   std::vector<sim::entity_id>{1});
            static_cast<void>(store.create(3, "minecraft:cow", 0.0, 3.0, 0.0,
                                           0.0F, 0.0F, false));

            // A visitor that structurally mutates the registry stops the walk
            // instead of iterating an invalidated cache vector.
            std::size_t visited{0};
            store.for_each<detail::component::identity>(
                [&](sim::entity_id id, const detail::component::identity &) {
                    ++visited;
                    if (id == 1) {
                        expect(store.destroy(3));
                    }
                });
            expect(visited == 1U);
            expect(store.select<detail::component::identity>() ==
                   std::vector<sim::entity_id>{1});
        };

    "lookups synchronise only the requested player and preserve other inventories"_test =
        [] {
            const refrain::test_support::scratch_directory scratch;
            auto level{open_empty_world(scratch.path() / "world")};
            expect(level.has_value());
            if (!level) {
                return;
            }
            const auto alice{level->add_player(
                sim::player_table::registration{.connection = 1,
                                                .name = "Alice",
                                                .world = "overworld",
                                                .inventory_slots = 36})};
            const auto bob{level->add_player(
                sim::player_table::registration{.connection = 2,
                                                .name = "Bob",
                                                .world = "overworld",
                                                .inventory_slots = 36})};
            expect(alice.has_value() && bob.has_value());
            if (!alice || !bob) {
                return;
            }
            auto *first{level->players().find_by_connection(1)};
            auto *second{level->players().find_by_connection(2)};
            expect(first != nullptr && second != nullptr);
            if (first == nullptr || second == nullptr) {
                return;
            }
            first->inventory[0] = {.item = "minecraft:stone", .count = 7};
            // Looking up Bob must not copy Alice's inventory or alter it.
            expect(level->players().find_by_connection(2) == second);
            expect(second->inventory[0].count == 0);
            expect(level->players().find_by_connection(1) == first);
            expect(first->inventory[0].item == "minecraft:stone");
            expect(level->entity_store()
                       .registry()
                       .get<detail::component::inventory>(
                           level->entity_store().find(*alice))
                       .slots[0]
                       .count == 7U);
            expect(level->entity_store()
                       .registry()
                       .get<detail::component::inventory>(
                           level->entity_store().find(*bob))
                       .slots[0]
                       .count == 0U);
            level->tick();
            expect(level->player(*alice) == first);
            expect(first->inventory[0].count == 7U);
            expect(second->inventory[0].count == 0U);
        };

    "const accessors observe ticked state without any mutable lookup"_test =
        [] {
            const refrain::test_support::scratch_directory scratch;
            auto level{open_empty_world(scratch.path() / "world")};
            expect(level.has_value());
            if (!level) {
                return;
            }
            const auto id{level->add_player(
                sim::player_table::registration{.connection = 1,
                                                .name = "Alice",
                                                .world = "overworld",
                                                .x = 0.5,
                                                .y = 30.0,
                                                .z = 0.5,
                                                .inventory_slots = 36})};
            expect(id.has_value());
            if (!id) {
                return;
            }
            // No mutable find() is called before the ticks.
            for (int step{0}; step < 3; ++step) {
                level->tick();
            }
            const auto &const_table{
                static_cast<const sim::player_table &>(level->players())};
            const auto *nth{const_table.nth(0)};
            const auto *first{const_table.first()};
            const auto *by_name{const_table.find_by_name("Alice")};
            expect(nth != nullptr && first != nullptr && by_name != nullptr);
            if (nth == nullptr || first == nullptr || by_name == nullptr) {
                return;
            }
            expect(nth->y < 30.0);
            expect(nth->age == 3);
            expect(first->y == nth->y && first->age == 3);
            expect(by_name->y == nth->y && by_name->age == 3);
            const auto &records{const_table.records()};
            expect(records.size() == 1U);
            expect(records.at(*id).y == nth->y);
            expect(records.at(*id).age == 3);

            // Adapter writes through a mutable lookup also reach const
            // projections that were never handed out mutably.
            auto *mutable_record{level->player(*id)};
            expect(mutable_record != nullptr);
            if (mutable_record != nullptr) {
                expect(level->add_item(*mutable_record, "minecraft:stone", 3)
                           .has_value());
                expect(const_table.nth(0)->inventory[0].count == 3U);
                expect(const_table.records().at(*id).inventory[0].count == 3U);
            }
        };

    "nested queries keep their own iteration order"_test = [] {
        detail::entity_store store{};
        static_cast<void>(
            store.create(1, "minecraft:pig", 0.0, 0.0, 0.0, 0.0F, 0.0F, false));
        static_cast<void>(
            store.create(2, "minecraft:cow", 0.0, 0.0, 0.0, 0.0F, 0.0F, false));
        std::size_t visits{0};
        std::vector<sim::entity_id> outer{};
        store.for_each<detail::component::runtime_entity,
                       detail::component::identity>(
            [&](sim::entity_id id, const detail::component::identity &) {
                outer.push_back(id);
                store.for_each<detail::component::runtime_entity,
                               detail::component::identity>(
                    [&](sim::entity_id, const detail::component::identity &) {
                        ++visits;
                    });
            });
        expect(outer == std::vector<sim::entity_id>{1, 2});
        expect(visits == 4U);
    };

    "only free entities accept presentation updates"_test = [] {
        const refrain::test_support::scratch_directory scratch;
        auto level{open_empty_world(scratch.path() / "world")};
        expect(level.has_value());
        if (!level) {
            return;
        }
        const auto free{level->spawn_entity("minecraft:pig", 0.5, 20.0, 0.5)};
        expect(free.has_value());
        if (!free) {
            return;
        }
        const auto before{data::to_hex(level->state_hash())};
        const sim::entity_presentation hidden{
            .invisible = true, .glowing = true, .silent = true};
        expect(level->set_entity_presentation(*free, hidden));
        const auto projected{level->entity(*free)};
        expect(projected.has_value());
        if (projected) {
            expect(projected->presentation == hidden);
        }
        expect(data::to_hex(level->state_hash()) == before);
        expect(!level->set_entity_presentation(*free + 100U, hidden));

        const auto player{level->add_player(sim::player_table::registration{
            .connection = 7,
            .client_driven = true,
            .name = "Alice",
            .world = "overworld",
            .x = 1.0,
            .y = 64.0,
            .z = 2.0,
        })};
        expect(player.has_value());
        if (player) {
            expect(!level->set_entity_presentation(*player, hidden));
        }

        auto adopted{level->insert_chunk(
            {0, 0},
            make_column({make_entity_record("minecraft:shulker", 4.5)}))};
        expect(adopted.has_value());
        if (adopted && *adopted != nullptr && !(*adopted)->entity_ids.empty()) {
            const auto column_id{(*adopted)->entity_ids.front()};
            expect(!level->set_entity_presentation(column_id, hidden));
        }
    };
};
