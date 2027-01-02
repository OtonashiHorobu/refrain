// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/error.hpp>
#include <refrain/core/io.hpp>
#include <refrain/data/nbt.hpp>
#include <refrain/platform/process.hpp>
#include <refrain/world/chunk_codec.hpp>
#include <refrain/world/store.hpp>

#include "support/blocked_file_writes.hpp"

#include <boost/ut.hpp>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace boost::ut;
namespace nbt = refrain::data::nbt;
namespace world = refrain::world;
namespace io = refrain::core::io;
namespace fs = std::filesystem;

using nbt::tag_type;
using nbt::value;

class temp_directory {
  public:
    temp_directory() {
        static std::atomic<std::uint64_t> sequence{0};
        std::error_code error;
        const auto base{fs::temp_directory_path(error)};
        if (error) {
            return;
        }
        for (int attempt{0}; attempt < 16; ++attempt) {
            const auto candidate{
                base / ("refrain-store-" + std::to_string(sequence.fetch_add(
                                               1, std::memory_order_relaxed)))};
            if (fs::create_directories(candidate, error)) {
                path_ = candidate;
                return;
            }
            if (error && error != std::errc::file_exists) {
                return;
            }
            error.clear();
        }
    }
    temp_directory(const temp_directory &) = delete;
    auto operator=(const temp_directory &) -> temp_directory & = delete;
    ~temp_directory() {
        if (!path_.empty()) {
            std::error_code error;
            fs::remove_all(path_, error);
        }
    }

    [[nodiscard]] auto path() const -> const fs::path & { return path_; }
    [[nodiscard]] auto sub(std::string_view name) const -> std::string {
        return (path_ / std::string{name}).string();
    }

  private:
    fs::path path_;
};

void set(value &parent, std::string key, value child) {
    expect(static_cast<bool>(parent.set(std::move(key), std::move(child))));
}

[[nodiscard]] auto make_level() -> value {
    value level{nbt::make_compound()};
    set(level, "DataVersion", nbt::make_int(5023));
    set(level, "LevelName", nbt::make_string("Store Test"));
    set(level, "Time", nbt::make_long(6000));
    value spawn{nbt::make_compound()};
    set(spawn, "pos", nbt::make_int_array({1, 2, 3}));
    set(level, "spawn", std::move(spawn));
    return level;
}

[[nodiscard]] auto make_meta(value level) -> value {
    value meta{nbt::make_compound()};
    set(meta, "format", nbt::make_string(std::string{world::meta_format}));
    set(meta, "level", std::move(level));
    return meta;
}

[[nodiscard]] auto write_meta(world::world_store &store, const value &meta)
    -> bool {
    auto bytes{nbt::write(meta, "", nbt::compression::none)};
    if (!bytes) {
        return false;
    }
    return static_cast<bool>(store.write_meta(*bytes));
}

[[nodiscard]] auto read_meta(world::world_store &store)
    -> std::optional<value> {
    auto bytes{store.read_meta()};
    if (!bytes) {
        return std::nullopt;
    }
    auto document{nbt::read(*bytes)};
    if (!document) {
        return std::nullopt;
    }
    return std::move(*document);
}

[[nodiscard]] auto meta_path(world::world_store &store) -> std::string {
    return store.root() + "/meta.rfw";
}

/// One stone section with uniform plains biomes.
[[nodiscard]] auto make_stone_chunk() -> world::chunk {
    world::chunk value{};
    value.format_version = world::chunk_format_version;
    value.status = world::chunk_status::full;
    value.y_pos = 0;
    world::section_record section{};
    section.y = 0;
    section.kind = world::section_kind::single_value;
    section.bits_per_entry = 0;
    section.block_count = static_cast<std::uint16_t>(world::section_volume);
    section.biome_kind = world::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    section.palette.push_back(world::palette_entry{
        .key = "minecraft:stone",
        .count = static_cast<std::uint16_t>(world::section_volume),
        .state = 0,
    });
    value.sections.push_back(std::move(section));
    return value;
}

} // namespace

