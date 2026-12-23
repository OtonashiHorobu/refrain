// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/worldgen/chunk/chunk_region.hpp>

#include <boost/ut.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using refrain::worldgen::block_state_id;
using refrain::worldgen::block_state_table;
using refrain::worldgen::chunk_region;
using refrain::worldgen::heightmap_kind;
using refrain::worldgen::proto_chunk;
using refrain::worldgen::state_traits;

constexpr block_state_id air = 0;
constexpr block_state_id stone = 1;

class test_table final : public block_state_table {
  public:
    test_table() {
        names_ = {"minecraft:air", "minecraft:stone", "minecraft:water"};
        traits_ = {{
            {.air = true},
            {.air = false,
             .blocks_motion = true,
             .blocks_motion_no_leaves = true},
            {.air = false, .fluid = true},
        }};
    }

    [[nodiscard]] auto air() const -> block_state_id override { return 0; }
    [[nodiscard]] auto traits(block_state_id id) const
        -> state_traits override {
        return traits_[id];
    }
    [[nodiscard]] auto name(block_state_id id) const
        -> std::string_view override {
        return names_[id];
    }
    [[nodiscard]] auto in_tag(block_state_id, std::string_view) const
        -> bool override {
        return false;
    }

  private:
    std::vector<std::string> names_{};
    std::array<state_traits, 3> traits_{};
};

} // namespace

using namespace boost::ut;
using namespace refrain::worldgen;

