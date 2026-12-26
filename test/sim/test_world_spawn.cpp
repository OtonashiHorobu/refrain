// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/sim/world.hpp>
#include <refrain/world/create.hpp>
#include <refrain/world/model.hpp>
#include <refrain/world/store.hpp>

#include "support/scratch_directory.hpp"

#include <boost/ut.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace {

using namespace boost::ut;

namespace sim = refrain::sim;
namespace storage = refrain::storage;
namespace test_support = refrain::test_support;
namespace world_ns = refrain::world;

/// A stored column of stone at y=64..79 with empty columns below and above.
[[nodiscard]] auto stone_at_64() -> storage::chunk {
    storage::chunk chunk{};
    chunk.format_version = world_ns::chunk_format_version;
    chunk.status = storage::chunk_status::full;
    chunk.y_pos = -4;
    storage::section_record section{};
    section.y = 4;
    section.kind = storage::section_kind::single_value;
    section.bits_per_entry = 0;
    section.block_count = static_cast<std::uint16_t>(world_ns::section_volume);
    section.biome_kind = storage::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    section.palette.push_back(storage::palette_entry{
        .key = "minecraft:stone",
        .count = static_cast<std::uint16_t>(world_ns::section_volume),
        .state = 0,
    });
    chunk.sections.push_back(std::move(section));
    return chunk;
}

[[nodiscard]] auto make_world(const std::filesystem::path &root)
    -> std::optional<sim::world> {
    if (!world_ns::create_world(root.string(), 0, "world")) {
        return std::nullopt;
    }
    auto store{world_ns::world_store::open(root.string())};
    if (!store) {
        return std::nullopt;
    }
    if (!store->write_chunk({0, 0}, stone_at_64()) || !store->commit()) {
        return std::nullopt;
    }
    auto opened{sim::world::open(root.string())};
    if (!opened) {
        return std::nullopt;
    }
    return std::optional<sim::world>{std::move(*opened)};
}

suite world_spawn_tests = [] {
    "sim/world/stored spawn check distinguishes embedded and free cells"_test =
        [] {
            const test_support::scratch_directory directory{};
            auto level{make_world(directory.path() / "world")};
            expect(level.has_value());
            if (!level) {
                return;
            }
            const auto embedded{level->stored_spawn_free({0, 64, 0})};
            expect(embedded.has_value());
            if (embedded && embedded->has_value()) {
                expect(!**embedded);
            }
            const auto near_top{level->stored_spawn_free({0, 79, 0})};
            expect(near_top.has_value());
            if (near_top && near_top->has_value()) {
                expect(!**near_top);
            }
            const auto free{level->stored_spawn_free({0, 80, 0})};
            expect(free.has_value());
            if (free && free->has_value()) {
                expect(**free);
            }
            const auto outside_column{level->stored_spawn_free({20, 80, 0})};
            expect(outside_column.has_value());
            if (outside_column) {
                expect(!outside_column->has_value());
            }
            const auto outside_range{level->stored_spawn_free({0, 400, 0})};
            expect(outside_range.has_value());
            if (outside_range && outside_range->has_value()) {
                expect(!**outside_range);
            }
        };

    "sim/world/surface spawn lands on the first free column"_test = [] {
        const test_support::scratch_directory directory{};
        auto level{make_world(directory.path() / "world")};
        expect(level.has_value());
        if (!level) {
            return;
        }
        const auto located{level->locate_surface_spawn({0, 0}, 1)};
        expect(located.has_value());
        if (located && located->has_value()) {
            expect((*located)->x == 0);
            expect((*located)->y == 80);
            expect((*located)->z == 0);
        }
        const auto missing{level->locate_surface_spawn({5, 5}, 0)};
        expect(missing.has_value());
        if (missing) {
            expect(!missing->has_value());
        }
    };
};

} // namespace