suite world_store_gameplay = [] {
    "world lock survives moves and excludes writers until the last reader closes"_test =
        [] {
            const temp_directory directory;
            const auto root{directory.sub("world")};
            auto writer{world::world_store::create(root)};
            expect(writer.has_value());
            if (!writer)
                return;
            auto moved{std::move(*writer)};
            const auto denied{world::world_store::open(root + "/.")};
            expect(!denied &&
                   denied.error().code == refrain::error_code::already_exists);
            expect(!world::world_store::open_read_only(root));
            moved = {};
            const auto sidecar{root + ".rwf.lock"};
            const std::string stale{"pid=999999999\nstarted=0\n"};
            expect(io::write_text(sidecar, stale).has_value());
            auto first{world::world_store::open_read_only(root)};
            auto second{world::world_store::open_read_only(root)};
            expect(first.has_value() && second.has_value());
            if (!first || !second)
                return;
            expect(first->stats().has_value());
            expect(!first->write_meta({}));
            expect(!first->check(true));
            first = {};
            expect(!world::world_store::open(root));
            second = {};
            expect(io::read_text(sidecar).value_or("") == stale);
            expect(world::world_store::open(root).has_value());
            const auto started{refrain::platform::process_start_id()};
            expect(started.has_value());
            const auto owner{
                "pid=" + std::to_string(refrain::platform::process_id()) +
                "\nstarted=" + std::to_string(started.value_or(0)) + "\n"};
            expect(io::read_text(sidecar).value_or("") == owner);
        };

    "opening a path that is not a world leaves no lock sidecar"_test = [] {
        const temp_directory directory;
        const auto missing{directory.sub("absent")};
        const auto writer{world::world_store::open(missing)};
        expect(!writer &&
               writer.error().code == refrain::error_code::not_found);
        expect(writer.error().message.find("is not a directory") !=
               std::string::npos);
        expect(!io::exists(missing + ".rwf.lock"));
        const auto reader{world::world_store::open_read_only(missing)};
        expect(!reader &&
               reader.error().code == refrain::error_code::not_found);
        expect(!io::exists(missing + ".rwf.lock"));
        const auto file{directory.sub("file")};
        expect(io::write_text(file, "not a world").has_value());
        const auto fromFile{world::world_store::open_read_only(file)};
        expect(!fromFile &&
               fromFile.error().code == refrain::error_code::not_found);
        expect(!io::exists(file + ".rwf.lock"));
    };

    "a missing regions directory is recreated by the next write"_test = [] {
        const temp_directory directory;
        const auto root{directory.sub("world-regions")};
        auto store{world::world_store::create(root)};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }
        const auto regions{root + "/dimensions/minecraft/overworld/regions"};
        expect(fs::is_directory(regions));
        // A world copied without its empty directories, or a directory that
        // went away under a running server, has no regions directory but is
        // still writable.
        std::error_code error;
        expect(fs::remove_all(regions, error) > 0);
        expect(!fs::is_directory(regions));

        const auto value{make_stone_chunk()};

        const auto written{store->write_chunk(world::chunk_pos{64, 64}, value)};
        expect(static_cast<bool>(written))
            << (written ? std::string{} : written.error().message);
        expect(fs::is_directory(regions));
        expect(fs::is_regular_file(regions + "/2.2.rfw"));
        expect(store->contains(world::chunk_pos{64, 64}));
    };

    "a failed region eviction does not lose chunks or block later commits"_test =
        [] {
            if (!refrain::test::blocked_file_writes::supported) {
                return;
            }
            // More regions than the store keeps open, so opening the last one
            // evicts another.
            constexpr std::int32_t open_regions{64};
            constexpr std::int32_t region_width{32};
            const temp_directory directory;
            const auto root{directory.sub("world-eviction")};
            const auto value{make_stone_chunk()};
            const world::chunk_pos far{100 * region_width, 0};
            {
                auto store{world::world_store::create(root)};
                expect(static_cast<bool>(store));
                if (!store) {
                    return;
                }
                expect(static_cast<bool>(store->write_chunk(far, value)));
                expect(static_cast<bool>(store->commit()));
            }
            {
                auto store{world::world_store::open(root)};
                expect(static_cast<bool>(store));
                if (!store) {
                    return;
                }
                for (std::int32_t index{0}; index < open_regions; ++index) {
                    expect(static_cast<bool>(
                        store->write_chunk({index * region_width, 0}, value)));
                }
                {
                    const refrain::test::blocked_file_writes blocked{};
                    expect(blocked.active());
                    expect(!store->read_chunk(far));
                }
                expect(static_cast<bool>(store->read_chunk(far)));
                const auto committed{store->commit()};
                expect(static_cast<bool>(committed))
                    << (committed ? std::string{} : committed.error().message);
            }
            auto reopened{world::world_store::open(root)};
            expect(static_cast<bool>(reopened));
            if (!reopened) {
                return;
            }
            for (std::int32_t index{0}; index < open_regions; ++index) {
                expect(reopened->contains({index * region_width, 0})) << index;
            }
        };

    "missing_gameplay_tags_use_defaults"_test = [] {
        const temp_directory directory;
        auto store{world::world_store::create(directory.sub("world-defaults"))};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }
        expect(write_meta(*store, make_meta(make_level())));

        const auto level{store->level()};
        expect(static_cast<bool>(level));
        if (level) {
            expect(level->game_mode == 1);
            expect(!level->hardcore);
            expect(level->difficulty == 2);
            expect(!level->difficulty_locked);
        }

        const auto gameplay{store->read_gameplay()};
        expect(static_cast<bool>(gameplay));
        if (gameplay) {
            expect(gameplay->game_mode == 1);
            expect(!gameplay->hardcore);
            expect(gameplay->difficulty == 2);
            expect(!gameplay->difficulty_locked);
        }
    };

    "vanilla_gameplay_storage_is_projected"_test = [] {
        const temp_directory directory;
        auto store{world::world_store::create(directory.sub("world-types"))};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }

        auto level{make_level()};
        set(level, "GameType", nbt::make_int(2));
        set(level, "hardcore", nbt::make_byte(1));
        set(level, "Difficulty", nbt::make_byte(3));
        set(level, "DifficultyLocked", nbt::make_byte(1));
        expect(write_meta(*store, make_meta(std::move(level))));
        auto canonical{store->read_gameplay()};
        expect(static_cast<bool>(canonical));
        if (canonical) {
            expect(canonical->game_mode == 2);
            expect(canonical->hardcore);
            expect(canonical->difficulty == 3);
            expect(canonical->difficulty_locked);
        }

        // Byte- and int-stored variants of the same fields are accepted.
        auto narrow{make_level()};
        set(narrow, "GameType", nbt::make_byte(3));
        set(narrow, "hardcore", nbt::make_int(0));
        set(narrow, "Difficulty", nbt::make_int(1));
        set(narrow, "DifficultyLocked", nbt::make_int(0));
        expect(write_meta(*store, make_meta(std::move(narrow))));
        auto projected{store->read_gameplay()};
        expect(static_cast<bool>(projected));
        if (projected) {
            expect(projected->game_mode == 3);
            expect(!projected->hardcore);
            expect(projected->difficulty == 1);
            expect(!projected->difficulty_locked);
        }
    };

    "out_of_range_gameplay_values_keep_defaults"_test = [] {
        const temp_directory directory;
        auto store{world::world_store::create(directory.sub("world-range"))};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }
        auto level{make_level()};
        set(level, "GameType", nbt::make_int(9));
        set(level, "Difficulty", nbt::make_byte(-1));
        expect(write_meta(*store, make_meta(std::move(level))));
        const auto gameplay{store->read_gameplay()};
        expect(static_cast<bool>(gameplay));
        if (gameplay) {
            expect(gameplay->game_mode == 1);
            expect(gameplay->difficulty == 2);
        }
    };

    "write_gameplay_roundtrip"_test = [] {
        const temp_directory directory;
        auto store{world::world_store::create(directory.sub("world-write"))};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }
        expect(write_meta(*store, make_meta(make_level())));

        const world::gameplay_settings creative{
            .game_mode = 1,
            .hardcore = true,
            .difficulty = 3,
            .difficulty_locked = true,
        };
        expect(static_cast<bool>(store->write_gameplay(creative)));
        auto read{store->read_gameplay()};
        expect(static_cast<bool>(read));
        if (read) {
            expect(read->game_mode == 1);
            expect(read->hardcore);
            expect(read->difficulty == 3);
            expect(read->difficulty_locked);
        }
        // `level()` shares the projection with `read_gameplay()`.
        const auto level{store->level()};
        expect(static_cast<bool>(level));
        if (level) {
            expect(level->game_mode == 1);
            expect(level->hardcore);
            expect(level->difficulty == 3);
            expect(level->difficulty_locked);
        }

        const world::gameplay_settings adventure{
            .game_mode = 2,
            .hardcore = false,
            .difficulty = 0,
            .difficulty_locked = false,
        };
        expect(static_cast<bool>(store->write_gameplay(adventure)));
        auto reread{store->read_gameplay()};
        expect(static_cast<bool>(reread));
        if (reread) {
            expect(reread->game_mode == 2);
            expect(!reread->hardcore);
            expect(reread->difficulty == 0);
            expect(!reread->difficulty_locked);
        }
    };

    "difficulty_locked_roundtrip"_test = [] {
        const temp_directory directory;
        auto store{world::world_store::create(directory.sub("world-locked"))};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }
        expect(write_meta(*store, make_meta(make_level())));

        auto settings{world::gameplay_settings{}};
        settings.difficulty_locked = true;
        expect(static_cast<bool>(store->write_gameplay(settings)));
        auto locked{store->read_gameplay()};
        expect(static_cast<bool>(locked));
        if (locked) {
            expect(locked->difficulty_locked);
        }

        settings.difficulty_locked = false;
        expect(static_cast<bool>(store->write_gameplay(settings)));
        auto unlocked{store->read_gameplay()};
        expect(static_cast<bool>(unlocked));
        if (unlocked) {
            expect(!unlocked->difficulty_locked);
        }
    };

    "write_gameplay_preserves_unknown_nbt"_test = [] {
        const temp_directory directory;
        auto store{world::world_store::create(directory.sub("world-preserve"))};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }

        auto level{make_level()};
        set(level, "Player",
            nbt::make_compound(
                nbt::compound{{"Health", nbt::make_float(20.0F)},
                              {"CustomName", nbt::make_string("synthetic")}}));
        set(level, "custom_flag", nbt::make_byte(7));
        set(level, "custom_list",
            nbt::make_list(tag_type::int_,
                           {nbt::make_int(4), nbt::make_int(5)}));
        value meta{make_meta(std::move(level))};
        set(meta, "unknown_root", nbt::make_long(1234));
        value unknown_compound{nbt::make_compound()};
        set(unknown_compound, "nested", nbt::make_string("kept"));
        set(meta, "unknown_structures", std::move(unknown_compound));
        expect(write_meta(*store, meta));

        auto before{read_meta(*store)};
        expect(before.has_value());
        if (!before) {
            return;
        }
        const world::gameplay_settings settings{
            .game_mode = 3,
            .hardcore = true,
            .difficulty = 1,
            .difficulty_locked = true,
        };
        expect(static_cast<bool>(store->write_gameplay(settings)));

        auto expected{*before};
        auto *expected_level{expected.get("level")};
        expect(expected_level != nullptr);
        if (expected_level != nullptr) {
            expect(static_cast<bool>(
                expected_level->set("GameType", nbt::make_int(3))));
            expect(static_cast<bool>(
                expected_level->set("hardcore", nbt::make_byte(1))));
            expect(static_cast<bool>(
                expected_level->set("Difficulty", nbt::make_byte(1))));
            expect(static_cast<bool>(
                expected_level->set("DifficultyLocked", nbt::make_byte(1))));
        }
        const auto after{read_meta(*store)};
        expect(after.has_value());
        if (after) {
            expect(*after == expected);
        }
    };

    "write_gameplay_keeps_existing_field_width"_test = [] {
        const temp_directory directory;
        auto store{world::world_store::create(directory.sub("world-widths"))};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }
        auto level{make_level()};
        set(level, "GameType", nbt::make_byte(0));
        set(level, "Difficulty", nbt::make_int(2));
        expect(write_meta(*store, make_meta(std::move(level))));
        expect(static_cast<bool>(
            store->write_gameplay(world::gameplay_settings{})));
        const auto after{read_meta(*store)};
        expect(after.has_value());
        if (after) {
            const auto *after_level{after->get("level")};
            expect(after_level != nullptr);
            if (after_level != nullptr) {
                const auto *game_type{after_level->get("GameType")};
                const auto *difficulty{after_level->get("Difficulty")};
                expect(game_type != nullptr && game_type->is(tag_type::byte));
                expect(difficulty != nullptr && difficulty->is(tag_type::int_));
            }
        }
    };

    "write_gameplay_rejects_out_of_range"_test = [] {
        const temp_directory directory;
        auto store{world::world_store::create(directory.sub("world-reject"))};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }
        expect(write_meta(*store, make_meta(make_level())));
        const auto before{io::read_file(meta_path(*store))};
        expect(static_cast<bool>(before));
        if (!before) {
            return;
        }

        const auto unchanged = [&] {
            const auto after{io::read_file(meta_path(*store))};
            return after && *after == *before;
        };
        for (const auto mode : {-1, 4}) {
            const auto rejected{
                store->write_gameplay({.game_mode = mode, .difficulty = 2})};
            expect(!rejected);
            if (!rejected) {
                expect(rejected.error().code ==
                       refrain::error_code::invalid_argument);
            }
            expect(unchanged());
        }
        for (const auto difficulty : {-1, 4}) {
            const auto rejected{store->write_gameplay(
                {.game_mode = 1, .difficulty = difficulty})};
            expect(!rejected);
            if (!rejected) {
                expect(rejected.error().code ==
                       refrain::error_code::invalid_argument);
            }
            expect(unchanged());
        }
    };

    "read_world_data_version reads the level record without opening"_test = [] {
        const temp_directory directory;
        auto store{world::world_store::create(directory.sub("world-version"))};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }
        expect(write_meta(*store, make_meta(make_level())));
        auto version{world::read_world_data_version(store->root())};
        expect(static_cast<bool>(version));
        if (version) {
            expect(*version == 5023);
        }

        // A directory without a level record is not an RWF world: the
        // open path uses that to leave foreign formats to their port.
        auto missing{world::read_world_data_version(directory.sub("no-world"))};
        expect(!missing);
        if (!missing) {
            expect(missing.error().code == refrain::error_code::not_found);
        }

        // An RWF world whose level record has no integer DataVersion is
        // corrupt, not foreign: the read fails closed.
        value corrupt_level{nbt::make_compound()};
        set(corrupt_level, "LevelName", nbt::make_string("No Version"));
        expect(write_meta(*store, make_meta(std::move(corrupt_level))));
        auto corrupt{world::read_world_data_version(store->root())};
        expect(!corrupt);
        if (!corrupt) {
            expect(corrupt.error().code == refrain::error_code::parse_error);
        }
    };

    "missing_meta_is_an_error"_test = [] {
        const temp_directory directory;
        auto store{world::world_store::create(directory.sub("world-missing"))};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }
        expect(!store->read_gameplay());
        const auto written{store->write_gameplay(world::gameplay_settings{})};
        expect(!written);
        if (!written) {
            expect(written.error().code == refrain::error_code::not_found);
        }
        const auto spawn_written{store->write_spawn(1, 70, 2)};
        expect(!spawn_written);
        if (!spawn_written) {
            expect(spawn_written.error().code ==
                   refrain::error_code::not_found);
        }
        expect(!io::exists(meta_path(*store)));
    };

    "write_spawn_updates_the_position_and_keeps_other_tags"_test = [] {
        const temp_directory directory;
        auto store{world::world_store::create(directory.sub("world-spawn"))};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }
        auto level{make_level()};
        auto *spawn{level.get("spawn")};
        expect(spawn != nullptr);
        if (spawn == nullptr) {
            return;
        }
        set(*spawn, "dimension", nbt::make_string("minecraft:overworld"));
        set(*spawn, "yaw", nbt::make_float(12.5F));
        set(level, "custom_flag", nbt::make_byte(7));
        expect(write_meta(*store, make_meta(std::move(level))));
        auto before{read_meta(*store)};
        expect(before.has_value());
        if (!before) {
            return;
        }

        expect(static_cast<bool>(store->write_spawn(-12, 80, 34)));
        const auto projected{store->level()};
        expect(static_cast<bool>(projected));
        if (projected) {
            expect(projected->spawn_x == -12);
            expect(projected->spawn_y == 80);
            expect(projected->spawn_z == 34);
        }
        auto expected{*before};
        auto *expected_level{expected.get("level")};
        expect(expected_level != nullptr);
        if (expected_level != nullptr) {
            auto *expected_spawn{expected_level->get("spawn")};
            expect(expected_spawn != nullptr);
            if (expected_spawn != nullptr) {
                expect(static_cast<bool>(expected_spawn->set(
                    "pos", nbt::make_int_array({-12, 80, 34}))));
            }
        }
        const auto after{read_meta(*store)};
        expect(after.has_value());
        if (after) {
            expect(*after == expected);
        }
    };

    "spawn resolution marker roundtrips and resolved spawn clears it"_test =
        [] {
            const temp_directory directory;
            auto store{
                world::world_store::create(directory.sub("world-marker"))};
            expect(static_cast<bool>(store));
            if (!store) {
                return;
            }
            expect(write_meta(*store, make_meta(make_level())));
            expect(
                static_cast<bool>(store->set_spawn_resolution_pending(true)));
            const auto pending{store->spawn_resolution_pending()};
            expect(pending.has_value());
            if (pending) {
                expect(*pending);
            }
            const auto resolved{store->write_resolved_spawn(3, 71, -4)};
            expect(static_cast<bool>(resolved));
            const auto cleared{store->spawn_resolution_pending()};
            expect(cleared.has_value());
            if (cleared) {
                expect(!*cleared);
            }
            const auto level{store->level()};
            expect(static_cast<bool>(level));
            if (level) {
                expect(level->spawn_x == 3);
                expect(level->spawn_y == 71);
                expect(level->spawn_z == -4);
            }
            expect(
                static_cast<bool>(store->set_spawn_resolution_pending(false)));
            const auto still_cleared{store->spawn_resolution_pending()};
            expect(still_cleared.has_value());
            if (still_cleared) {
                expect(!*still_cleared);
            }
        };
};

