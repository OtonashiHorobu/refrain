// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/protocol/current.hpp>
#include <refrain/server/entity_broadcaster.hpp>
#include <refrain/server/entity_metadata_projection.hpp>
#include <refrain/server/entity_metadata_sync.hpp>
#include <refrain/server/entity_type_table.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/create.hpp>

#include <boost/ut.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "support/fake_play_gateway.hpp"
#include "support/scratch_directory.hpp"
#include "support/test_entity_types.hpp"

using namespace boost::ut;
using namespace refrain::server;

namespace {

namespace net = refrain::net;
namespace session = refrain::session;
namespace sim = refrain::sim;
namespace support = refrain::test_support;
namespace play_cb = refrain::protocol::current::play::clientbound;

[[nodiscard]] auto pig(std::uint64_t id, double x = 0.0) -> sim::entity_state {
    sim::entity_state state{};
    state.id = id;
    state.type = "minecraft:pig";
    state.x = x;
    state.y = 64.0;
    state.z = 0.0;
    state.yaw = 90.0F;
    return state;
}

[[nodiscard]] auto cow(std::uint64_t id, double x = 0.0) -> sim::entity_state {
    sim::entity_state state{};
    state.id = id;
    state.type = "minecraft:cow";
    state.x = x;
    state.y = 64.0;
    state.z = 0.0;
    return state;
}

void join(session::play_session &players, std::uint64_t connection,
          const std::string &world = "") {
    const auto added{players.add_player(connection, net::uuid{}, "viewer",
                                        world, 0.0, 64.0, 0.0, 1)};
    expect(added.has_value());
}

[[nodiscard]] auto read_id(net::reader &in) -> std::optional<std::uint32_t> {
    const auto value{in.read_varint()};
    if (!value) {
        return std::nullopt;
    }
    return *value;
}

[[nodiscard]] auto decode_add(std::span<const std::byte> body,
                              play_cb::add_entity &out) -> bool {
    net::reader in{body};
    const auto id{read_id(in)};
    if (!id || *id != play_cb::add_entity::packet_id ||
        !play_cb::decode_add_entity(in, out)) {
        return false;
    }
    return in.empty();
}

[[nodiscard]] auto decode_remove(std::span<const std::byte> body,
                                 play_cb::remove_entities &out) -> bool {
    net::reader in{body};
    const auto id{read_id(in)};
    if (!id || *id != play_cb::remove_entities::packet_id ||
        !play_cb::decode_remove_entities(in, out)) {
        return false;
    }
    return in.empty();
}

[[nodiscard]] auto decode_metadata(std::span<const std::byte> body,
                                   play_cb::set_entity_data &out) -> bool {
    net::reader in{body};
    const auto id{read_id(in)};
    if (!id || *id != play_cb::set_entity_data::packet_id ||
        !play_cb::decode_set_entity_data(in, out)) {
        return false;
    }
    return in.empty();
}

[[nodiscard]] auto bodies_for(const support::fake_play_gateway &gateway,
                              std::uint64_t connection)
    -> std::vector<std::vector<std::byte>> {
    std::vector<std::vector<std::byte>> result;
    for (const auto &entry : gateway.sent) {
        if (entry.connection == connection) {
            result.push_back(entry.body);
        }
    }
    return result;
}

} // namespace

