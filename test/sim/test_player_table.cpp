// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/data/checksum.hpp>
#include <refrain/sim/player.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/store.hpp>

#include <boost/ut.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace boost::ut;

namespace data = refrain::data;
namespace fs = std::filesystem;
namespace sim = refrain::sim;

[[nodiscard]] auto scratch_directory() -> fs::path {
    const auto stamp{
        std::chrono::steady_clock::now().time_since_epoch().count()};
    auto path{fs::temp_directory_path() /
              ("refrain-player-table-" + std::to_string(stamp))};
    std::error_code error{};
    fs::create_directories(path, error);
    return path;
}

/// A store with no chunks is enough for the player table, the player tick and
/// the state hash's player section.
[[nodiscard]] auto open_empty_world(const fs::path &directory)
    -> std::optional<sim::world> {
    auto store{refrain::world::world_store::create(directory.string())};
    if (!store) {
        return std::nullopt;
    }
    if (!store->commit()) {
        return std::nullopt;
    }
    store = {};
    auto opened{sim::world::open(directory.string())};
    if (!opened) {
        return std::nullopt;
    }
    return std::optional<sim::world>{std::move(*opened)};
}

[[nodiscard]] auto register_player(sim::world &world, std::uint64_t connection,
                                   std::string name, double x, double y,
                                   double z, std::uint32_t game_mode = 0)
    -> sim::entity_id {
    auto added{world.add_player(sim::player_table::registration{
        .connection = connection,
        .name = std::move(name),
        .world = "overworld",
        .x = x,
        .y = y,
        .z = z,
        .game_mode = game_mode,
    })};
    return added ? *added : 0;
}

} // namespace