suite world_store_region_eviction = [] {
    "region eviction follows least recent use"_test = [] {
        constexpr std::int32_t region_width{32};
        constexpr std::int32_t open_regions{64};
        const temp_directory directory;
        const auto root{directory.sub("world-lru")};
        auto store{world::world_store::create(root)};
        expect(static_cast<bool>(store));
        if (!store) {
            return;
        }
        world::chunk value{};
        value.format_version = world::chunk_format_version;
        value.status = world::chunk_status::full;
        value.y_pos = 0;
        world::section_record section{};
        section.y = 0;
        section.kind = world::section_kind::single_value;
        section.bits_per_entry = 0;
        section.block_count = static_cast<std::uint16_t>(world::section_volume);
        section.biome_kind = world::section_kind::single_value;
        section.biome_bits_per_entry = 0;
        section.biome_palette.push_back("minecraft:plains");
        section.palette.push_back(world::palette_entry{
            .key = "minecraft:stone",
            .count = static_cast<std::uint16_t>(world::section_volume),
            .state = 0,
        });
        value.sections.push_back(std::move(section));
        for (std::int32_t index{0}; index < open_regions; ++index) {
            const auto written{
                store->write_chunk({.x = index * region_width, .z = 0}, value)};
            expect(static_cast<bool>(written)) << index;
        }
        // Touch region 0 so it becomes the most recently used one. Opening
        // region 64 must then evict region 1 (the least recently used), not
        // region 0 as a lowest-coordinate policy would.
        auto touched{store->read_chunk({.x = 0, .z = 0})};
        expect(static_cast<bool>(touched));
        const auto written{store->write_chunk(
            {.x = open_regions * region_width, .z = 0}, value)};
        expect(static_cast<bool>(written));
        const auto regions{root + "/dimensions/minecraft/overworld/regions/"};
        {
            auto evicted{world::rwf::region_file::load(regions + "1.0.rfw",
                                                       {.x = 1, .z = 0})};
            expect(static_cast<bool>(evicted));
            if (evicted) {
                expect(evicted->contains({.x = region_width, .z = 0}));
                expect(static_cast<bool>(evicted->close()));
            }
        }
        {
            auto resident{world::rwf::region_file::load(regions + "0.0.rfw",
                                                        {.x = 0, .z = 0})};
            expect(static_cast<bool>(resident));
            if (resident) {
                // Region 0 stayed open and dirty: its first record has not
                // been committed to the on-disk index yet.
                expect(!resident->contains({.x = 0, .z = 0}));
                expect(static_cast<bool>(resident->close()));
            }
        }
        const auto committed{store->commit()};
        expect(static_cast<bool>(committed))
            << (committed ? std::string{} : committed.error().message);
    };

    "repeated access to a working set stays cached and evicts deterministically"_test =
        [] {
            constexpr std::int32_t region_width{32};
            constexpr std::int32_t open_regions{64};
            constexpr std::int32_t working_set{4};
            constexpr std::int32_t extra_regions{open_regions + 4};
            const auto build_chunk = [](std::int64_t stamp) {
                world::chunk value{};
                value.format_version = world::chunk_format_version;
                value.status = world::chunk_status::full;
                value.last_update = stamp;
                value.y_pos = 0;
                world::section_record section{};
                section.y = 0;
                section.kind = world::section_kind::single_value;
                section.bits_per_entry = 0;
                section.block_count =
                    static_cast<std::uint16_t>(world::section_volume);
                section.biome_kind = world::section_kind::single_value;
                section.biome_bits_per_entry = 0;
                section.biome_palette.push_back("minecraft:plains");
                section.palette.push_back(world::palette_entry{
                    .key = "minecraft:stone",
                    .count = static_cast<std::uint16_t>(world::section_volume),
                    .state = 0,
                });
                value.sections.push_back(std::move(section));
                return value;
            };
            const auto scenario = [&](const std::string &root) {
                std::vector<std::int64_t> observed;
                auto store{world::world_store::create(root)};
                expect(static_cast<bool>(store));
                if (!store) {
                    return observed;
                }
                const auto base{build_chunk(1)};
                const auto updated{build_chunk(2)};
                for (std::int32_t index{0}; index < open_regions; ++index) {
                    expect(static_cast<bool>(store->write_chunk(
                        {.x = index * region_width, .z = 0}, base)))
                        << index;
                }
                const auto committed{store->commit()};
                expect(static_cast<bool>(committed))
                    << (committed ? std::string{} : committed.error().message);
                for (std::int32_t index{0}; index < working_set; ++index) {
                    expect(static_cast<bool>(store->write_chunk(
                        {.x = index * region_width, .z = 0}, updated)))
                        << index;
                }
                // Open more than the capacity while touching the working set
                // in rotation. The working set must stay resident and dirty.
                for (std::int32_t step{0}; step < extra_regions; ++step) {
                    const auto hot{step % working_set};
                    auto touched{
                        store->read_chunk({.x = hot * region_width, .z = 0})};
                    expect(static_cast<bool>(touched)) << step;
                    if (touched) {
                        expect(touched->last_update == 2) << step;
                    }
                    expect(static_cast<bool>(store->write_chunk(
                        {.x = (open_regions + step) * region_width, .z = 0},
                        base)))
                        << step;
                }
                // Probe the on-disk state while the store still holds its
                // dirty handles.
                const auto regions{root +
                                   "/dimensions/minecraft/overworld/regions/"};
                for (std::int32_t index{0};
                     index < open_regions + extra_regions; ++index) {
                    auto loaded{world::rwf::region_file::load(
                        regions + std::to_string(index) + ".0.rfw",
                        {.x = index, .z = 0})};
                    expect(static_cast<bool>(loaded)) << index;
                    if (!loaded) {
                        observed.push_back(-2);
                        continue;
                    }
                    auto payload{
                        loaded->read({.x = index * region_width, .z = 0})};
                    if (!payload) {
                        observed.push_back(-1);
                        continue;
                    }
                    auto decoded{
                        world::decode_chunk(*payload, &store->palette())};
                    expect(static_cast<bool>(decoded)) << index;
                    observed.push_back(decoded ? decoded->last_update : -2);
                }
                for (std::int32_t index{0}; index < working_set; ++index) {
                    expect(observed[static_cast<std::size_t>(index)] == 1)
                        << index;
                }
                return observed;
            };
            const temp_directory first;
            const temp_directory second;
            const auto first_state{scenario(first.sub("world-lru-a"))};
            const auto second_state{scenario(second.sub("world-lru-b"))};
            expect(first_state.size() ==
                   static_cast<std::size_t>(open_regions + extra_regions));
            expect(first_state == second_state);
        };

    "read-only store refuses every mutator"_test = [] {
        const temp_directory directory;
        const auto root{directory.sub("world")};
        {
            auto writer{world::world_store::create(root)};
            expect(writer.has_value());
            if (!writer) {
                return;
            }
            expect(static_cast<bool>(writer->commit()));
        }
        auto store{world::world_store::open_read_only(root)};
        expect(store.has_value());
        if (!store) {
            return;
        }
        const auto denied = [](const auto &result) {
            return !result && result.error().code ==
                                  refrain::error_code::permission_denied;
        };
        const auto chunk{make_stone_chunk()};
        const std::array<std::byte, 1> bytes{std::byte{0x42}};
        const std::span<const std::byte> payload{bytes};

        expect(denied(store->write_meta({})));
        expect(denied(store->write_gameplay({})));
        expect(denied(store->write_level_time(1)));
        expect(denied(store->write_spawn(0, 0, 0)));
        expect(denied(store->write_resolved_spawn(0, 0, 0)));
        expect(denied(store->set_spawn_resolution_pending(true)));
        expect(denied(store->write_chunk({0, 0}, chunk)));
        expect(denied(store->write_chunk({0, 0}, chunk, 3)));
        expect(denied(store->commit()));
        expect(denied(store->compact()));
        expect(denied(store->compact_regions(0, 0)));
        expect(denied(store->install_dictionary(payload)));
        expect(denied(store->install_dimension_dictionary(
            "minecraft", "overworld", payload)));
        expect(denied(store->install_palette(world::palette_table{})));
        expect(denied(store->rebuild_palette_in_place(1, 3)));
        expect(denied(store->check(true)));
        expect(denied(store->objects().write("players/test.dat", payload,
                                             world::object_media::binary)));
        expect(denied(store->objects().erase("players/test.dat")));
        expect(denied(store->objects().commit()));
        expect(denied(store->objects().compact()));
        expect(denied(store->blobs().write("playerdata", "test", payload)));
        expect(denied(store->blobs().erase("playerdata", "test")));
        expect(denied(store->blobs().commit()));
        expect(denied(store->blobs().compact()));
        expect(!store->objects().exists("players/test.dat"));
        expect(!store->blobs().exists("playerdata", "test"));
    };
};