suite<"server/entity-metadata-projection"> entity_metadata_projection_tests =
    [] {
        "registry table resolves vanilla and contributed entity type ids"_test =
            [] {
                const support::synthetic_entity_types fixture{
                    {"example:construct", 300U}};
                expect(fixture.table.has_value());
                if (!fixture.table) {
                    return;
                }
                const auto &types{*fixture.table};
                expect(types.size() == 6U);
                expect(types.find("minecraft:player") == 159U);
                expect(types.find("minecraft:pig") == 101U);
                expect(types.find("example:construct") == 300U);
                expect(types.find("example:missing") == std::nullopt);
                expect(types.name(100U) == std::string_view{"minecraft:cow"});
                expect(types.name(300U) ==
                       std::string_view{"example:construct"});
                expect(types.name(999U) == std::nullopt);
                expect(
                    entity_type_id(fixture.tables ? &*fixture.tables : nullptr,
                                   "minecraft:pig") == 101U);
                expect(entity_type_id(nullptr, "minecraft:pig") ==
                       std::nullopt);
            };

        "registry table rejects duplicate ids, duplicate names and malformed "
        "contributions"_test = [] {
            const support::synthetic_entity_types fixture{};
            const std::array duplicate_id{
                entity_type_contribution{"example:other", 159U}};
            const auto by_id{
                entity_type_table::build(*fixture.tables, duplicate_id)};
            expect(!by_id.has_value());
            expect(by_id.error().code == refrain::error_code::invalid_argument);

            const std::array duplicate_name{
                entity_type_contribution{"minecraft:pig", 400U}};
            const auto by_name{
                entity_type_table::build(*fixture.tables, duplicate_name)};
            expect(!by_name.has_value());
            expect(by_name.error().code ==
                   refrain::error_code::invalid_argument);

            const std::array malformed{
                entity_type_contribution{"Bad Name", 401U}};
            const auto invalid_name{
                entity_type_table::build(*fixture.tables, malformed)};
            expect(!invalid_name.has_value());
            expect(invalid_name.error().code ==
                   refrain::error_code::invalid_argument);

            const std::array too_large{entity_type_contribution{
                "example:large", static_cast<std::uint32_t>(
                                     std::numeric_limits<std::int32_t>::max()) +
                                     1U}};
            const auto out_of_range{
                entity_type_table::build(*fixture.tables, too_large)};
            expect(!out_of_range.has_value());
            expect(out_of_range.error().code ==
                   refrain::error_code::invalid_argument);

            const support::synthetic_entity_types without_player{
                {}, 159U, false};
            expect(without_player.tables.has_value());
            if (without_player.tables) {
                const auto missing_player{
                    entity_type_table::build(*without_player.tables)};
                expect(!missing_player.has_value());
                expect(missing_player.error().code ==
                       refrain::error_code::not_found);
            }
        };

        "a free entity projects presentation metadata and a stable uuid"_test =
            [] {
                const support::synthetic_entity_types fixture{
                    {"example:construct", 300U}};
                auto state{pig(7U, 12.0)};
                state.presentation.invisible = true;
                state.presentation.glowing = true;
                state.presentation.silent = true;
                state.pitch = 15.0F;
                const auto projected{
                    project_entity_metadata(state, *fixture.table)};
                expect(projected.has_value());
                if (!projected) {
                    return;
                }
                expect(projected->entity_id == 7U);
                expect(projected->type == "minecraft:pig");
                expect(projected->type_id == 101U);
                expect(projected->x == 12.0);
                expect(projected->yaw == 90.0F);
                expect(projected->pitch == 15.0F);
                expect(projected->uuid == entity_presentation_uuid(101U, 7U));
                expect(projected->uuid.bytes[6] >> 4U == 0x4U);
                expect(projected->uuid.bytes[8] >> 6U == 0x2U);
                expect(projected->uuid != entity_presentation_uuid(101U, 8U));
                expect(projected->uuid != entity_presentation_uuid(100U, 7U));

                const auto &values{projected->metadata.values};
                expect(values.size() == 2U);
                if (values.size() == 2U) {
                    expect(values[0].index == 0U);
                    expect(values[0].serializer == 0U);
                    expect(values[0].integer == 96);
                    expect(values[1].index == 4U);
                    expect(values[1].serializer == 8U);
                    expect(values[1].flag);
                }

                const auto second{
                    project_entity_metadata(state, *fixture.table)};
                expect(second.has_value());
                if (second) {
                    expect(*projected == *second);
                }
            };

        "a projected non-player entity uses its contributed type id"_test = [] {
            const support::synthetic_entity_types fixture{
                {"example:construct", 300U}};
            sim::entity_state state{};
            state.id = 11U;
            state.type = "example:construct";
            const auto projected{
                project_entity_metadata(state, *fixture.table)};
            expect(projected.has_value());
            if (projected) {
                expect(projected->type_id == 300U);
                expect(projected->uuid == entity_presentation_uuid(300U, 11U));
            }
        };

        "invalid entity states fail projection with a classified error"_test =
            [] {
                const support::synthetic_entity_types fixture{};
                auto state{pig(1U)};
                state.type = "example:missing";
                const auto unknown{
                    project_entity_metadata(state, *fixture.table)};
                expect(!unknown.has_value());
                expect(unknown.error().code == refrain::error_code::not_found);

                state = pig(1U);
                state.type = "invalid type";
                const auto malformed{
                    project_entity_metadata(state, *fixture.table)};
                expect(!malformed.has_value());
                expect(malformed.error().code ==
                       refrain::error_code::invalid_argument);

                state = pig(1U);
                state.x = std::nan("");
                const auto non_finite{
                    project_entity_metadata(state, *fixture.table)};
                expect(!non_finite.has_value());
                expect(non_finite.error().code ==
                       refrain::error_code::invalid_argument);

                state = pig(1U);
                state.id = static_cast<std::uint64_t>(
                               std::numeric_limits<std::int32_t>::max()) +
                           1U;
                const auto large{
                    project_entity_metadata(state, *fixture.table)};
                expect(!large.has_value());
                expect(large.error().code ==
                       refrain::error_code::invalid_argument);
            };

        "metadata diff reports only changed entries in index order"_test = [] {
            sim::entity_presentation first{};
            const auto previous{project_presentation_metadata(first)};
            expect(changed_metadata(previous, previous).values.empty());

            first.invisible = true;
            first.silent = true;
            const auto current{project_presentation_metadata(first)};
            const auto changed{changed_metadata(previous, current)};
            expect(changed.values.size() == 2U);
            if (changed.values.size() == 2U) {
                expect(changed.values[0].index == 0U);
                expect(changed.values[0].integer == 32);
                expect(changed.values[1].index == 4U);
                expect(changed.values[1].flag);
            }

            sim::entity_presentation glow{};
            glow.invisible = true;
            glow.glowing = true;
            glow.silent = true;
            const auto flags_only{
                changed_metadata(current, project_presentation_metadata(glow))};
            expect(flags_only.values.size() == 1U);
            if (!flags_only.values.empty()) {
                expect(flags_only.values[0].index == 0U);
                expect(flags_only.values[0].integer == 96);
            }
        };
    };