suite player_table_tests = [] {
    "sim/players are addressed by entity id in ascending order"_test = [] {
        sim::player_table table{};
        const auto bob{table.add(sim::player_table::registration{
            .connection = 2, .name = "Bob", .world = "overworld"})};
        const auto alice{table.add(sim::player_table::registration{
            .connection = 1, .name = "Alice", .world = "overworld"})};
        expect(bob.has_value());
        expect(alice.has_value());
        if (!bob || !alice) {
            return;
        }
        expect(*bob == 1U);
        expect(*alice == 2U);

        std::vector<sim::entity_id> order{};
        for (const auto &[id, value] : table.records()) {
            static_cast<void>(value);
            order.push_back(id);
        }
        expect(order == std::vector<sim::entity_id>{*bob, *alice});
        // The indexed accessor the contract's player projection uses walks
        // the same ascending order and reports the end as null.
        expect(table.nth(0) != nullptr && table.nth(0)->id == *bob);
        expect(table.nth(1) != nullptr && table.nth(1)->id == *alice);
        expect(table.nth(2) == nullptr);
        expect(table.find(*alice)->name == "Alice");
        expect(table.find_by_connection(2)->name == "Bob");
        expect(table.find_by_name("Alice")->id == *alice);
        expect(table.first()->id == *bob);

        // A connection owns at most one player, and a name is required.
        expect(!table
                    .add(sim::player_table::registration{.connection = 2,
                                                         .name = "Dup"})
                    .has_value());
        expect(!table
                    .add(sim::player_table::registration{.connection = 3,
                                                         .name = ""})
                    .has_value());
        expect(table.size() == 2U);
        expect(table.remove(1));
        expect(!table.remove(1));
        expect(table.size() == 1U);
        expect(table.find(*alice) == nullptr);
        expect(table.find_by_connection(1) == nullptr);
        // A removal compacts the index instead of leaving a hole.
        expect(table.nth(0) != nullptr && table.nth(0)->id == *bob);
        expect(table.nth(1) == nullptr);

        // The connection index follows a leave: the same connection may
        // register again and resolves to the new record.
        const auto again{table.add(sim::player_table::registration{
            .connection = 1, .name = "Alice Again", .world = "overworld"})};
        expect(again.has_value());
        expect(table.find_by_connection(1) != nullptr);
        expect(table.find_by_connection(1)->id == *again);
        expect(table.find_by_connection(1)->name == "Alice Again");
    };

    "sim/players and spawned entities share one entity id sequence"_test = [] {
        const auto directory{scratch_directory()};
        auto world{open_empty_world(directory)};
        expect(world.has_value());
        if (!world) {
            std::error_code error;
            fs::remove_all(directory, error);
            return;
        }
        expect(register_player(*world, 1, "Alice", 0.0, 64.0, 0.0) == 1U);
        const auto pig{world->spawn_entity("minecraft:pig", 0.5, 64.0, 0.5)};
        expect(pig.has_value());
        if (pig) {
            expect(*pig == 2U);
        }
        expect(register_player(*world, 2, "Bob", 0.0, 64.0, 0.0) == 3U);
        expect(world->player(1) != nullptr);
        expect(world->player(3) != nullptr);
        // Entity 2 is the pig, not a player.
        expect(world->player(2) == nullptr);
        expect(world->entity(*pig).has_value());
        // Removing a record does not return its id to the sequence: the next
        // registration or spawn takes a fresh id above every id handed out so
        // far, so a client never sees an id reused for another entity.
        expect(world->remove_player(2));
        expect(world->player(3) == nullptr);
        const auto cow{world->spawn_entity("minecraft:cow", 0.5, 64.0, 0.5)};
        expect(cow.has_value());
        if (cow) {
            expect(*cow == 4U);
            expect(world->entity(*cow).has_value());
        }
        expect(register_player(*world, 3, "Carol", 0.0, 64.0, 0.0) == 5U);
        expect(world->player(4) == nullptr);
        expect(world->player(5) != nullptr);
        std::error_code error;
        fs::remove_all(directory, error);
    };

    "sim/a standalone player table allocates its own id sequence"_test = [] {
        sim::player_table first{};
        sim::player_table second{};
        const auto alice{first.add(sim::player_table::registration{
            .connection = 1, .name = "Alice", .world = "overworld"})};
        const auto bob{second.add(sim::player_table::registration{
            .connection = 1, .name = "Bob", .world = "overworld"})};
        expect(alice.has_value() && *alice == 1U);
        expect(bob.has_value() && *bob == 1U);
        const auto carol{first.add(sim::player_table::registration{
            .connection = 2, .name = "Carol", .world = "overworld"})};
        expect(carol.has_value() && *carol == 2U);
    };

    "sim/a moved player table keeps its records and id sequence"_test = [] {
        sim::player_table source{};
        const auto alice{source.add(sim::player_table::registration{
            .connection = 1, .name = "Alice", .world = "overworld"})};
        expect(alice.has_value() && *alice == 1U);
        sim::player_table moved{std::move(source)};
        expect(moved.find(1) != nullptr);
        if (moved.find(1) != nullptr) {
            expect(moved.find(1)->name == "Alice");
        }
        expect(moved.find_by_connection(1) != nullptr);
        const auto bob{moved.add(sim::player_table::registration{
            .connection = 2, .name = "Bob", .world = "overworld"})};
        expect(bob.has_value() && *bob == 2U);
    };

    "sim/state hash covers every player record in entity id order"_test = [] {
        const auto directory{scratch_directory()};
        auto world{open_empty_world(directory)};
        expect(world.has_value());
        if (!world) {
            std::error_code error;
            fs::remove_all(directory, error);
            return;
        }
        expect(register_player(*world, 1, "Alice", 1.0, 64.0, 2.0) == 1U);
        expect(register_player(*world, 2, "Bob", 10.0, 64.0, 20.0) == 2U);
        auto *alice{world->player(1)};
        auto *bob{world->player(2)};
        expect(alice != nullptr);
        expect(bob != nullptr);
        if (alice == nullptr || bob == nullptr) {
            return;
        }
        const auto base{data::to_hex(world->state_hash())};

        // Changing any field of the second record must change the hash; a hash
        // that covers only the first player would miss every one of these.
        bob->x = 11.0;
        const auto moved_hash{data::to_hex(world->state_hash())};
        expect(moved_hash != base);
        bob->game_mode = 1;
        expect(data::to_hex(world->state_hash()) != moved_hash);
        const auto mode_hash{data::to_hex(world->state_hash())};
        bob->selected_slot = 4;
        expect(data::to_hex(world->state_hash()) != mode_hash);
        const auto slot_hash{data::to_hex(world->state_hash())};
        expect(world->add_item(*bob, "minecraft:stone", 5).has_value());
        expect(data::to_hex(world->state_hash()) != slot_hash);
        const auto inventory_hash{data::to_hex(world->state_hash())};
        alice->yaw = 90.0F;
        expect(data::to_hex(world->state_hash()) != inventory_hash);
        const auto rotation_hash{data::to_hex(world->state_hash())};

        // The other record is untouched by a mutation of the first.
        expect(bob->yaw == 0.0F);
        expect(rotation_hash != inventory_hash);
        std::error_code error;
        fs::remove_all(directory, error);
    };

    "sim/the same player records hash the same in two runs"_test = [] {
        const auto first_directory{scratch_directory()};
        const auto second_directory{scratch_directory()};
        auto first{open_empty_world(first_directory)};
        auto second{open_empty_world(second_directory)};
        expect(first.has_value());
        expect(second.has_value());
        if (!first || !second) {
            std::error_code error;
            fs::remove_all(first_directory, error);
            fs::remove_all(second_directory, error);
            return;
        }
        for (auto *world : {&*first, &*second}) {
            expect(register_player(*world, 1, "Alice", 1.0, 64.0, 2.0) == 1U);
            expect(register_player(*world, 2, "Bob", 10.0, 64.0, 20.0) == 2U);
            expect(world->add_item(*world->player(2), "minecraft:dirt", 3)
                       .has_value());
            world->tick();
        }
        expect(data::to_hex(first->state_hash()) ==
               data::to_hex(second->state_hash()));
        std::error_code error;
        fs::remove_all(first_directory, error);
        fs::remove_all(second_directory, error);
    };

    "sim/a player record starts on the first hotbar slot"_test = [] {
        sim::player_table table{};
        const auto added{table.add(sim::player_table::registration{
            .connection = 1, .name = "Alice", .world = "overworld"})};
        expect(added.has_value());
        if (!added) {
            return;
        }
        auto *record{table.find(*added)};
        expect(record != nullptr);
        if (record == nullptr) {
            return;
        }
        expect(record->selected_slot == 0U);
        // The slot is plain record state: the gameplay layer writes it, the
        // record owns it, and it does not change when the inventory grows.
        record->selected_slot = 8;
        expect(record->selected_slot == 8U);
        expect(table.find_by_connection(1)->selected_slot == 8U);
    };

    "sim/tick applies gravity to every player record"_test = [] {
        const auto directory{scratch_directory()};
        auto world{open_empty_world(directory)};
        expect(world.has_value());
        if (!world) {
            std::error_code error;
            fs::remove_all(directory, error);
            return;
        }
        expect(register_player(*world, 1, "Alice", 0.5, 30.0, 0.5) == 1U);
        expect(register_player(*world, 2, "Bob", 0.5, 40.0, 0.5) == 2U);
        auto *alice{world->player(1)};
        auto *bob{world->player(2)};
        expect(alice != nullptr);
        expect(bob != nullptr);
        if (alice == nullptr || bob == nullptr) {
            return;
        }
        for (int tick{0}; tick < 3; ++tick) {
            world->tick();
        }
        expect(alice->y < 30.0);
        expect(bob->y < 40.0);
        expect(alice->y != 30.0);
        expect(bob->y != 40.0);
        // Moving one record leaves the other untouched.
        const auto bob_before{bob->y};
        expect(world->move_player(*alice, 1.0, 0.0, 0.0));
        expect(alice->x > 0.5);
        expect(bob->y == bob_before);
        std::error_code error;
        fs::remove_all(directory, error);
    };
};