suite<"worldgen/chunk-region"> chunk_region_tests = [] {
    "writes reach the 3x3 neighbourhood within the write radius"_test = [] {
        const test_table table;
        proto_chunk center{table, 0, 0, 0, 32};
        proto_chunk east{table, 1, 0, 0, 32};
        proto_chunk west{table, -1, 0, 0, 32};
        proto_chunk far{table, 2, 0, 0, 32};

        chunk_region region{center, 1};
        region.attach(east);
        region.attach(west);
        region.attach(far);

        expect(region.set_block_state(0, 1, 0, stone));
        expect(region.set_block_state(16, 1, 0, stone));
        expect(region.set_block_state(-1, 1, 0, stone));
        expect(!region.set_block_state(32, 1, 0, stone));
        expect(!region.set_block_state(0, 1, 16, stone));
        expect(region.dropped_writes() == 2U);

        expect(center.state_at(0, 1, 0) == stone);
        expect(east.state_at(0, 1, 0) == stone);
        expect(west.state_at(15, 1, 0) == stone);
        expect(far.state_at(0, 1, 0) == air);

        expect(region.state_at(16, 1, 0) == stone);
        expect(region.state_at(17, 1, 0) == air);
        expect(region.state_at(-1, 1, 0) == stone);
        expect(region.state_at(0, 1, 16) == air);
    };

    "block entities follow the write radius too"_test = [] {
        const test_table table;
        proto_chunk center{table, 0, 0, 0, 32};
        proto_chunk east{table, 1, 0, 0, 32};
        proto_chunk far{table, 2, 0, 0, 32};
        chunk_region region{center, 1};
        region.attach(east);
        region.attach(far);

        refrain::data::nbt::compound entity;
        entity["id"] =
            refrain::data::nbt::value{std::string{"minecraft:chest"}};
        expect(region.set_block_entity(0, 1, 0, entity));
        expect(region.set_block_entity(16, 1, 0, entity));
        expect(!region.set_block_entity(32, 1, 0, entity));
        expect(region.dropped_writes() == 1U);
        expect(center.block_entity_at({.x = 0, .y = 1, .z = 0}) != nullptr);
        expect(east.block_entity_at({.x = 0, .y = 1, .z = 0}) != nullptr);
        expect(far.block_entity_at({.x = 0, .y = 1, .z = 0}) == nullptr);
    };

    "post processing marks loaded chunks regardless of the write radius"_test =
        [] {
            const test_table table;
            proto_chunk center{table, 0, 0, 0, 32};
            proto_chunk east{table, 1, 0, 0, 32};
            chunk_region region{center, 0};
            region.attach(east);

            expect(region.mark_post_processing(3, 5, 7));
            expect(region.mark_post_processing(16, 6, 7));
            expect(!region.mark_post_processing(32, 7, 7));
            expect(center.post_processing()[0].size() == 1U);
            expect(center.post_processing()[0][0] == 1875);
            expect(east.post_processing()[0].size() == 1U);
            expect(east.post_processing()[0][0] ==
                   static_cast<std::uint16_t>(0 | (6 << 4) | (7 << 8)));
        };

    "a zero write radius only writes the centre"_test = [] {
        const test_table table;
        proto_chunk center{table, 0, 0, 0, 32};
        proto_chunk east{table, 1, 0, 0, 32};
        chunk_region region{center, 0};
        region.attach(east);

        expect(region.set_block_state(0, 2, 0, stone));
        expect(!region.set_block_state(16, 2, 0, stone));
        expect(region.dropped_writes() == 1U);
        expect(center.state_at(0, 2, 0) == stone);
        expect(east.state_at(0, 2, 0) == air);
    };

    "reads of attached chunks work across negative coordinates"_test = [] {
        const test_table table;
        proto_chunk center{table, 0, 0, 0, 32};
        proto_chunk northwest{table, -1, 1, 0, 32};
        chunk_region region{center, 1};
        region.attach(northwest);

        expect(region.set_block_state(-1, 3, 16, stone));
        expect(region.state_at(-1, 3, 16) == stone);
        expect(region.state_at(-16, 3, 16) == air);
        expect(northwest.state_at(15, 3, 0) == stone);
        expect(!region.has_chunk({.x = -2, .z = 1}));
        expect(region.find(-1, 1) != nullptr);
    };

    "the centre heightmaps are visible through the region"_test = [] {
        const test_table table;
        proto_chunk center{table, 0, 0, 0, 32};
        chunk_region region{center, 1};
        expect(region.set_block_state(2, 5, 3, stone));
        expect(region.first_available(heightmap_kind::world_surface_wg, 2, 3) ==
               6);
        expect(region.first_available(heightmap_kind::world_surface, 2, 3) ==
               0);
    };

    "a declared tile window covers corners beyond the default five-by-five"_test =
        [] {
            const test_table table;
            // A 32-chunk tile centered at its origin fills [-2, 33] in both
            // axes, far outside the default decoration window.
            constexpr chunk_region::window_rect tile_window{
                .min_x = -2, .max_x = 33, .min_z = -2, .max_z = 33};
            proto_chunk center{table, 0, 0, 0, 32};
            proto_chunk northwest{table, -2, -2, 0, 32};
            proto_chunk southeast{table, 33, 33, 0, 32};
            chunk_region region{center, 1, tile_window};
            region.attach(northwest);
            region.attach(southeast);

            expect(region.window().min_x == tile_window.min_x);
            expect(region.window().max_x == tile_window.max_x);
            expect(region.window().min_z == tile_window.min_z);
            expect(region.window().max_z == tile_window.max_z);
            expect(region.has_chunk({.x = -2, .z = -2}));
            expect(region.has_chunk({.x = 33, .z = 33}));
            expect(region.find(-2, -2) == &northwest);
            expect(region.find(33, 33) == &southeast);

            region.set_write_focus(chunk_pos{.x = -2, .z = -2}, 0);
            expect(region.set_block_state(-2 * 16 + 3, 4, -2 * 16 + 5, stone));
            expect(northwest.state_at(3, 4, 5) == stone);
            expect(region.state_at(-2 * 16 + 3, 4, -2 * 16 + 5) == stone);

            region.set_write_focus(chunk_pos{.x = 33, .z = 33}, 0);
            expect(region.set_block_state(33 * 16 + 9, 4, 33 * 16 + 11, stone));
            expect(southeast.state_at(9, 4, 11) == stone);
            expect(region.state_at(33 * 16 + 9, 4, 33 * 16 + 11) == stone);
            expect(region.dropped_writes() == 0U);
        };

    "out-of-window block positions read as air and count dropped writes"_test =
        [] {
            const test_table table;
            constexpr jint outside = 10;
            proto_chunk center{table, 0, 0, 0, 32};
            proto_chunk near{table, 1, 0, 0, 32};
            chunk_region region{
                center, 1, {.min_x = -1, .max_x = 1, .min_z = -1, .max_z = 1}};
            region.attach(near);

            expect(!region.has_chunk({.x = outside, .z = 0}));
            expect(region.find(outside, 0) == nullptr);
            expect(!region.read_only({.x = outside, .z = 0}));
            expect(region.state_at(outside * 16, 1, 0) == air);
            expect(region.height_at(heightmap_kind::world_surface_wg,
                                    outside * 16, 0) == center.min_y());
            expect(!region.mark_post_processing(outside * 16, 1, 0));
            expect(!region.set_block_state(outside * 16, 1, 0, stone));
            expect(!region.set_block_entity(outside * 16, 1, 0,
                                            refrain::data::nbt::compound{}));
            expect(region.dropped_writes() == 2U);

            expect(region.set_block_state(16, 1, 0, stone));
            expect(near.state_at(0, 1, 0) == stone);
            expect(region.dropped_writes() == 2U);
        };

    "attaching outside the declared window widens the contiguous index"_test =
        [] {
            const test_table table;
            proto_chunk center{table, 0, 0, 0, 32};
            proto_chunk east{table, 12, 0, 0, 32};
            proto_chunk far_read_only{table, -12, -12, 0, 32};
            chunk_region region{center, 1};
            const auto initial = region.window();
            region.attach(east);
            region.attach_read_only(far_read_only);

            expect(region.window().min_x <= -12);
            expect(region.window().max_x >= 12);
            expect(region.window().min_z <= -12);
            expect(initial.min_x <= 0 && initial.max_x >= 0);
            expect(region.find(12, 0) == &east);
            expect(region.find(-12, -12) == &far_read_only);
            expect(region.read_only({.x = -12, .z = -12}));

            region.set_write_focus(chunk_pos{.x = 12, .z = 0}, 0);
            expect(region.set_block_state(12 * 16 + 2, 1, 3, stone));
            expect(east.state_at(2, 1, 3) == stone);

            region.set_write_focus(chunk_pos{.x = -12, .z = -12}, 0);
            expect(
                !region.set_block_state(-12 * 16 + 2, 1, -12 * 16 + 3, stone));
            expect(!region.set_block_entity(-12 * 16 + 2, 1, -12 * 16 + 3,
                                            refrain::data::nbt::compound{}));
            expect(!region.mark_post_processing(-12 * 16 + 2, 1, -12 * 16 + 3));
            expect(region.dropped_writes() == 2U);
            expect(far_read_only.state_at(2, 1, 3) == air);

            expect(!region.set_block_state(13 * 16, 1, 0, stone));
            expect(region.dropped_writes() == 3U);
        };

    "negative and large coordinates map to the right window slot"_test = [] {
        const test_table table;
        constexpr jint cx = -100000;
        constexpr jint cz = 250000;
        proto_chunk center{table, cx, cz, -64, 32};
        proto_chunk southwest{table, cx - 1, cz - 1, -64, 32};
        proto_chunk northeast{table, cx + 1, cz + 1, -64, 32};
        chunk_region region{center, 1};
        region.attach(southwest);
        region.attach(northeast);

        expect(region.set_block_state((cx - 1) * 16 + 15, -60,
                                      (cz - 1) * 16 + 15, stone));
        expect(southwest.state_at(15, -60, 15) == stone);
        expect(region.state_at((cx - 1) * 16 + 15, -60, (cz - 1) * 16 + 15) ==
               stone);
        expect(region.state_at(cx * 16 - 1, -60, cz * 16 - 1) == stone);
        expect(region.state_at(cx * 16, -60, cz * 16) == air);

        expect(
            region.set_block_state((cx + 1) * 16, -60, (cz + 1) * 16, stone));
        expect(northeast.state_at(0, -60, 0) == stone);
        expect(region.state_at((cx + 1) * 16, -60, (cz + 1) * 16) == stone);
        expect(region.state_at((cx + 1) * 16 + 1, -60, (cz + 1) * 16) == air);
        expect(!region.set_block_state((cx - 2) * 16, -60, cz * 16, stone));
        expect(region.dropped_writes() == 1U);
    };

    "read-only chunks stay readable and account for dropped writes"_test = [] {
        const test_table table;
        proto_chunk center{table, 0, 0, 0, 32};
        proto_chunk east{table, 1, 0, 0, 32};
        chunk_region region{center, 1};
        region.attach_read_only(east);
        (void)east.set_state(4, 6, 7, stone);

        expect(region.find(1, 0) == &east);
        expect(region.state_at(20, 6, 7) == stone);
        expect(region.height_at(heightmap_kind::world_surface_wg, 20, 7) ==
               east.first_available(heightmap_kind::world_surface_wg, 4, 7));
        expect(region.read_only({.x = 1, .z = 0}));
        expect(!region.read_only({.x = 0, .z = 0}));
        expect(!region.set_block_state(20, 6, 7, air));
        expect(
            !region.set_block_entity(20, 6, 7, refrain::data::nbt::compound{}));
        expect(!region.mark_post_processing(20, 6, 7));
        expect(region.dropped_writes() == 2U);
        expect(east.state_at(4, 6, 7) == stone);

        region.attach(east);
        expect(!region.read_only({.x = 1, .z = 0}));
        expect(region.set_block_state(20, 6, 7, air));
        expect(east.state_at(4, 6, 7) == air);
        expect(region.dropped_writes() == 2U);
    };

    "write focus restricts writes without detaching readable chunks"_test = [] {
        const test_table table;
        proto_chunk center{table, 0, 0, 0, 32};
        proto_chunk east{table, 1, 0, 0, 32};
        chunk_region region{center, 1};
        region.attach(east);
        region.set_write_focus(chunk_pos{.x = 0, .z = 0}, 0);

        expect(region.set_block_state(0, 2, 0, stone));
        expect(!region.set_block_state(16, 2, 0, stone));
        expect(
            !region.set_block_entity(16, 2, 0, refrain::data::nbt::compound{}));
        expect(region.mark_post_processing(16, 2, 0));
        expect(east.post_processing()[0].size() == 1U);
        expect(region.dropped_writes() == 2U);
        expect(region.state_at(16, 2, 0) == air);

        region.set_write_focus(chunk_pos{.x = 1, .z = 0}, 0);
        expect(region.set_block_state(16, 2, 0, stone));
        expect(east.state_at(0, 2, 0) == stone);
        expect(region.dropped_writes() == 2U);
    };

    "extreme world coordinates stay in bounds"_test = [] {
        const test_table table;
        proto_chunk center{table, -134217728, 134217727, -64, 32};
        chunk_region region{center, 1};
        expect(region.state_at(-2147483647 - 1, -60, 2147483647) == air);
        expect(region.height_at(heightmap_kind::world_surface, -2147483647 - 1,
                                2147483647) == center.min_y());
        expect(region.set_block_state(-2147483647 - 1, -60, 2147483647, stone));
        expect(center.state_at(0, -60, 15) == stone);
        expect(!region.set_block_state((-2147483647 - 1) + 48, -60, 2147483647,
                                       stone));
        expect(region.dropped_writes() == 1U);
    };
};