suite<"server/entity-metadata-sync"> entity_metadata_sync_tests = [] {
    "a viewer receives spawn and full metadata in ascending entity id "
    "order"_test = [] {
        const support::synthetic_entity_types fixture{
            {"example:construct", 300U}};
        sim::player_table table{};
        session::play_session players{table};
        join(players, 1U);
        support::fake_play_gateway gateway{};
        entity_metadata_sync sync{gateway, *fixture.table, 16};

        auto pinned{pig(2U)};
        pinned.pinned = true;
        auto player_typed{cow(4U)};
        player_typed.type = "minecraft:player";
        std::vector<sim::entity_state> states{pig(3U, 10.0), pinned,
                                              player_typed, cow(1U)};
        states[0].presentation.silent = true;
        const auto result{sync.tick(players, states, "")};
        expect(result.has_value());
        if (!result) {
            return;
        }
        const auto bodies{bodies_for(gateway, 1U)};
        expect(bodies.size() == 4U);
        if (bodies.size() != 4U) {
            return;
        }
        std::vector<std::uint32_t> ids;
        for (std::size_t index{0}; index < bodies.size(); index += 2U) {
            play_cb::add_entity add{};
            expect(decode_add(bodies[index], add));
            ids.push_back(static_cast<std::uint32_t>(add.id));
            expect(add.type_ == (add.id == 1 ? 100U : 101U));
            expect(add.uuid ==
                   entity_presentation_uuid(
                       add.type_, static_cast<std::uint64_t>(add.id)));
            expect(add.y == 64.0);
            play_cb::set_entity_data metadata{};
            expect(decode_metadata(bodies[index + 1U], metadata));
            expect(metadata.entity_id == ids.back());
            expect(metadata.values.values.size() == 2U);
        }
        expect(ids == std::vector<std::uint32_t>{1U, 3U});
        play_cb::add_entity pig_add{};
        expect(decode_add(bodies[2], pig_add));
        expect(pig_add.x == 10.0);
        expect(pig_add.data == 0);
        play_cb::set_entity_data pig_metadata{};
        expect(decode_metadata(bodies[3], pig_metadata));
        if (pig_metadata.values.values.size() == 2U) {
            expect(pig_metadata.values.values[0].index == 0U);
            expect(pig_metadata.values.values[0].integer == 0);
            expect(pig_metadata.values.values[1].index == 4U);
            expect(pig_metadata.values.values[1].flag);
        }

        gateway.sent.clear();
        const auto idle{sync.tick(players, states, "")};
        expect(idle.has_value());
        expect(gateway.sent.empty());
    };

    "a metadata update sends only changed entries and removal precedes new "
    "spawns"_test = [] {
        const support::synthetic_entity_types fixture{
            {"example:construct", 300U}};
        sim::player_table table{};
        session::play_session players{table};
        join(players, 1U);
        support::fake_play_gateway gateway{};
        entity_metadata_sync sync{gateway, *fixture.table, 16};

        std::vector<sim::entity_state> states{cow(1U), pig(3U, 5.0)};
        expect(sync.tick(players, states, "").has_value());
        gateway.sent.clear();

        states[1].presentation.invisible = true;
        states[1].presentation.glowing = true;
        states[1].presentation.silent = true;
        expect(sync.tick(players, states, "").has_value());
        auto bodies{bodies_for(gateway, 1U)};
        expect(bodies.size() == 1U);
        if (bodies.size() == 1U) {
            play_cb::set_entity_data changed{};
            expect(decode_metadata(bodies[0], changed));
            expect(changed.entity_id == 3U);
            expect(changed.values.values.size() == 2U);
            if (changed.values.values.size() == 2U) {
                expect(changed.values.values[0].index == 0U);
                expect(changed.values.values[0].integer == 96);
                expect(changed.values.values[1].index == 4U);
                expect(changed.values.values[1].flag);
            }
        }

        gateway.sent.clear();
        sim::entity_state construct{};
        construct.id = 4U;
        construct.type = "example:construct";
        construct.y = 64.0;
        sim::entity_state shulker = pig(2U);
        shulker.type = "minecraft:shulker";
        std::vector<sim::entity_state> next{cow(1U), shulker, construct};
        expect(sync.tick(players, next, "").has_value());
        bodies = bodies_for(gateway, 1U);
        expect(bodies.size() == 5U);
        if (bodies.size() != 5U) {
            return;
        }
        play_cb::remove_entities removed{};
        expect(decode_remove(bodies[0], removed));
        expect(removed.entity_ids == std::vector<std::uint32_t>{3U});

        play_cb::add_entity shulker_add{};
        expect(decode_add(bodies[1], shulker_add));
        expect(shulker_add.id == 2);
        expect(shulker_add.type_ == 115U);
        play_cb::set_entity_data shulker_metadata{};
        expect(decode_metadata(bodies[2], shulker_metadata));
        expect(shulker_metadata.entity_id == 2U);

        play_cb::add_entity construct_add{};
        expect(decode_add(bodies[3], construct_add));
        expect(construct_add.id == 4);
        expect(construct_add.type_ == 300U);
        play_cb::set_entity_data construct_metadata{};
        expect(decode_metadata(bodies[4], construct_metadata));
        expect(construct_metadata.entity_id == 4U);
    };

    "a late joiner gets full synchronization without resending to existing "
    "viewers"_test = [] {
        const support::synthetic_entity_types fixture{};
        sim::player_table table{};
        session::play_session players{table};
        join(players, 1U);
        support::fake_play_gateway gateway{};
        entity_metadata_sync sync{gateway, *fixture.table, 16};
        std::vector<sim::entity_state> states{pig(3U)};
        expect(sync.tick(players, states, "").has_value());
        gateway.sent.clear();

        join(players, 2U);
        expect(sync.tick(players, states, "").has_value());
        expect(bodies_for(gateway, 1U).empty());
        const auto late{bodies_for(gateway, 2U)};
        expect(late.size() == 2U);
        if (late.size() == 2U) {
            play_cb::add_entity add{};
            expect(decode_add(late[0], add));
            expect(add.id == 3);
            expect(add.type_ == 101U);
            play_cb::set_entity_data metadata{};
            expect(decode_metadata(late[1], metadata));
            expect(metadata.entity_id == 3U);
            expect(metadata.values.values.size() == 2U);
        }

        gateway.sent.clear();
        sync.left(2U);
        expect(sync.tick(players, states, "").has_value());
        const auto rejoined{bodies_for(gateway, 2U)};
        expect(rejoined.size() == 2U);
    };

    "a viewer leaving drops tracked entities and does not delay removal"_test =
        [] {
            const support::synthetic_entity_types fixture{};
            sim::player_table table{};
            session::play_session players{table};
            join(players, 1U);
            join(players, 2U);
            support::fake_play_gateway gateway{};
            entity_metadata_sync sync{gateway, *fixture.table, 16};
            std::vector<sim::entity_state> states{pig(3U)};
            expect(sync.tick(players, states, "").has_value());
            gateway.sent.clear();

            expect(players.remove_player(2U));
            expect(sync.tick(players, std::span<const sim::entity_state>{}, "")
                       .has_value());
            const auto remaining{bodies_for(gateway, 1U)};
            expect(remaining.size() == 1U);
            if (remaining.size() == 1U) {
                play_cb::remove_entities removed{};
                expect(decode_remove(remaining[0], removed));
                expect(removed.entity_ids == std::vector<std::uint32_t>{3U});
            }
            expect(bodies_for(gateway, 2U).empty());
            gateway.sent.clear();
            join(players, 2U);
            expect(sync.tick(players, std::span<const sim::entity_state>{}, "")
                       .has_value());
            expect(bodies_for(gateway, 2U).empty());
        };

    "an unprojectable or duplicate entity aborts the tick before any packet "
    "is sent"_test = [] {
        const support::synthetic_entity_types fixture{};
        sim::player_table table{};
        session::play_session players{table};
        join(players, 1U);
        support::fake_play_gateway gateway{};
        entity_metadata_sync sync{gateway, *fixture.table, 16};
        auto unknown{pig(9U)};
        unknown.type = "example:missing";
        std::vector<sim::entity_state> states{cow(1U), unknown};
        const auto failed{sync.tick(players, states, "")};
        expect(!failed.has_value());
        expect(failed.error().code == refrain::error_code::not_found);
        expect(gateway.sent.empty());

        std::vector<sim::entity_state> duplicates{cow(1U), cow(1U)};
        const auto duplicate{sync.tick(players, duplicates, "")};
        expect(!duplicate.has_value());
        expect(duplicate.error().code == refrain::error_code::invalid_argument);
        expect(gateway.sent.empty());

        auto invalid = cow(2U);
        invalid.y = std::numeric_limits<double>::infinity();
        std::vector<sim::entity_state> non_finite{cow(1U), invalid};
        const auto failed_finite{sync.tick(players, non_finite, "")};
        expect(!failed_finite.has_value());
        expect(failed_finite.error().code ==
               refrain::error_code::invalid_argument);
        expect(gateway.sent.empty());
    };

    "entities outside the tracking range are not synchronized"_test = [] {
        const support::synthetic_entity_types fixture{};
        sim::player_table table{};
        session::play_session players{table};
        join(players, 1U);
        support::fake_play_gateway gateway{};
        entity_metadata_sync sync{gateway, *fixture.table, 16};
        std::vector<sim::entity_state> states{pig(3U, 10000.0)};
        expect(sync.tick(players, states, "").has_value());
        expect(gateway.sent.empty());
    };

    "a simulated free entity spawns, updates and removes through the projection"_test =
        [] {
            const support::synthetic_entity_types fixture{
                {"example:construct", 300U}};
            expect(fixture.table.has_value());
            if (!fixture.table) {
                return;
            }
            const refrain::test_support::scratch_directory scratch;
            const auto root{(scratch.path() / "world").string()};
            expect(static_cast<bool>(
                refrain::world::create_world(root, 1, "entity-metadata")));
            auto opened{sim::world::open(root)};
            expect(opened.has_value());
            if (!opened) {
                return;
            }
            const auto spawned{
                opened->spawn_entity("example:construct", 4.0, 65.0, 0.0)};
            expect(spawned.has_value());
            if (!spawned) {
                return;
            }
            const auto id{static_cast<std::uint32_t>(*spawned)};
            const sim::entity_presentation hidden{
                .invisible = true, .glowing = true, .silent = true};
            expect(opened->set_entity_presentation(*spawned, hidden));

            sim::player_table table{};
            session::play_session players{table};
            join(players, 1U);
            support::fake_play_gateway gateway{};
            entity_metadata_sync sync{gateway, *fixture.table, 16};
            const auto snapshot{[&opened] {
                std::vector<sim::entity_state> states;
                const auto entities{opened->entities()};
                states.reserve(entities.size());
                entities.each([&states](const sim::entity_state &state) {
                    states.push_back(state);
                });
                return states;
            }};
            auto states{snapshot()};
            expect(states.size() == 1U);
            expect(sync.tick(players, states, "").has_value());
            const auto spawn_bodies{bodies_for(gateway, 1U)};
            expect(spawn_bodies.size() == 2U);
            if (spawn_bodies.size() != 2U) {
                return;
            }
            play_cb::add_entity add{};
            expect(decode_add(spawn_bodies[0], add));
            expect(add.id == static_cast<std::int32_t>(id));
            expect(add.type_ == 300U);
            expect(add.x == 4.0);
            play_cb::set_entity_data full{};
            expect(decode_metadata(spawn_bodies[1], full));
            expect(full.entity_id == id);
            expect(full.values.values.size() == 2U);
            if (full.values.values.size() == 2U) {
                expect(full.values.values[0].index == 0U);
                expect(full.values.values[0].integer == 96);
                expect(full.values.values[1].index == 4U);
                expect(full.values.values[1].flag);
            }

            gateway.sent.clear();
            expect(opened->set_entity_presentation(
                *spawned, sim::entity_presentation{.silent = true}));
            states = snapshot();
            expect(sync.tick(players, states, "").has_value());
            const auto update_bodies{bodies_for(gateway, 1U)};
            expect(update_bodies.size() == 1U);
            if (update_bodies.size() == 1U) {
                play_cb::set_entity_data changed{};
                expect(decode_metadata(update_bodies[0], changed));
                expect(changed.entity_id == id);
                expect(changed.values.values.size() == 1U);
                if (changed.values.values.size() == 1U) {
                    expect(changed.values.values[0].index == 0U);
                    expect(changed.values.values[0].integer == 0);
                }
            }

            gateway.sent.clear();
            expect(opened->remove_entity(*spawned));
            expect(sync.tick(players, std::span<const sim::entity_state>{}, "")
                       .has_value());
            const auto removal_bodies{bodies_for(gateway, 1U)};
            expect(removal_bodies.size() == 1U);
            if (removal_bodies.size() == 1U) {
                play_cb::remove_entities removed{};
                expect(decode_remove(removal_bodies[0], removed));
                expect(removed.entity_ids == std::vector<std::uint32_t>{id});
            }
        };

    "respawn resets a viewer's tracked set and resends full spawns"_test = [] {
        const support::synthetic_entity_types fixture{};
        sim::player_table table{};
        session::play_session players{table};
        join(players, 1U);
        join(players, 2U);
        support::fake_play_gateway gateway{};
        entity_metadata_sync sync{gateway, *fixture.table, 16};
        std::vector<sim::entity_state> states{pig(3U)};
        expect(sync.tick(players, states, "").has_value());
        expect(bodies_for(gateway, 1U).size() == 2U);
        expect(bodies_for(gateway, 2U).size() == 2U);
        gateway.sent.clear();

        sync.respawned(1U);
        expect(sync.tick(players, states, "").has_value());
        const auto respawned{bodies_for(gateway, 1U)};
        expect(respawned.size() == 2U);
        if (respawned.size() == 2U) {
            play_cb::add_entity add{};
            expect(decode_add(respawned[0], add));
            expect(add.id == 3);
            play_cb::set_entity_data metadata{};
            expect(decode_metadata(respawned[1], metadata));
            expect(metadata.entity_id == 3U);
            expect(metadata.values.values.size() == 2U);
        }
        expect(bodies_for(gateway, 2U).empty());
        gateway.sent.clear();
        expect(sync.tick(players, states, "").has_value());
        expect(bodies_for(gateway, 1U).empty());
        expect(bodies_for(gateway, 2U).empty());

        gateway.sent.clear();
        expect(sync.tick(players, std::span<const sim::entity_state>{}, "")
                   .has_value());
        for (const auto connection : {1U, 2U}) {
            const auto removed{bodies_for(gateway, connection)};
            expect(removed.size() == 1U);
            if (removed.size() == 1U) {
                play_cb::remove_entities value{};
                expect(decode_remove(removed[0], value));
                expect(value.entity_ids == std::vector<std::uint32_t>{3U});
            }
        }
    };

    "visibility pair budget bounds metadata sweep work per tick"_test = [] {
        const support::synthetic_entity_types fixture{};
        sim::player_table table{};
        session::play_session players{table};
        join(players, 1U);
        support::fake_play_gateway gateway{};
        entity_broadcaster::budgets limits{};
        limits.max_visibility_pairs_per_tick = 1;
        entity_metadata_sync sync{gateway, *fixture.table, 16, limits};
        std::vector<sim::entity_state> states{cow(1U), cow(2U), cow(3U),
                                              cow(4U), cow(5U)};
        for (std::uint32_t expected{1}; expected <= 5U; ++expected) {
            gateway.sent.clear();
            expect(sync.tick(players, states, "").has_value());
            const auto bodies{bodies_for(gateway, 1U)};
            expect(bodies.size() == 2U);
            if (bodies.size() != 2U) {
                return;
            }
            play_cb::add_entity add{};
            expect(decode_add(bodies[0], add));
            expect(add.id == static_cast<std::int32_t>(expected));
        }
        gateway.sent.clear();
        expect(sync.tick(players, states, "").has_value());
        expect(bodies_for(gateway, 1U).empty());

        states.resize(4U);
        bool removed{false};
        for (int tick{0}; tick < 64 && !removed; ++tick) {
            gateway.sent.clear();
            expect(sync.tick(players, states, "").has_value());
            expect(gateway.sent.size() <= 2U);
            for (const auto &entry : gateway.sent) {
                play_cb::remove_entities removal{};
                if (decode_remove(entry.body, removal) &&
                    removal.entity_ids == std::vector<std::uint32_t>{5U}) {
                    removed = true;
                }
            }
        }
        expect(removed);
    };

    "spawn budget bounds metadata spawn packets per tick"_test = [] {
        const support::synthetic_entity_types fixture{};
        sim::player_table table{};
        session::play_session players{table};
        join(players, 1U);
        support::fake_play_gateway gateway{};
        entity_broadcaster::budgets limits{};
        limits.max_spawns_per_tick = 1;
        entity_metadata_sync sync{gateway, *fixture.table, 16, limits};
        std::vector<sim::entity_state> states{cow(1U), cow(2U), cow(3U)};
        for (std::uint32_t expected{1}; expected <= 3U; ++expected) {
            gateway.sent.clear();
            expect(sync.tick(players, states, "").has_value());
            const auto bodies{bodies_for(gateway, 1U)};
            expect(bodies.size() == 2U);
            if (bodies.size() != 2U) {
                return;
            }
            play_cb::add_entity add{};
            expect(decode_add(bodies[0], add));
            expect(add.id == static_cast<std::int32_t>(expected));
        }
        gateway.sent.clear();
        expect(sync.tick(players, states, "").has_value());
        expect(bodies_for(gateway, 1U).empty());
    };

    "info byte budget bounds metadata packets per tick"_test = [] {
        const support::synthetic_entity_types fixture{};
        sim::player_table table{};
        session::play_session players{table};
        join(players, 1U);
        support::fake_play_gateway gateway{};
        entity_broadcaster::budgets limits{};
        limits.max_info_bytes_per_tick = 1;
        entity_metadata_sync sync{gateway, *fixture.table, 16, limits};
        std::vector<sim::entity_state> states{cow(1U), cow(2U)};
        for (std::uint32_t expected{1}; expected <= 2U; ++expected) {
            gateway.sent.clear();
            expect(sync.tick(players, states, "").has_value());
            const auto bodies{bodies_for(gateway, 1U)};
            expect(bodies.size() == 2U);
            if (bodies.size() != 2U) {
                return;
            }
            play_cb::add_entity add{};
            expect(decode_add(bodies[0], add));
            expect(add.id == static_cast<std::int32_t>(expected));
        }
        gateway.sent.clear();
        expect(sync.tick(players, states, "").has_value());
        expect(bodies_for(gateway, 1U).empty());
    };

    "a bounded metadata tick rotates across viewers"_test = [] {
        const support::synthetic_entity_types fixture{};
        sim::player_table table{};
        session::play_session players{table};
        join(players, 1U);
        join(players, 2U);
        support::fake_play_gateway gateway{};
        entity_broadcaster::budgets limits{};
        limits.max_visibility_pairs_per_tick = 2;
        entity_metadata_sync sync{gateway, *fixture.table, 16, limits};
        std::vector<sim::entity_state> states{cow(1U), cow(2U)};
        expect(sync.tick(players, states, "").has_value());
        expect(bodies_for(gateway, 1U).size() == 4U);
        expect(bodies_for(gateway, 2U).empty());
        gateway.sent.clear();
        expect(sync.tick(players, states, "").has_value());
        expect(bodies_for(gateway, 1U).empty());
        expect(bodies_for(gateway, 2U).size() == 4U);
    };

    "dense metadata synchronization completes within per-tick budgets"_test =
        [] {
            const support::synthetic_entity_types fixture{};
            sim::player_table table{};
            session::play_session players{table};
            for (std::uint64_t connection{1}; connection <= 8U; ++connection) {
                join(players, connection);
            }
            support::fake_play_gateway gateway{};
            entity_broadcaster::budgets limits{};
            limits.max_visibility_pairs_per_tick = 128;
            limits.max_spawns_per_tick = 32;
            entity_metadata_sync sync{gateway, *fixture.table, 16, limits};
            std::vector<sim::entity_state> states;
            states.reserve(64U);
            for (std::uint64_t id{1}; id <= 64U; ++id) {
                states.push_back(cow(id));
            }
            std::size_t spawned{0};
            std::size_t ticks{0};
            while (spawned < 8U * 64U && ticks < 128U) {
                gateway.sent.clear();
                expect(sync.tick(players, states, "").has_value());
                ++ticks;
                std::size_t tick_spawns{0};
                for (const auto &entry : gateway.sent) {
                    net::reader in{entry.body};
                    const auto id{read_id(in)};
                    expect(id.has_value());
                    if (id && *id == play_cb::add_entity::packet_id) {
                        ++tick_spawns;
                    }
                }
                expect(tick_spawns <= limits.max_spawns_per_tick);
                expect(gateway.sent.size() <= 2U * limits.max_spawns_per_tick);
                spawned += tick_spawns;
            }
            expect(spawned == 8U * 64U);
            expect(ticks >= 16U);
            expect(ticks < 128U);
        };

    "the player broadcaster reads the player type id from the registry "
    "table"_test = [] {
        const support::synthetic_entity_types fixture{{}, 200U};
        sim::player_table table{};
        session::play_session players{table};
        const auto first{players.add_player(1U, net::uuid{}, "first", "", 0.0,
                                            64.0, 0.0, 1)};
        expect(first.has_value());
        const auto second{players.add_player(2U, net::uuid{}, "second", "",
                                             32.0, 64.0, 0.0, 1)};
        expect(second.has_value());
        support::fake_play_gateway gateway{};
        entity_broadcaster broadcaster{gateway, *fixture.table, 16};
        broadcaster.tick(players);
        bool found{false};
        for (const auto &entry : gateway.sent) {
            if (entry.connection != 1U) {
                continue;
            }
            net::reader in{entry.body};
            while (!in.empty()) {
                const auto id{read_id(in)};
                expect(id.has_value());
                if (!id) {
                    break;
                }
                if (*id == play_cb::add_entity::packet_id) {
                    play_cb::add_entity add{};
                    expect(play_cb::decode_add_entity(in, add).has_value());
                    if (add.id == static_cast<std::int32_t>(*second)) {
                        found = true;
                        expect(add.type_ == 200U);
                    }
                    continue;
                }
                if (*id == play_cb::teleport_entity::packet_id) {
                    play_cb::teleport_entity teleport{};
                    expect(play_cb::decode_teleport_entity(in, teleport)
                               .has_value());
                    continue;
                }
                expect(false);
                break;
            }
        }
        expect(found);
    };
};
