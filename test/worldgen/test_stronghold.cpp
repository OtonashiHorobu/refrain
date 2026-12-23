// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/data/nbt.hpp>
#include <refrain/worldgen/chunk/block_state_codec.hpp>
#include <refrain/worldgen/chunk/block_state_registry.hpp>
#include <refrain/worldgen/chunk/chunk_region.hpp>
#include <refrain/worldgen/chunk/proto_chunk.hpp>
#include <refrain/worldgen/core/rng.hpp>
#include <refrain/worldgen/structure/generation.hpp>
#include <refrain/worldgen/structure/placement_stage.hpp>
#include <refrain/worldgen/structure/stage.hpp>
#include <refrain/worldgen/structure/start.hpp>
#include <refrain/worldgen/structure/structure_data.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <new>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace boost::ut;
using namespace refrain;
using namespace refrain::worldgen;

auto child(const data::nbt::compound *entries, std::string_view key)
    -> const data::nbt::value * {
    if (entries == nullptr) {
        return nullptr;
    }
    const auto found = entries->find(key);
    return found == entries->end() ? nullptr : &found->second;
}

auto read_chunk(std::string_view path, jint chunk_x, jint chunk_z)
    -> std::optional<data::nbt::value> {
    std::ifstream stream{std::string{path}, std::ios::binary};
    if (!stream) {
        return std::nullopt;
    }
    std::vector<char> raw((std::istreambuf_iterator<char>(stream)),
                          std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        bytes[i] = static_cast<std::byte>(raw[i]);
    }
    const auto local_x = static_cast<std::size_t>(((chunk_x % 32) + 32) % 32);
    const auto local_z = static_cast<std::size_t>(((chunk_z % 32) + 32) % 32);
    const auto index = local_x + local_z * 32;
    if ((index + 1) * 4 > bytes.size()) {
        return std::nullopt;
    }
    const auto read_u32 = [&](std::size_t offset) {
        return (static_cast<std::uint32_t>(bytes[offset]) << 24U) |
               (static_cast<std::uint32_t>(bytes[offset + 1]) << 16U) |
               (static_cast<std::uint32_t>(bytes[offset + 2]) << 8U) |
               static_cast<std::uint32_t>(bytes[offset + 3]);
    };
    const auto offset = static_cast<std::size_t>(read_u32(index * 4) >> 8U);
    if (offset == 0 || offset * 4096 + 5 > bytes.size()) {
        return std::nullopt;
    }
    const auto length = read_u32(offset * 4096);
    if (length < 1 || offset * 4096 + 4 + length > bytes.size()) {
        return std::nullopt;
    }
    const auto compression = bytes[offset * 4096 + 4];
    if (std::to_integer<int>(compression) != 2) {
        return std::nullopt;
    }
    const auto payload = std::span{bytes.data() + offset * 4096 + 5,
                                   static_cast<std::size_t>(length) - 1U};
    auto parsed = data::nbt::read(payload, data::nbt::compression::zlib);
    if (!parsed) {
        return std::nullopt;
    }
    return std::move(*parsed);
}

auto mix(std::uint64_t &hash, std::string_view text) -> void {
    for (const char ch : text) {
        hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(ch));
        hash *= 1099511628211ULL;
    }
}

auto piece_digest(const structure::structure_piece &piece) -> std::string {
    const auto &data = *piece.stronghold;
    return piece.type + "," + std::to_string(piece.bounds.min_x) + "," +
           std::to_string(piece.bounds.min_y) + "," +
           std::to_string(piece.bounds.min_z) + "," +
           std::to_string(piece.bounds.max_x) + "," +
           std::to_string(piece.bounds.max_y) + "," +
           std::to_string(piece.bounds.max_z) + "," +
           std::to_string(piece.orientation) + "," +
           std::to_string(data.gen_depth) + "," +
           std::to_string(static_cast<int>(data.door)) + "," +
           std::to_string(data.left ? 1 : 0) +
           std::to_string(data.right ? 1 : 0) +
           std::to_string(data.left_low ? 1 : 0) +
           std::to_string(data.left_high ? 1 : 0) +
           std::to_string(data.right_low ? 1 : 0) +
           std::to_string(data.right_high ? 1 : 0) +
           std::to_string(data.tall ? 1 : 0) + "," +
           std::to_string(data.variant) + "," + std::to_string(data.steps) +
           ";";
}

auto start_digest(const structure::structure_start &start) -> std::uint64_t {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto &piece : start.pieces) {
        mix(hash, piece_digest(piece));
    }
    return hash;
}

auto make_registry() -> block_state_registry {
    block_state_registry states;
    (void)states.intern("minecraft:air", {.air = true});
    (void)states.intern(
        "minecraft:stone",
        {.air = false, .blocks_motion = true, .blocks_motion_no_leaves = true});
    (void)states.intern("minecraft:cave_air", {.air = true});
    (void)states.intern(
        "minecraft:stone_bricks",
        {.air = false, .blocks_motion = true, .blocks_motion_no_leaves = true});
    (void)states.intern(
        "minecraft:cracked_stone_bricks",
        {.air = false, .blocks_motion = true, .blocks_motion_no_leaves = true});
    (void)states.intern(
        "minecraft:mossy_stone_bricks",
        {.air = false, .blocks_motion = true, .blocks_motion_no_leaves = true});
    (void)states.intern(
        "minecraft:infested_stone_bricks",
        {.air = false, .blocks_motion = true, .blocks_motion_no_leaves = true});
    return states;
}

auto resolve_state(block_state_registry &states, std::string_view key)
    -> block_state_id {
    if (const auto found = states.find(key); found) {
        return *found;
    }
    const auto block = state_block_name(key);
    const bool air = is_air_block_name(block);
    const bool fluid = block == "minecraft:water" || block == "minecraft:lava";
    const auto interned =
        states.intern(key, {.air = air,
                            .fluid = fluid,
                            .water = block == "minecraft:water",
                            .blocks_motion = !air && !fluid,
                            .blocks_motion_no_leaves = !air && !fluid});
    return interned.value_or(no_block_state);
}

auto state_name(const block_state_registry &states, block_state_id state)
    -> std::string_view {
    return states.name(state);
}

constexpr jint reference_max_horizontal_distance = 112;

auto reference_preferred_match(
    const structure::structure_start_context &context,
    const structure::concentric_rings_placement &placement,
    std::string_view biome) -> bool {
    if (!placement.preferred_biomes_tag.empty()) {
        if (context.data == nullptr) {
            return false;
        }
        return context.data->biome_matches_tag(placement.preferred_biomes_tag,
                                               biome);
    }
    return std::ranges::contains(placement.preferred_biomes_ids, biome);
}

auto reference_ring_positions(
    jlong seed, const structure::concentric_rings_placement &placement,
    const structure::structure_start_context &context)
    -> std::vector<chunk_pos> {
    std::vector<chunk_pos> positions;
    if (placement.count <= 0) {
        return positions;
    }
    positions.reserve(static_cast<std::size_t>(placement.count));
    worldgen_random random{std::make_unique<legacy_random_source>(0)};
    random.set_seed(seed);
    constexpr double pi = 3.14159265358979323846;
    double angle = random.next_double() * pi * 2.0;
    jint position_in_circle = 0;
    jint circle = 0;
    jint spread = placement.spread;
    for (jint i = 0; i < placement.count; ++i) {
        const double distance =
            4.0 * static_cast<double>(placement.distance) +
            static_cast<double>(placement.distance) *
                static_cast<double>(circle) * 6.0 +
            (random.next_double() - 0.5) *
                (static_cast<double>(placement.distance) * 2.5);
        const auto initial_x =
            static_cast<jint>(std::floor(std::cos(angle) * distance + 0.5));
        const auto initial_z =
            static_cast<jint>(std::floor(std::sin(angle) * distance + 0.5));
        const jint origin_x = initial_x * 16 + 8;
        const jint origin_z = initial_z * 16 + 8;
        worldgen_random fork{
            std::make_unique<legacy_random_source>(random.next_long())};
        if (context.fixed_biome) {
            const auto biome =
                context.biome_at ? context.biome_at(0, 0, 0) : std::uint16_t{0};
            const auto name = context.biome_name ? context.biome_name(biome)
                                                 : std::string_view{};
            if (context.biome_at && context.biome_name &&
                reference_preferred_match(context, placement, name)) {
                const jint x =
                    origin_x - reference_max_horizontal_distance +
                    fork.next_int(2 * reference_max_horizontal_distance + 1);
                const jint z =
                    origin_z - reference_max_horizontal_distance +
                    fork.next_int(2 * reference_max_horizontal_distance + 1);
                positions.push_back(chunk_pos{.x = x >> 4, .z = z >> 4});
            } else {
                positions.push_back(
                    chunk_pos{.x = origin_x >> 4, .z = origin_z >> 4});
            }
        } else if (!context.biome_at || !context.biome_name) {
            positions.push_back(
                chunk_pos{.x = origin_x >> 4, .z = origin_z >> 4});
        } else {
            const jint center_x = origin_x >> 2;
            const jint center_z = origin_z >> 2;
            constexpr jint radius = reference_max_horizontal_distance >> 2;
            std::optional<chunk_pos> result;
            jint found = 0;
            for (jint z = -radius; z <= radius; ++z) {
                for (jint x = -radius; x <= radius; ++x) {
                    const jint noise_x = center_x + x;
                    const jint noise_z = center_z + z;
                    const auto biome = context.biome_at(noise_x, 0, noise_z);
                    if (!reference_preferred_match(context, placement,
                                                   context.biome_name(biome))) {
                        continue;
                    }
                    if (!result.has_value() || fork.next_int(found + 1) == 0) {
                        result =
                            chunk_pos{.x = noise_x >> 2, .z = noise_z >> 2};
                    }
                    ++found;
                }
            }
            positions.push_back(result.value_or(
                chunk_pos{.x = origin_x >> 4, .z = origin_z >> 4}));
        }
        angle += (pi * 2.0) / static_cast<double>(spread);
        if (++position_in_circle == spread) {
            ++circle;
            position_in_circle = 0;
            spread += 2 * spread / (circle + 1);
            spread = std::min(spread, placement.count - i);
            angle += random.next_double() * pi * 2.0;
        }
    }
    return positions;
}

} // namespace

suite<"worldgen/stronghold"> stronghold_tests = [] {
    "the concentric rings place distinct candidates deterministically"_test =
        [] {
            structure::structure_data_set data;
            data.biome_tags["minecraft:stronghold_biased_to"] = {
                "minecraft:plains", "minecraft:desert"};
            structure::concentric_rings_placement placement{
                .distance = 32,
                .spread = 3,
                .count = 128,
                .preferred_biomes_tag = "minecraft:stronghold_biased_to",
            };
            const structure::structure_start_context context{
                .seed = 7,
                .data = &data,
                .min_y = -64,
                .world_height = 384,
                .sea_level = 63,
                .fixed_biome = true,
                .biome_at = [](jint, jint, jint) { return std::uint16_t{0}; },
                .biome_name = [](std::uint16_t) -> std::string_view {
                    return "minecraft:plains";
                },
            };
            const auto positions =
                structure::concentric_ring_positions(7, placement, context);
            expect(positions.size() == 128U);
            if (positions.size() != 128U) {
                return;
            }
            expect(positions ==
                   structure::concentric_ring_positions(7, placement, context));
            const auto other =
                structure::concentric_ring_positions(8, placement, context);
            expect(other.size() == positions.size());
            expect(other != positions);

            std::set<std::pair<jint, jint>> unique;
            for (const auto &position : positions) {
                unique.emplace(position.x, position.z);
            }
            expect(unique.size() == positions.size());
        };

    "the ring cache identifies structure data by content across address "
    "reuse"_test = [] {
        alignas(structure::structure_data_set)
            std::byte storage[sizeof(structure::structure_data_set)];
        structure::concentric_rings_placement placement{
            .distance = 32,
            .spread = 3,
            .count = 24,
            .preferred_biomes_tag = "minecraft:stronghold_biased_to",
        };
        const auto make_context = [](structure::structure_data_set *data,
                                     jlong seed) {
            return structure::structure_start_context{
                .seed = seed,
                .data = data,
                .min_y = -64,
                .world_height = 384,
                .sea_level = 63,
                .fixed_biome = true,
                .biome_at = [](jint, jint, jint) { return std::uint16_t{0}; },
                .biome_name = [](std::uint16_t) -> std::string_view {
                    return "minecraft:desert";
                },
            };
        };
        constexpr jlong seed = -987654321012345LL;
        auto *first = new (storage) structure::structure_data_set{};
        first->biome_tags["minecraft:stronghold_biased_to"] = {
            "minecraft:desert"};
        const auto *const first_address = first;
        const auto first_context = make_context(first, seed);
        const auto first_positions = structure::concentric_ring_positions(
            seed, placement, first_context);
        expect(std::ranges::equal(
            first_positions,
            reference_ring_positions(seed, placement, first_context)));
        std::destroy_at(first);

        // Reuse the same address for different structure data: the cache must
        // not return the previous data's ring positions.
        auto *second = new (storage) structure::structure_data_set{};
        expect(static_cast<const void *>(second) ==
               static_cast<const void *>(first_address));
        second->biome_tags["minecraft:stronghold_biased_to"] = {
            "minecraft:plains"};
        const auto second_context = make_context(second, seed);
        const auto second_reference =
            reference_ring_positions(seed, placement, second_context);
        const auto second_positions = structure::concentric_ring_positions(
            seed, placement, second_context);
        expect(std::ranges::equal(second_positions, second_reference));
        expect(!std::ranges::equal(second_positions, first_positions));
        std::destroy_at(second);

        // The original content at the same address reproduces its result.
        auto *third = new (storage) structure::structure_data_set{};
        third->biome_tags["minecraft:stronghold_biased_to"] = {
            "minecraft:desert"};
        const auto third_context = make_context(third, seed);
        const auto third_positions = structure::concentric_ring_positions(
            seed, placement, third_context);
        expect(std::ranges::equal(third_positions, first_positions));
        expect(std::ranges::equal(
            third_positions,
            reference_ring_positions(seed, placement, third_context)));
        std::destroy_at(third);

        // A different address with the same content produces the same result.
        structure::structure_data_set relocated;
        relocated.biome_tags["minecraft:stronghold_biased_to"] = {
            "minecraft:desert"};
        const auto relocated_context = make_context(&relocated, seed);
        expect(std::ranges::equal(structure::concentric_ring_positions(
                                      seed, placement, relocated_context),
                                  first_positions));
    };

    "the ring cache evicts deterministically and stays bounded"_test = [] {
        structure::structure_data_set data;
        data.biome_tags["minecraft:stronghold_biased_to"] = {
            "minecraft:desert"};
        std::size_t biome_queries = 0;
        const structure::structure_start_context context{
            .seed = 0,
            .data = &data,
            .min_y = -64,
            .world_height = 384,
            .sea_level = 63,
            .fixed_biome = true,
            .biome_at =
                [&biome_queries](jint, jint, jint) {
                    ++biome_queries;
                    return std::uint16_t{0};
                },
            .biome_name = [](std::uint16_t) -> std::string_view {
                return "minecraft:desert";
            },
        };
        auto reference_context = context;
        reference_context.biome_at = [](jint, jint, jint) {
            return std::uint16_t{0};
        };
        structure::concentric_rings_placement placement{
            .distance = 32,
            .spread = 1,
            .count = 4,
            .preferred_biomes_tag = "minecraft:stronghold_biased_to",
        };
        // Low seeds keep these keys below any positive-seeded entries the
        // cache may already hold from other tests.
        constexpr jlong base_seed = -1000000000000000000LL;
        constexpr int distinct_keys = 256;

        biome_queries = 0;
        const auto first_positions =
            structure::concentric_ring_positions(base_seed, placement, context);
        expect(biome_queries > 0U);
        const auto first_reference =
            reference_ring_positions(base_seed, placement, reference_context);
        expect(std::ranges::equal(first_positions, first_reference));

        biome_queries = 0;
        expect(std::ranges::equal(
            structure::concentric_ring_positions(base_seed, placement, context),
            first_reference));
        expect(biome_queries == 1U);

        for (int index = 1; index < distinct_keys; ++index) {
            const auto seed = base_seed + index;
            biome_queries = 0;
            const auto positions =
                structure::concentric_ring_positions(seed, placement, context);
            expect(biome_queries == 5U);
            expect(std::ranges::equal(
                positions,
                reference_ring_positions(seed, placement, reference_context)));
        }

        // The smallest keys survive; the largest inserted key was evicted.
        biome_queries = 0;
        expect(std::ranges::equal(
            structure::concentric_ring_positions(base_seed, placement, context),
            first_reference));
        expect(biome_queries == 1U);

        const auto last_seed = base_seed + distinct_keys - 1;
        biome_queries = 0;
        const auto last_positions =
            structure::concentric_ring_positions(last_seed, placement, context);
        expect(std::ranges::equal(
            last_positions,
            reference_ring_positions(last_seed, placement, reference_context)));
        expect(biome_queries == 5U);
    };

    "the ring cache bypasses entries larger than its memory bound"_test = [] {
        structure::structure_data_set data;
        data.biome_tags["minecraft:stronghold_biased_to"] = {
            "minecraft:desert"};
        std::size_t biome_queries = 0;
        const structure::structure_start_context context{
            .seed = 0,
            .data = &data,
            .min_y = -64,
            .world_height = 384,
            .sea_level = 63,
            .fixed_biome = true,
            .biome_at =
                [&biome_queries](jint, jint, jint) {
                    ++biome_queries;
                    return std::uint16_t{0};
                },
            .biome_name = [](std::uint16_t) -> std::string_view {
                return "minecraft:desert";
            },
        };
        constexpr jint oversized_count = 20000;
        static_assert(static_cast<std::size_t>(oversized_count) *
                          sizeof(chunk_pos) >
                      std::size_t{128} * 1024U);
        const structure::concentric_rings_placement placement{
            .distance = 32,
            .spread = 1,
            .count = oversized_count,
            .preferred_biomes_tag = "minecraft:stronghold_biased_to",
        };
        constexpr jlong seed = -5000000000000000000LL;

        biome_queries = 0;
        const auto first =
            structure::concentric_ring_positions(seed, placement, context);
        expect(first.size() == static_cast<std::size_t>(oversized_count));
        expect(biome_queries == static_cast<std::size_t>(oversized_count) + 1U);

        biome_queries = 0;
        const auto second =
            structure::concentric_ring_positions(seed, placement, context);
        expect(std::ranges::equal(second, first));
        expect(biome_queries == static_cast<std::size_t>(oversized_count) + 1U);
    };

    "the ring cache distinguishes fixed biomes with identical structure data"_test =
        [] {
            structure::structure_data_set data;
            data.biome_tags["minecraft:stronghold_biased_to"] = {
                "minecraft:plains"};
            constexpr jlong seed = -777777777777777LL;
            const structure::concentric_rings_placement placement{
                .distance = 32,
                .spread = 3,
                .count = 24,
                .preferred_biomes_tag = "minecraft:stronghold_biased_to",
            };
            const auto make_context = [&](std::string_view biome) {
                return structure::structure_start_context{
                    .seed = seed,
                    .data = &data,
                    .min_y = -64,
                    .world_height = 384,
                    .sea_level = 63,
                    .fixed_biome = true,
                    .biome_at = [](jint, jint,
                                   jint) { return std::uint16_t{0}; },
                    .biome_name = [biome](std::uint16_t) -> std::string_view {
                        return biome;
                    },
                };
            };
            const auto plains_context = make_context("minecraft:plains");
            const auto ocean_context = make_context("minecraft:ocean");
            const auto plains = structure::concentric_ring_positions(
                seed, placement, plains_context);
            const auto ocean = structure::concentric_ring_positions(
                seed, placement, ocean_context);
            expect(std::ranges::equal(
                plains,
                reference_ring_positions(seed, placement, plains_context)));
            expect(std::ranges::equal(
                ocean,
                reference_ring_positions(seed, placement, ocean_context)));
            expect(!std::ranges::equal(plains, ocean));
            expect(std::ranges::equal(structure::concentric_ring_positions(
                                          seed, placement, plains_context),
                                      plains));
            expect(std::ranges::equal(structure::concentric_ring_positions(
                                          seed, placement, ocean_context),
                                      ocean));
        };

    "the ring cache distinguishes sampled biome sources with identical "
    "structure data"_test = [] {
        structure::structure_data_set data;
        data.biome_tags["minecraft:stronghold_biased_to"] = {
            "minecraft:plains"};
        constexpr jlong seed = -666666666666666LL;
        const structure::concentric_rings_placement placement{
            .distance = 32,
            .spread = 2,
            .count = 12,
            .preferred_biomes_tag = "minecraft:stronghold_biased_to",
        };
        const auto make_context = [&](std::uint16_t id,
                                      std::string_view biome) {
            return structure::structure_start_context{
                .seed = seed,
                .data = &data,
                .min_y = -64,
                .world_height = 384,
                .sea_level = 63,
                .fixed_biome = false,
                .biome_at = [id](jint, jint, jint) { return id; },
                .biome_name = [biome](std::uint16_t) -> std::string_view {
                    return biome;
                },
            };
        };
        const auto plains_context = make_context(0, "minecraft:plains");
        const auto ocean_context = make_context(1, "minecraft:ocean");
        const auto plains = structure::concentric_ring_positions(
            seed, placement, plains_context);
        const auto ocean = structure::concentric_ring_positions(seed, placement,
                                                                ocean_context);
        expect(std::ranges::equal(
            plains, reference_ring_positions(seed, placement, plains_context)));
        expect(std::ranges::equal(
            ocean, reference_ring_positions(seed, placement, ocean_context)));
        expect(!std::ranges::equal(plains, ocean));
    };

    "the ring cache tracks nested biome tag changes"_test = [] {
        structure::structure_data_set data;
        data.biome_tags["minecraft:stronghold_biased_to"] = {
            "#minecraft:nested"};
        data.biome_tags["minecraft:nested"] = {"minecraft:desert"};
        constexpr jlong seed = -555555555555555LL;
        const structure::concentric_rings_placement placement{
            .distance = 32,
            .spread = 3,
            .count = 24,
            .preferred_biomes_tag = "minecraft:stronghold_biased_to",
        };
        const structure::structure_start_context context{
            .seed = seed,
            .data = &data,
            .min_y = -64,
            .world_height = 384,
            .sea_level = 63,
            .fixed_biome = true,
            .biome_at = [](jint, jint, jint) { return std::uint16_t{0}; },
            .biome_name = [](std::uint16_t) -> std::string_view {
                return "minecraft:desert";
            },
        };
        const auto first =
            structure::concentric_ring_positions(seed, placement, context);
        expect(std::ranges::equal(
            first, reference_ring_positions(seed, placement, context)));

        data.biome_tags["minecraft:nested"] = {"minecraft:plains"};
        const auto second =
            structure::concentric_ring_positions(seed, placement, context);
        expect(std::ranges::equal(
            second, reference_ring_positions(seed, placement, context)));
        expect(!std::ranges::equal(first, second));
    };

    "the ring cache matches the uncached reference across worker threads"_test =
        [] {
            structure::structure_data_set data;
            data.biome_tags["minecraft:stronghold_biased_to"] = {
                "minecraft:desert"};
            const structure::structure_start_context context{
                .seed = 0,
                .data = &data,
                .min_y = -64,
                .world_height = 384,
                .sea_level = 63,
                .fixed_biome = true,
                .biome_at = [](jint, jint, jint) { return std::uint16_t{0}; },
                .biome_name = [](std::uint16_t) -> std::string_view {
                    return "minecraft:desert";
                },
            };
            const structure::concentric_rings_placement placement{
                .distance = 32,
                .spread = 2,
                .count = 12,
                .preferred_biomes_tag = "minecraft:stronghold_biased_to",
            };
            constexpr std::size_t worker_count = 8;
            constexpr jlong base_seed = -3000000000000000000LL;
            std::array<std::vector<chunk_pos>, worker_count> references;
            std::array<std::vector<chunk_pos>, worker_count> outputs;
            for (std::size_t index = 0; index < worker_count; ++index) {
                references[index] = reference_ring_positions(
                    base_seed + static_cast<jlong>(index), placement, context);
            }
            std::vector<std::thread> workers;
            workers.reserve(worker_count);
            for (std::size_t index = 0; index < worker_count; ++index) {
                workers.emplace_back([&, index] {
                    outputs[index] = structure::concentric_ring_positions(
                        base_seed + static_cast<jlong>(index), placement,
                        context);
                });
            }
            for (auto &worker : workers) {
                worker.join();
            }
            for (std::size_t index = 0; index < worker_count; ++index) {
                expect(std::ranges::equal(outputs[index], references[index]));
            }
        };

    "a stronghold start keeps its pieces inside its bounds"_test = [] {
        const auto start =
            structure::stronghold_start(chunk_pos{.x = 0, .z = 0}, 7, -64, 63);
        expect(!start.pieces.empty());
        if (start.pieces.empty()) {
            return;
        }
        bool has_portal = false;
        for (const auto &piece : start.pieces) {
            expect(piece.bounds.min_x >= start.bounds.min_x);
            expect(piece.bounds.min_y >= start.bounds.min_y);
            expect(piece.bounds.min_z >= start.bounds.min_z);
            expect(piece.bounds.max_x <= start.bounds.max_x);
            expect(piece.bounds.max_y <= start.bounds.max_y);
            expect(piece.bounds.max_z <= start.bounds.max_z);
            has_portal = has_portal || piece.type == "minecraft:shpr";
        }
        expect(has_portal);
    };

    "the stronghold start is deterministic"_test = [] {
        const auto first =
            structure::stronghold_start(chunk_pos{.x = 0, .z = 0}, 7, -64, 63);
        const auto second =
            structure::stronghold_start(chunk_pos{.x = 0, .z = 0}, 7, -64, 63);
        expect(first.pieces.size() == second.pieces.size());
        expect(start_digest(first) == start_digest(second));
        const auto other =
            structure::stronghold_start(chunk_pos{.x = 0, .z = 0}, 8, -64, 63);
        expect(start_digest(first) != start_digest(other));
    };

    "the stronghold start matches the reference piece list"_test = [] {
        const char *region = std::getenv("REFRAIN_VANILLA_STRONGHOLD_REGION");
        const char *chunk_x_raw =
            std::getenv("REFRAIN_VANILLA_STRONGHOLD_CHUNK_X");
        const char *chunk_z_raw =
            std::getenv("REFRAIN_VANILLA_STRONGHOLD_CHUNK_Z");
        if (region == nullptr) {
            return;
        }
        if (chunk_x_raw == nullptr || chunk_z_raw == nullptr) {
            std::fprintf(stderr,
                         "skipping the stronghold piece oracle: set "
                         "REFRAIN_VANILLA_STRONGHOLD_CHUNK_X and "
                         "REFRAIN_VANILLA_STRONGHOLD_CHUNK_Z to the reference "
                         "chunk\n");
            return;
        }
        const char *seed_raw = std::getenv("REFRAIN_VANILLA_ORACLE_SEED");
        if (seed_raw == nullptr) {
            std::fprintf(stderr, "skipping the stronghold piece oracle: set "
                                 "REFRAIN_VANILLA_ORACLE_SEED to the reference "
                                 "seed\n");
            return;
        }
        const jlong seed = std::strtoll(seed_raw, nullptr, 10);
        const jint chunk_x = std::atoi(chunk_x_raw);
        const jint chunk_z = std::atoi(chunk_z_raw);
        const auto document = read_chunk(region, chunk_x, chunk_z);
        expect(document.has_value());
        if (!document) {
            return;
        }
        const auto *structures = child(document->as_compound(), "structures");
        const auto *starts = structures == nullptr
                                 ? nullptr
                                 : child(structures->as_compound(), "starts");
        const auto *start = starts == nullptr ? nullptr
                                              : child(starts->as_compound(),
                                                      "minecraft:stronghold");
        const auto *children = start == nullptr
                                   ? nullptr
                                   : child(start->as_compound(), "Children");
        const auto pieces = children == nullptr ? nullptr : children->as_list();
        expect(pieces != nullptr);
        if (pieces == nullptr) {
            return;
        }
        const auto generated = structure::stronghold_start(
            chunk_pos{.x = chunk_x, .z = chunk_z}, seed, -64, 63);
        expect(generated.pieces.size() == pieces->items.size());
        const auto count =
            std::min(generated.pieces.size(), pieces->items.size());
        for (std::size_t index = 0; index < count; ++index) {
            const auto *expected = pieces->items[index].as_compound();
            const auto *id = child(expected, "id");
            const auto *bb = child(expected, "BB");
            const auto *orientation = child(expected, "O");
            const auto *depth = child(expected, "GD");
            const auto box = bb == nullptr ? std::nullopt : bb->as_int_array();
            expect(id != nullptr && (box.has_value() && box->size() == 6U) &&
                   orientation != nullptr);
            if (id == nullptr || !(box.has_value() && box->size() == 6U) ||
                orientation == nullptr) {
                continue;
            }
            const auto &actual = generated.pieces[index];
            expect(id->as_string().value_or("") == actual.type);
            expect(orientation->as_int().value_or(-1) == actual.orientation);
            if (depth != nullptr) {
                expect(depth->as_int().value_or(-1) ==
                       actual.stronghold->gen_depth);
            }
            expect(actual.bounds.min_x == (*box)[0]);
            expect(actual.bounds.min_y == (*box)[1]);
            expect(actual.bounds.min_z == (*box)[2]);
            expect(actual.bounds.max_x == (*box)[3]);
            expect(actual.bounds.max_y == (*box)[4]);
            expect(actual.bounds.max_z == (*box)[5]);
        }
    };

    "the stronghold block helpers carve the shell and rotate doors"_test = [] {
        auto states = make_registry();
        proto_chunk chunk{states, 0, 0, -64, 384};
        chunk_region region{chunk, 0};
        const auto stone = resolve_state(states, "minecraft:stone");
        for (jint y = 39; y <= 50; ++y) {
            for (jint z = 0; z <= 15; ++z) {
                for (jint x = 0; x <= 15; ++x) {
                    (void)region.set_block_state(x, y, z, stone);
                }
            }
        }
        structure::structure_piece piece{
            .type = "minecraft:shs",
            .bounds = {.min_x = 0,
                       .min_y = 39,
                       .min_z = 1,
                       .max_x = 4,
                       .max_y = 43,
                       .max_z = 7},
            .orientation = 0, // south: mirror left/right
            .stronghold =
                structure::stronghold_piece_data{
                    .kind = structure::stronghold_piece_kind::straight,
                    .door = structure::stronghold_door::iron_door,
                },
        };
        const auto record = structure::to_piece_record(piece);
        const structure::structure_place_context place_context{
            .region = &region,
            .chunk = &chunk,
            .states = &states,
            .state =
                [&states](std::string_view key) {
                    return resolve_state(states, key);
                },
            .registry = &states,
            .seed = 1,
            .sea_level = 63,
        };
        worldgen_random random{std::make_unique<xoroshiro_random_source>(1)};
        structure::place_structure_piece(place_context, record, random);
        // Interior columns are carved to cave air; edge columns become the
        // selector's stone brick variants.
        expect(state_name(states, region.state_at(2, 41, 4)) ==
               "minecraft:cave_air");
        const auto edge = state_name(states, region.state_at(0, 39, 1));
        expect(edge == "minecraft:stone_bricks" ||
               edge == "minecraft:cracked_stone_bricks" ||
               edge == "minecraft:mossy_stone_bricks" ||
               edge == "minecraft:infested_stone_bricks");
        // The iron door is placed from a north-facing source and mirrored to
        // south, as are the two buttons.
        const auto door =
            std::string{state_name(states, region.state_at(2, 40, 1))};
        expect(door.starts_with("minecraft:iron_door"));
        expect(door.find("facing=south") != std::string::npos);
        expect(state_name(states, region.state_at(3, 41, 2)) ==
               "minecraft:stone_button[face=wall,facing=south,powered=false]");
        expect(state_name(states, region.state_at(3, 41, 0)) ==
               "minecraft:stone_button");
    };

    "the crossing container keeps the stronghold crossing table"_test = [] {
        auto states = make_registry();
        proto_chunk chunk{states, 0, 0, -64, 384};
        chunk_region region{chunk, 0};
        const auto stone = resolve_state(states, "minecraft:stone");
        for (jint y = 38; y <= 46; ++y) {
            for (jint z = 0; z <= 10; ++z) {
                for (jint x = 0; x <= 10; ++x) {
                    (void)region.set_block_state(x, y, z, stone);
                }
            }
        }
        structure::structure_piece piece{
            .type = "minecraft:shrc",
            .bounds = {.min_x = 0,
                       .min_y = 39,
                       .min_z = 0,
                       .max_x = 10,
                       .max_y = 45,
                       .max_z = 10},
            .orientation = 0, // south
            .stronghold =
                structure::stronghold_piece_data{
                    .kind = structure::stronghold_piece_kind::room_crossing,
                    .door = structure::stronghold_door::opening,
                    .variant = 2,
                },
        };
        const auto record = structure::to_piece_record(piece);
        const structure::structure_place_context place_context{
            .region = &region,
            .chunk = &chunk,
            .states = &states,
            .state =
                [&states](std::string_view key) {
                    return resolve_state(states, key);
                },
            .registry = &states,
            .seed = 1,
            .sea_level = 63,
        };
        worldgen_random random{std::make_unique<legacy_random_source>(1)};
        structure::place_structure_piece(place_context, record, random);
        // The room crossing's third design writes its container at local
        // (3, 4, 8); the id is the built-in crossing constant.
        const auto *entity =
            chunk.block_entity_at(block_pos{.x = 3, .y = 43, .z = 8});
        expect(entity != nullptr);
        if (entity == nullptr) {
            return;
        }
        const auto table = entity->find("LootTable");
        expect(table != entity->end());
        if (table != entity->end()) {
            expect(table->second.as_string().value_or("") ==
                   "minecraft:chests/stronghold_crossing");
        }
        expect(entity->find("LootTableSeed") != entity->end());
    };
};
