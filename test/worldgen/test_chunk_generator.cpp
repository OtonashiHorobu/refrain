// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// The full-chunk generator against reference worlds and against itself. The
// reference cases are opt-in and read the same environment as the full-stage
// oracle; the deterministic cases run from the content snapshot in this
// repository.

#include <refrain/core/io.hpp>
#include <refrain/data/nbt.hpp>
#include <refrain/worldgen/chunk/block_state_registry.hpp>
#include <refrain/worldgen/chunk/chunk_region.hpp>
#include <refrain/worldgen/chunk/proto_chunk.hpp>
#include <refrain/worldgen/chunk_generator.hpp>
#include <refrain/worldgen/dimension.hpp>

#include "support/vanilla_data.hpp"
#include "worldgen/full_stage_support.hpp"

#include <boost/ut.hpp>

#include <iostream>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace boost::ut;
using namespace refrain;
using namespace refrain::worldgen;
using namespace refrain::worldgen::test_support;

auto source_data_root() -> std::string {
    return refrain::test_support::vanilla_data_root();
}

auto environment(std::string_view name) -> const char * {
    const std::string key{name};
    return std::getenv(key.c_str());
}

auto integer_environment(std::string_view name, jint fallback) -> jint {
    const auto *value = environment(name);
    return value == nullptr ? fallback : std::atoi(value);
}

auto long_environment(std::string_view name, jlong fallback) -> jlong {
    const auto *value = environment(name);
    return value == nullptr ? fallback : std::strtoll(value, nullptr, 10);
}

auto string_environment(std::string_view name, std::string fallback)
    -> std::string {
    const auto *value = environment(name);
    return value == nullptr ? std::move(fallback) : std::string{value};
}

auto dimension_environment(std::string_view name) -> dimension_kind {
    const auto *value = environment(name);
    if (value == nullptr) {
        return dimension_kind::overworld;
    }
    const std::string_view text{value};
    if (text == "the_nether") {
        return dimension_kind::nether;
    }
    if (text == "the_end") {
        return dimension_kind::end;
    }
    return dimension_kind::overworld;
}

auto same_structures(const proto_chunk &left, const proto_chunk &right) -> bool;

auto same_chunk(const proto_chunk &left, const proto_chunk &right,
                bool compare_status = true) -> bool {
    if (left.min_y() != right.min_y() || left.height() != right.height() ||
        left.chunk_x() != right.chunk_x() ||
        left.chunk_z() != right.chunk_z() ||
        (compare_status && left.status() != right.status())) {
        return false;
    }
    for (jint y = left.min_y(); y < left.min_y() + left.height(); ++y) {
        for (jint z = 0; z < 16; ++z) {
            for (jint x = 0; x < 16; ++x) {
                const auto left_name =
                    left.table().name(left.state_at(x, y, z));
                const auto right_name =
                    right.table().name(right.state_at(x, y, z));
                if (left_name != right_name) {
                    std::fprintf(
                        stderr,
                        "chunk (%d,%d) block (%d,%d,%d): %s[%u] vs %s[%u] "
                        "left_air=%s right_air=%s\n",
                        static_cast<int>(left.chunk_x()),
                        static_cast<int>(left.chunk_z()), static_cast<int>(x),
                        static_cast<int>(y), static_cast<int>(z),
                        std::string{left_name}.c_str(),
                        static_cast<unsigned>(left.state_at(x, y, z)),
                        std::string{right_name}.c_str(),
                        static_cast<unsigned>(right.state_at(x, y, z)),
                        std::string{left.table().name(left.table().air())}
                            .c_str(),
                        std::string{right.table().name(right.table().air())}
                            .c_str());
                    return false;
                }
            }
        }
    }
    for (const auto kind :
         {heightmap_kind::world_surface, heightmap_kind::ocean_floor,
          heightmap_kind::motion_blocking,
          heightmap_kind::motion_blocking_no_leaves}) {
        for (jint z = 0; z < 16; ++z) {
            for (jint x = 0; x < 16; ++x) {
                if (left.first_available(kind, x, z) !=
                    right.first_available(kind, x, z)) {
                    std::fprintf(
                        stderr, "chunk (%d,%d) heightmap (%d,%d): %d vs %d\n",
                        static_cast<int>(left.chunk_x()),
                        static_cast<int>(left.chunk_z()), static_cast<int>(x),
                        static_cast<int>(z),
                        static_cast<int>(left.first_available(kind, x, z)),
                        static_cast<int>(right.first_available(kind, x, z)));
                    return false;
                }
            }
        }
    }
    return same_structures(left, right);
}

/// Counts block-name differences without printing. A test that expects two
/// chunks to differ uses this instead of the equality helper, whose diagnostic
/// is meant for unexpected differences.
auto block_difference_count(const proto_chunk &left, const proto_chunk &right)
    -> std::size_t {
    if (left.min_y() != right.min_y() || left.height() != right.height()) {
        return 1;
    }
    std::size_t count = 0;
    for (jint y = left.min_y(); y < left.min_y() + left.height(); ++y) {
        for (jint z = 0; z < 16; ++z) {
            for (jint x = 0; x < 16; ++x) {
                if (left.table().name(left.state_at(x, y, z)) !=
                    right.table().name(right.state_at(x, y, z))) {
                    ++count;
                }
            }
        }
    }
    return count;
}

/// The structure records are part of the output even though they do not
/// change the block grid; compare the fields a batch must reproduce.
auto same_structures(const proto_chunk &left, const proto_chunk &right)
    -> bool {
    const auto &left_starts = left.structure_starts();
    const auto &right_starts = right.structure_starts();
    if (left_starts.size() != right_starts.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left_starts.size(); ++index) {
        const auto &a = left_starts[index];
        const auto &b = right_starts[index];
        if (a.structure != b.structure || a.step != b.step ||
            a.chunk_x != b.chunk_x || a.chunk_z != b.chunk_z ||
            a.min_x != b.min_x || a.min_y != b.min_y || a.min_z != b.min_z ||
            a.max_x != b.max_x || a.max_y != b.max_y || a.max_z != b.max_z ||
            a.pieces.size() != b.pieces.size()) {
            return false;
        }
        for (std::size_t piece = 0; piece < a.pieces.size(); ++piece) {
            const auto &left_piece = a.pieces[piece];
            const auto &right_piece = b.pieces[piece];
            if (left_piece.type != right_piece.type ||
                left_piece.min_x != right_piece.min_x ||
                left_piece.min_y != right_piece.min_y ||
                left_piece.min_z != right_piece.min_z ||
                left_piece.max_x != right_piece.max_x ||
                left_piece.max_y != right_piece.max_y ||
                left_piece.max_z != right_piece.max_z ||
                left_piece.template_id != right_piece.template_id ||
                left_piece.orientation != right_piece.orientation) {
                return false;
            }
        }
    }
    const auto &left_references = left.structure_references();
    const auto &right_references = right.structure_references();
    if (left_references.size() != right_references.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left_references.size(); ++index) {
        const auto &a = left_references[index];
        const auto &b = right_references[index];
        if (a.structure != b.structure || a.chunk_x != b.chunk_x ||
            a.chunk_z != b.chunk_z || a.count != b.count) {
            return false;
        }
    }
    return true;
}

struct reference_data {
    data::nbt::value document{};
    decoded reference{};
};

auto read_reference(std::string_view region_path, jint chunk_x, jint chunk_z,
                    std::string_view data_root,
                    const dimension_profile &profile)
    -> std::optional<reference_data> {
    const auto region = core::io::read_file(region_path);
    expect(region.has_value()) << (region ? "" : region.error().message);
    if (!region) {
        return std::nullopt;
    }
    const auto payload = chunk_payload(*region, chunk_x, chunk_z);
    expect(payload.has_value());
    if (!payload) {
        return std::nullopt;
    }
    const auto document =
        data::nbt::read(*payload, data::nbt::compression::zlib);
    expect(document.has_value()) << (document ? "" : document.error().message);
    if (!document) {
        return std::nullopt;
    }
    const auto block_tags = load_block_tags(data_root);
    expect(block_tags.has_value())
        << (block_tags ? "" : block_tags.error().message);
    if (!block_tags) {
        return std::nullopt;
    }
    const auto resolve_tag_names = [&](std::string_view tag_name) {
        std::set<std::string> names;
        if (!block_tags->has(tag_name)) {
            return names;
        }
        auto resolved = block_tags->resolve(tag_name);
        expect(resolved.has_value());
        if (resolved) {
            names.insert(resolved->begin(), resolved->end());
        }
        return names;
    };
    const auto motion =
        resolve_tag_names("minecraft:blocks_motion_in_heightmap");
    const auto motion_no_leaves =
        resolve_tag_names("minecraft:blocks_motion_in_heightmap_no_leaves");
    auto reference = decode(*document, motion, motion_no_leaves, profile.min_y,
                            profile.height);
    expect(reference.has_value());
    if (!reference) {
        return std::nullopt;
    }
    reference_data result;
    result.document = std::move(*document);
    result.reference = std::move(*reference);
    return result;
}

/// Compares every loot container the reference document stores against the
/// generated chunk: table id and seed. Returns [checked, mismatches].
auto compare_loot_containers(const data::nbt::value &document,
                             const proto_chunk &chunk)
    -> std::pair<std::size_t, std::size_t> {
    std::size_t checked = 0;
    std::size_t mismatches = 0;
    const auto *block_entities =
        child(document.as_compound(), "block_entities");
    if (block_entities == nullptr || block_entities->as_list() == nullptr) {
        return {0, 0};
    }
    for (const auto &entry : block_entities->as_list()->items) {
        const auto *entity = entry.as_compound();
        const auto *table = child(entity, "LootTable");
        if (table == nullptr) {
            continue;
        }
        const auto *x = child(entity, "x");
        const auto *y = child(entity, "y");
        const auto *z = child(entity, "z");
        if (x == nullptr || y == nullptr || z == nullptr) {
            continue;
        }
        const auto world_x = x->as_int();
        const auto world_y = y->as_int();
        const auto world_z = z->as_int();
        if (!world_x || !world_y || !world_z) {
            continue;
        }
        const block_pos position{
            .x = *world_x & 15, .y = *world_y, .z = *world_z & 15};
        if (position.y < chunk.min_y() ||
            position.y >= chunk.min_y() + chunk.height()) {
            continue;
        }
        ++checked;
        const auto *placed = chunk.block_entity_at(position);
        const auto *placed_table =
            placed == nullptr ? nullptr : child(placed, "LootTable");
        const auto *placed_seed =
            placed == nullptr ? nullptr : child(placed, "LootTableSeed");
        const auto *reference_seed = child(entity, "LootTableSeed");
        const bool table_matches =
            placed_table != nullptr &&
            placed_table->as_string() == table->as_string();
        bool seed_matches = false;
        if (reference_seed == nullptr) {
            seed_matches = placed_seed == nullptr;
        } else {
            seed_matches = placed_seed != nullptr &&
                           placed_seed->as_long() == reference_seed->as_long();
        }
        if (!table_matches || !seed_matches) {
            ++mismatches;
            if (mismatches <= 8) {
                std::fprintf(
                    stderr,
                    "loot container (%d,%d,%d): got %s want %s, seed %lld vs "
                    "%lld\n",
                    static_cast<int>(*world_x), static_cast<int>(*world_y),
                    static_cast<int>(*world_z),
                    placed_table == nullptr
                        ? "<none>"
                        : std::string{placed_table->as_string().value_or("")}
                              .c_str(),
                    std::string{table->as_string().value_or("")}.c_str(),
                    static_cast<long long>(
                        placed_seed == nullptr
                            ? 0
                            : placed_seed->as_long().value_or(0)),
                    static_cast<long long>(
                        reference_seed == nullptr
                            ? 0
                            : reference_seed->as_long().value_or(0)));
            }
        }
    }
    return {checked, mismatches};
}

/// Compares one opt-in reference chunk. `prefix` names the environment group:
/// `<prefix>_REGION`, `_CHUNK_X`, `_CHUNK_Z`, `_SEED`, `_BIOME`, `_DIMENSION`.
void run_reference_case(std::string_view prefix) {
    const std::string region_key = std::string{prefix} + "_REGION";
    const char *region_path = environment(region_key);
    const char *data_root = environment("REFRAIN_VANILLA_WORLDGEN");
    const char *templates_root = environment("REFRAIN_VANILLA_STRUCTURES");
    if (region_path == nullptr || data_root == nullptr ||
        templates_root == nullptr) {
        // The reference world is an opt-in oracle; make the skip visible so a
        // green run does not read as conformance evidence.
        std::clog << "worldgen: reference oracle skipped; set " << region_key
                  << ", REFRAIN_VANILLA_WORLDGEN and "
                     "REFRAIN_VANILLA_STRUCTURES to run it\n";
        return;
    }
    const jint chunk_x =
        integer_environment(std::string{prefix} + "_CHUNK_X", 0);
    const jint chunk_z =
        integer_environment(std::string{prefix} + "_CHUNK_Z", 0);
    const jlong seed =
        long_environment(std::string{prefix} + "_SEED", jlong{1});
    const auto biome =
        string_environment(std::string{prefix} + "_BIOME", "minecraft:plains");
    const auto dimension =
        dimension_environment(std::string{prefix} + "_DIMENSION");
    const auto &profile = dimension_profile_for(dimension);

    const auto reference =
        read_reference(region_path, chunk_x, chunk_z, data_root, profile);
    expect(reference.has_value());
    if (!reference) {
        return;
    }

    std::vector<std::string> structure_sets;
    if (const auto *set = environment(std::string{prefix} + "_STRUCTURE_SET");
        set != nullptr) {
        structure_sets.emplace_back(set);
    }

    auto generator = chunk_generator::create(chunk_generator_config{
        .data_root = data_root,
        .templates_root = templates_root,
        .seed = seed,
        .kind = dimension,
        .fixed_biome = biome,
        .target = generation_target::full,
        .structure_sets = std::move(structure_sets),
        .reference_world = true,
    });
    expect(generator.has_value())
        << (generator ? "" : generator.error().message);
    if (!generator) {
        return;
    }
    const auto chunk =
        (*generator)->generate(chunk_pos{.x = chunk_x, .z = chunk_z});
    expect(chunk.has_value()) << (chunk ? "" : chunk.error().message);
    if (!chunk) {
        return;
    }
    const auto comparison =
        compare_chunks(**chunk, reference->reference, reference->document,
                       profile.min_y, profile.height);
    std::fprintf(stderr,
                 "chunk-generator %.*s: %zu block mismatches, %d heightmap "
                 "mismatches\n",
                 static_cast<int>(prefix.size()), prefix.data(),
                 comparison.block_mismatches, comparison.heightmap_mismatches);
    expect(comparison.block_mismatches == 0)
        << "block mismatches: " << comparison.block_mismatches;
    expect(comparison.heightmap_mismatches == 0)
        << "heightmap mismatches: " << comparison.heightmap_mismatches;
}

/// Compares a nether reference chunk whose fixed biome keeps its real carvers
/// and the real material rule. The reference world disables features and
/// structures, so the runtime runs the terrain target. Every input comes from
/// the environment: `REFRAIN_NETHER_CARVER_REGION`, `_CHUNK_X`, `_CHUNK_Z`,
/// `_SEED` and `_BIOME`.
void run_carver_reference_case() {
    const char *region_path = environment("REFRAIN_NETHER_CARVER_REGION");
    const char *data_root = environment("REFRAIN_VANILLA_WORLDGEN");
    const char *chunk_x_raw = environment("REFRAIN_NETHER_CARVER_CHUNK_X");
    const char *chunk_z_raw = environment("REFRAIN_NETHER_CARVER_CHUNK_Z");
    const char *seed_raw = environment("REFRAIN_NETHER_CARVER_SEED");
    const char *biome_raw = environment("REFRAIN_NETHER_CARVER_BIOME");
    if (region_path == nullptr || data_root == nullptr ||
        chunk_x_raw == nullptr || chunk_z_raw == nullptr ||
        seed_raw == nullptr || biome_raw == nullptr) {
        return;
    }
    const jint chunk_x = std::atoi(chunk_x_raw);
    const jint chunk_z = std::atoi(chunk_z_raw);
    const jlong seed = std::strtoll(seed_raw, nullptr, 10);
    const std::string biome{biome_raw};
    const auto &profile = dimension_profile_for(dimension_kind::nether);

    const auto reference =
        read_reference(region_path, chunk_x, chunk_z, data_root, profile);
    expect(reference.has_value());
    if (!reference) {
        return;
    }

    auto generator = chunk_generator::create(chunk_generator_config{
        .data_root = data_root,
        .templates_root = "",
        .seed = seed,
        .kind = dimension_kind::nether,
        .fixed_biome = biome,
        .target = generation_target::terrain,
        .structure_sets = {},
        .reference_world = true,
        .reference_carvers = true,
    });
    expect(generator.has_value())
        << (generator ? "" : generator.error().message);
    if (!generator) {
        return;
    }
    const auto chunk =
        (*generator)->generate(chunk_pos{.x = chunk_x, .z = chunk_z});
    expect(chunk.has_value()) << (chunk ? "" : chunk.error().message);
    if (!chunk) {
        return;
    }
    const auto comparison =
        compare_chunks(**chunk, reference->reference, reference->document,
                       profile.min_y, profile.height);
    std::fprintf(stderr,
                 "nether-carver: %zu block mismatches, %d heightmap "
                 "mismatches\n",
                 comparison.block_mismatches, comparison.heightmap_mismatches);
    expect(comparison.block_mismatches == 0)
        << "block mismatches: " << comparison.block_mismatches;
    expect(comparison.heightmap_mismatches == 0)
        << "heightmap mismatches: " << comparison.heightmap_mismatches;
}

auto make_terrain_generator(generation_target target,
                            std::vector<std::string> structure_sets)
    -> std::unique_ptr<chunk_generator> {
    if (!refrain::test_support::vanilla_data().available) {
        return nullptr;
    }
    auto created = chunk_generator::create(chunk_generator_config{
        .data_root = source_data_root(),
        .templates_root = "",
        .seed = 12345,
        .kind = dimension_kind::end,
        .fixed_biome = "minecraft:end_barrens",
        .target = target,
        .structure_sets = std::move(structure_sets),
        .reference_world = false,
    });
    expect(created.has_value()) << (created ? "" : created.error().message);
    return created ? std::move(*created) : nullptr;
}

/// Resolves the datapack root and the template root a tiled generation case
/// needs. The templates are extracted beside the datapack by
/// `scripts/fetch-content.sh`; a checkout that never staged them reports the
/// skip with the variable that points at them.
auto tiled_content_roots(std::string &data_root, std::string &templates_root)
    -> bool {
    if (const char *override = environment("REFRAIN_VANILLA_WORLDGEN")) {
        data_root = override;
    } else {
        const auto snapshot = refrain::test_support::vanilla_data();
        if (!snapshot.available) {
            return false;
        }
        data_root = snapshot.path;
    }
    const char *templates = environment("REFRAIN_VANILLA_STRUCTURES");
    if (templates == nullptr) {
        std::clog << "worldgen: tiled feature-pool regression skipped; set "
                     "REFRAIN_VANILLA_STRUCTURES to the extracted template "
                     "root\n";
        return false;
    }
    templates_root = templates;
    return true;
}

/// Hashes block states, biome cells and the four final heightmaps of one
/// generated column.
auto tiled_chunk_digest(const proto_chunk &chunk,
                        const std::vector<std::string> &biome_names)
    -> std::uint64_t {
    const auto mix = [](std::uint64_t hash, std::uint64_t value) {
        constexpr std::uint64_t multiplier = 1099511628211ULL;
        for (unsigned shift = 0; shift < 64; shift += 8) {
            hash ^= (value >> shift) & 0xFFU;
            hash *= multiplier;
        }
        return hash;
    };
    const auto mix_bytes = [](std::uint64_t hash, std::string_view text) {
        constexpr std::uint64_t multiplier = 1099511628211ULL;
        for (const char character : text) {
            hash ^= static_cast<unsigned char>(character);
            hash *= multiplier;
        }
        return hash;
    };
    auto hash = std::uint64_t{0xcbf29ce484222325ULL};
    hash = mix(hash, static_cast<std::uint64_t>(chunk.chunk_x()));
    hash = mix(hash, static_cast<std::uint64_t>(chunk.chunk_z()));
    for (jint y = chunk.min_y(); y < chunk.min_y() + chunk.height(); ++y) {
        for (jint z = 0; z < 16; ++z) {
            for (jint x = 0; x < 16; ++x) {
                hash = mix_bytes(hash,
                                 chunk.table().name(chunk.state_at(x, y, z)));
            }
        }
    }
    for (jint y = chunk.min_y(); y < chunk.min_y() + chunk.height(); y += 4) {
        for (jint z = 0; z < 16; z += 4) {
            for (jint x = 0; x < 16; x += 4) {
                const auto id = chunk.biome_at(x, y, z);
                if (static_cast<std::size_t>(id) < biome_names.size()) {
                    hash = mix_bytes(hash, biome_names[id]);
                } else {
                    hash = mix(hash, id);
                }
            }
        }
    }
    for (const auto kind :
         {heightmap_kind::world_surface, heightmap_kind::ocean_floor,
          heightmap_kind::motion_blocking,
          heightmap_kind::motion_blocking_no_leaves}) {
        for (jint z = 0; z < 16; ++z) {
            for (jint x = 0; x < 16; ++x) {
                hash = mix(hash, static_cast<std::uint64_t>(
                                     chunk.first_available(kind, x, z)));
            }
        }
    }
    return hash;
}

/// The tiled generator places structure pieces for the decorated chunks of a
/// tile. A snowy village in chunk (2, 0) of seed 368560065 has
/// `feature_pool_element` pieces that place `minecraft:block_pile` features;
/// a feature placer that runs an element without binding the receiving chunk
/// dereferences the missing chunk instead of placing. One tile of edge 1 keeps
/// the case bounded while covering the placement.
void run_tile_feature_pool_case() {
    std::string data_root{};
    std::string templates_root{};
    if (!tiled_content_roots(data_root, templates_root)) {
        return;
    }
    auto created = chunk_generator::create(chunk_generator_config{
        .data_root = data_root,
        .templates_root = templates_root,
        .seed = 368560065,
        .kind = dimension_kind::overworld,
        .target = generation_target::full,
        .tile_size = 1,
    });
    expect(created.has_value()) << (created ? "" : created.error().message);
    if (!created) {
        return;
    }
    const auto generated =
        (*created)->generate_area_tiled(chunk_pos{.x = 2, .z = 0}, 1, 1, 1);
    expect(generated.has_value())
        << (generated ? "" : generated.error().message);
    if (!generated) {
        return;
    }
    expect(generated->size() == 1);
    if (generated->size() != 1) {
        return;
    }
    expect((*generated)[0] != nullptr);
    if ((*generated)[0] == nullptr) {
        return;
    }
    // Frozen with the village placement bound to its receiving chunk; the
    // digest moves only when the generated tile changes on purpose.
    constexpr std::uint64_t expected_digest = 0xafc7690fd97349c2ULL;
    const auto digest =
        tiled_chunk_digest(*(*generated)[0], (*created)->biome_names());
    if (digest != expected_digest) {
        std::fprintf(stderr,
                     "tile regression: chunk (2, 0) digest %016llx, expected "
                     "%016llx\n",
                     static_cast<unsigned long long>(digest),
                     static_cast<unsigned long long>(expected_digest));
    }
    expect(digest == expected_digest);
}

/// A bounded no-crash sweep over seeds through the same tiled structure-piece
/// path. Only the village structure set runs so each case stays a couple of
/// seconds. The pinned case above covers the feature-pool element that made
/// this path crash; the sweep guards the path against a regression that does
/// not depend on a village reaching the tested tile.
void run_tile_structure_sweep() {
    std::string data_root{};
    std::string templates_root{};
    if (!tiled_content_roots(data_root, templates_root)) {
        return;
    }
    for (const jlong seed : {jlong{368560065}, jlong{1}, jlong{12345}}) {
        auto created = chunk_generator::create(chunk_generator_config{
            .data_root = data_root,
            .templates_root = templates_root,
            .seed = seed,
            .kind = dimension_kind::overworld,
            .target = generation_target::full,
            .structure_sets = {"minecraft:villages"},
            .tile_size = 1,
        });
        expect(created.has_value()) << (created ? "" : created.error().message);
        if (!created) {
            return;
        }
        const auto generated =
            (*created)->generate_area_tiled(chunk_pos{.x = 2, .z = 0}, 1, 1, 1);
        expect(generated.has_value())
            << (generated ? "" : generated.error().message);
        expect(generated.has_value() && generated->size() == 1 &&
               (*generated)[0] != nullptr);
    }
}

} // namespace

suite<"worldgen/chunk-generator"> chunk_generator_tests = [] {
    "the runtime service reproduces the reference full-stage chunk"_test = [] {
        run_reference_case("REFRAIN_FULL_STAGE");
    };

    "the runtime service reproduces a reference mansion chunk"_test = [] {
        run_reference_case("REFRAIN_RUNTIME_MANSION");
    };

    "the runtime service reproduces a reference stronghold chunk"_test = [] {
        run_reference_case("REFRAIN_RUNTIME_STRONGHOLD");
    };

    "the runtime service reproduces reference stronghold containers"_test = [] {
        const char *region = environment("REFRAIN_RUNTIME_STRONGHOLD_REGION");
        const char *data_root = environment("REFRAIN_VANILLA_WORLDGEN");
        const char *templates_root = environment("REFRAIN_VANILLA_STRUCTURES");
        if (region == nullptr || data_root == nullptr ||
            templates_root == nullptr) {
            return;
        }
        // Chunk (105, 51) of the stronghold-only reference world holds a
        // library container, so the comparison has a loot table id and seed to
        // check. The start lives in chunk (108, 51), which holds none.
        const jint chunk_x =
            integer_environment("REFRAIN_RUNTIME_STRONGHOLD_CHUNK_X", 105);
        const jint chunk_z =
            integer_environment("REFRAIN_RUNTIME_STRONGHOLD_CHUNK_Z", 51);
        const jlong seed =
            long_environment("REFRAIN_RUNTIME_STRONGHOLD_SEED", 1);
        const auto biome = string_environment(
            "REFRAIN_RUNTIME_STRONGHOLD_BIOME", "minecraft:plains");
        const auto dimension =
            dimension_environment("REFRAIN_RUNTIME_STRONGHOLD_DIMENSION");
        const auto &profile = dimension_profile_for(dimension);
        const auto reference =
            read_reference(region, chunk_x, chunk_z, data_root, profile);
        expect(reference.has_value());
        if (!reference) {
            return;
        }
        std::vector<std::string> structure_sets;
        if (const auto *set =
                environment("REFRAIN_RUNTIME_STRONGHOLD_STRUCTURE_SET");
            set != nullptr) {
            structure_sets.emplace_back(set);
        }
        auto generator = chunk_generator::create(chunk_generator_config{
            .data_root = data_root,
            .templates_root = templates_root,
            .seed = seed,
            .kind = dimension,
            .fixed_biome = biome,
            .target = generation_target::full,
            .structure_sets = std::move(structure_sets),
            .reference_world = true,
        });
        expect(generator.has_value())
            << (generator ? "" : generator.error().message);
        if (!generator) {
            return;
        }
        const auto chunk =
            (*generator)->generate(chunk_pos{.x = chunk_x, .z = chunk_z});
        expect(chunk.has_value()) << (chunk ? "" : chunk.error().message);
        if (!chunk) {
            return;
        }
        const auto [checked, mismatches] =
            compare_loot_containers(reference->document, **chunk);
        expect(checked > 0)
            << "no reference container in the compared stronghold chunk";
        expect(mismatches == 0);
    };

    "the runtime service reproduces a reference nether carver chunk"_test = [] {
        run_carver_reference_case();
    };

    "the carver reference mode keeps the dimension terrain stages"_test = [] {
        if (!refrain::test_support::vanilla_data().available) {
            return;
        }
        const auto create_nether = [](bool reference_world,
                                      bool reference_carvers) {
            return chunk_generator::create(chunk_generator_config{
                .data_root = source_data_root(),
                .templates_root = "",
                .seed = 1,
                .kind = dimension_kind::nether,
                .fixed_biome = "minecraft:nether_wastes",
                .target = generation_target::terrain,
                .structure_sets = {},
                .reference_world = reference_world,
                .reference_carvers = reference_carvers,
            });
        };
        auto production = create_nether(false, false);
        auto reference = create_nether(true, true);
        auto stripped = create_nether(true, false);
        expect(production.has_value())
            << (production ? "" : production.error().message);
        expect(reference.has_value())
            << (reference ? "" : reference.error().message);
        expect(stripped.has_value())
            << (stripped ? "" : stripped.error().message);
        if (!production || !reference || !stripped) {
            return;
        }
        const chunk_pos position{.x = 0, .z = 0};
        const auto a = (*production)->generate(position);
        const auto b = (*reference)->generate(position);
        const auto c = (*stripped)->generate(position);
        expect(a.has_value()) << (a ? "" : a.error().message);
        expect(b.has_value()) << (b ? "" : b.error().message);
        expect(c.has_value()) << (c ? "" : c.error().message);
        if (!a || !b || !c) {
            return;
        }
        expect(same_chunk(**a, **b))
            << "the carver reference mode differs from production";
        expect(block_difference_count(**a, **c) > 0)
            << "the stripped reference world still ran the terrain stages";
    };

    "serial and parallel batches produce identical chunks"_test = [] {
        auto generator = make_terrain_generator(generation_target::features,
                                                {"oracle:no_structure_set"});
        if (generator == nullptr) {
            return;
        }
        const std::array<chunk_pos, 4> positions{{
            {0, 0},
            {1, 0},
            {0, 1},
            {2, 2},
        }};
        const auto serial = generator->generate_batch(positions, 1);
        expect(serial.has_value()) << (serial ? "" : serial.error().message);
        if (!serial) {
            return;
        }
        expect(serial->size() == positions.size());
        const auto parallel = generator->generate_batch(positions, 3);
        expect(parallel.has_value())
            << (parallel ? "" : parallel.error().message);
        if (!parallel) {
            return;
        }
        expect(parallel->size() == positions.size());
        for (std::size_t index = 0; index < positions.size(); ++index) {
            expect((*serial)[index] != nullptr);
            expect((*parallel)[index] != nullptr);
            if ((*serial)[index] != nullptr && (*parallel)[index] != nullptr) {
                expect(same_chunk(*(*serial)[index], *(*parallel)[index]))
                    << "chunk differs between serial and parallel generation";
            }
        }
        const auto area =
            generator->generate_area(chunk_pos{.x = 0, .z = 0}, 2, 2, 2);
        expect(area.has_value()) << (area ? "" : area.error().message);
        if (area) {
            const std::array<chunk_pos, 4> area_positions{{
                {0, 0},
                {0, 1},
                {1, 0},
                {1, 1},
            }};
            for (std::size_t index = 0; index < area_positions.size();
                 ++index) {
                expect((*area)[index] != nullptr);
                if ((*area)[index] == nullptr) {
                    continue;
                }
                expect((*area)[index]->chunk_x() == area_positions[index].x);
                expect((*area)[index]->chunk_z() == area_positions[index].z);
            }
        }
    };

    "serial and parallel batches agree on structure chunks"_test = [] {
        if (!refrain::test_support::vanilla_data().available) {
            return;
        }
        auto created = chunk_generator::create(chunk_generator_config{
            .data_root = source_data_root(),
            .templates_root = "",
            .seed = 1,
            .kind = dimension_kind::overworld,
            .fixed_biome = "minecraft:plains",
            .target = generation_target::full,
            .structure_sets = {"minecraft:mineshafts"},
            .reference_world = true,
        });
        expect(created.has_value()) << (created ? "" : created.error().message);
        if (!created) {
            return;
        }
        auto generator = std::move(*created);
        const std::array<chunk_pos, 3> positions{{
            {-4, 0},
            {-3, 0},
            {-4, 1},
        }};
        const auto serial = generator->generate_batch(positions, 1);
        expect(serial.has_value()) << (serial ? "" : serial.error().message);
        if (!serial) {
            return;
        }
        const auto parallel = generator->generate_batch(positions, 3);
        expect(parallel.has_value())
            << (parallel ? "" : parallel.error().message);
        if (!parallel) {
            return;
        }
        for (std::size_t index = 0; index < positions.size(); ++index) {
            expect((*serial)[index] != nullptr);
            expect((*parallel)[index] != nullptr);
            if ((*serial)[index] != nullptr && (*parallel)[index] != nullptr) {
                expect(same_chunk(*(*serial)[index], *(*parallel)[index]));
            }
        }
        expect(!(*serial)[0]->structure_starts().empty());
    };

    boost::ut::tag("slow") /
        "full batches are identical across repeats and workers"_test = [] {
        if (!refrain::test_support::vanilla_data().available) {
            return;
        }
        auto created = chunk_generator::create(chunk_generator_config{
            .data_root = source_data_root(),
            .templates_root = "",
            .seed = 7,
            .kind = dimension_kind::end,
            .fixed_biome = "minecraft:end_barrens",
            .target = generation_target::full,
            .structure_sets = {},
            .reference_world = false,
        });
        expect(created.has_value()) << (created ? "" : created.error().message);
        if (!created) {
            return;
        }
        auto generator = std::move(*created);
        const chunk_pos origin{.x = 0, .z = 0};
        // The first call fills the start-probe caches, the second reuses them,
        // and the parallel call uses one cache per worker.
        const auto cold = generator->generate_area(origin, 4, 2, 1);
        expect(cold.has_value()) << (cold ? "" : cold.error().message);
        if (!cold) {
            return;
        }
        const auto warm = generator->generate_area(origin, 4, 2, 1);
        expect(warm.has_value()) << (warm ? "" : warm.error().message);
        if (!warm) {
            return;
        }
        const auto parallel = generator->generate_area(origin, 4, 2, 4);
        expect(parallel.has_value())
            << (parallel ? "" : parallel.error().message);
        if (!parallel) {
            return;
        }
        expect(warm->size() == cold->size());
        expect(parallel->size() == cold->size());
        for (std::size_t index = 0;
             index < std::min(cold->size(), warm->size()); ++index) {
            expect((*cold)[index] != nullptr);
            expect((*warm)[index] != nullptr);
            if ((*cold)[index] != nullptr && (*warm)[index] != nullptr) {
                expect(same_chunk(*(*cold)[index], *(*warm)[index]))
                    << "a repeated batch changed the chunk";
            }
        }
        for (std::size_t index = 0;
             index < std::min(cold->size(), parallel->size()); ++index) {
            expect((*parallel)[index] != nullptr);
            if ((*cold)[index] != nullptr && (*parallel)[index] != nullptr) {
                expect(same_chunk(*(*cold)[index], *(*parallel)[index]))
                    << "serial and parallel batches disagree";
            }
        }

        // Jigsaw pools are shared by the workers, so generate a village
        // neighbourhood in parallel as well.
        auto village = chunk_generator::create(chunk_generator_config{
            .data_root = source_data_root(),
            .templates_root = "",
            .seed = 11,
            .kind = dimension_kind::overworld,
            .fixed_biome = "minecraft:plains",
            .target = generation_target::full,
            .structure_sets = {"minecraft:villages"},
            .reference_world = true,
        });
        expect(village.has_value()) << (village ? "" : village.error().message);
        if (!village) {
            return;
        }
        const chunk_pos village_origin{.x = 0, .z = 0};
        const auto village_serial =
            (*village)->generate_area(village_origin, 3, 2, 1);
        expect(village_serial.has_value())
            << (village_serial ? "" : village_serial.error().message);
        if (!village_serial) {
            return;
        }
        const auto village_parallel =
            (*village)->generate_area(village_origin, 3, 2, 3);
        expect(village_parallel.has_value())
            << (village_parallel ? "" : village_parallel.error().message);
        if (!village_parallel) {
            return;
        }
        expect(village_parallel->size() == village_serial->size());
        for (std::size_t index = 0;
             index < std::min(village_serial->size(), village_parallel->size());
             ++index) {
            expect((*village_serial)[index] != nullptr);
            expect((*village_parallel)[index] != nullptr);
            if ((*village_serial)[index] != nullptr &&
                (*village_parallel)[index] != nullptr) {
                expect(same_chunk(*(*village_serial)[index],
                                  *(*village_parallel)[index]))
                    << "serial and parallel village chunks disagree";
            }
        }
    };

    "configuration errors are values"_test = [] {
        const auto missing = chunk_generator::create(chunk_generator_config{
            .data_root = "",
            .templates_root = "",
            .seed = 0,
            .kind = dimension_kind::overworld,
            .fixed_biome = "minecraft:plains",
            .target = generation_target::terrain,
            .structure_sets = {},
            .reference_world = true,
        });
        expect(!missing.has_value());

        if (!refrain::test_support::vanilla_data().available) {
            return;
        }
        auto generator = make_terrain_generator(generation_target::terrain, {});
        if (generator == nullptr) {
            return;
        }
        expect(!generator->generate_area(chunk_pos{.x = 0, .z = 0}, 0, 1, 1)
                    .has_value());
        const auto empty =
            generator->generate_batch(std::span<const chunk_pos>{}, 2);
        expect(empty.has_value());
        if (empty) {
            expect(empty->empty());
        }

        const auto chunk = generator->generate(chunk_pos{.x = 0, .z = 0});
        expect(chunk.has_value()) << (chunk ? "" : chunk.error().message);
        if (chunk) {
            expect((*chunk)->status() == chunk_status::terrain);
            expect((*chunk)->structure_starts().empty());
            expect((*chunk)->structure_references().empty());
        }
    };

    boost::ut::tag("slow") /
        "the runtime generator creates the reference overworld biomes"_test =
        [] {
            if (!refrain::test_support::vanilla_data().available) {
                return;
            }
            constexpr std::array<std::string_view, 9> biomes{{
                "minecraft:plains",
                "minecraft:forest",
                "minecraft:taiga",
                "minecraft:desert",
                "minecraft:jungle",
                "minecraft:ocean",
                "minecraft:deep_ocean",
                "minecraft:dark_forest",
                "minecraft:eroded_badlands",
            }};
            for (const auto biome : biomes) {
                auto created = chunk_generator::create(chunk_generator_config{
                    .data_root = source_data_root(),
                    .templates_root = "",
                    .seed = 1,
                    .kind = dimension_kind::overworld,
                    .fixed_biome = std::string{biome},
                    .target = generation_target::features,
                    .structure_sets = {"oracle:no_structure_set"},
                    .reference_world = false,
                });
                expect(created.has_value())
                    << biome << ": "
                    << (created ? std::string{} : created.error().message);
                if (!created) {
                    expect(created.error().code != error_code::unsupported)
                        << biome << " reported an unsupported type";
                }
            }
        };

    boost::ut::tag("slow") /
        "a full plains chunk generates at the features and full targets"_test =
        [] {
            if (!refrain::test_support::vanilla_data().available) {
                return;
            }
            for (const auto target :
                 {generation_target::features, generation_target::full}) {
                auto created = chunk_generator::create(chunk_generator_config{
                    .data_root = source_data_root(),
                    .templates_root = "",
                    .seed = 1,
                    .kind = dimension_kind::overworld,
                    .fixed_biome = "minecraft:plains",
                    .target = target,
                    // Structure starts only add cost to this feature case; the
                    // feature stage still runs every step for the fixed biome.
                    .structure_sets = {"oracle:no_structure_set"},
                    .reference_world = false,
                });
                expect(created.has_value())
                    << (created ? "" : created.error().message);
                if (!created) {
                    return;
                }
                const auto chunk =
                    (*created)->generate(chunk_pos{.x = 0, .z = 0});
                expect(chunk.has_value())
                    << (chunk ? "" : chunk.error().message);
                if (!chunk) {
                    return;
                }
                expect((*chunk)->status() ==
                       (target == generation_target::features
                            ? chunk_status::features
                            : chunk_status::full));
            }
        };

    boost::ut::tag("slow") /
        "neighbour decoration follows the configured radius and box"_test = [] {
        if (!refrain::test_support::vanilla_data().available) {
            return;
        }
        const auto make = [](chunk_rectangle box, jint radius) {
            return chunk_generator::create(chunk_generator_config{
                .data_root = source_data_root(),
                .templates_root = "",
                .seed = 1,
                .kind = dimension_kind::overworld,
                .fixed_biome = "minecraft:lush_caves",
                .target = generation_target::features,
                .structure_sets = {"oracle:no_structure_set"},
                .decorate_neighbours = true,
                .neighbours_before_target = false,
                .neighbours_in_generation_order = true,
                .neighbour_radius = radius,
                .neighbour_box = box,
            });
        };
        auto one = make(chunk_rectangle{}, 1);
        auto two = make(chunk_rectangle{}, 2);
        auto boxed = make(
            chunk_rectangle{.min_x = -3, .min_z = -2, .max_x = 1, .max_z = 2},
            2);
        expect(one.has_value()) << (one ? "" : one.error().message);
        expect(two.has_value()) << (two ? "" : two.error().message);
        expect(boxed.has_value()) << (boxed ? "" : boxed.error().message);
        if (!one || !two || !boxed) {
            return;
        }
        const chunk_pos position{.x = -1, .z = 0};
        auto near = (*one)->generate(position);
        auto wide = (*two)->generate(position);
        auto rectangle = (*boxed)->generate(position);
        expect(near.has_value()) << (near ? "" : near.error().message);
        expect(wide.has_value()) << (wide ? "" : wide.error().message);
        expect(rectangle.has_value())
            << (rectangle ? "" : rectangle.error().message);
        if (!near || !wide || !rectangle) {
            return;
        }
        expect(block_difference_count(**near, **wide) > 0)
            << "the wider neighbour radius decorated no extra chunk";
        expect(same_chunk(**wide, **rectangle))
            << "the box mode differs from the equal-radius square";
    };

    "the ticket sweep follows the force-load dependency order"_test = [] {
        const auto order = force_load_decoration_order(
            chunk_rectangle{.min_x = 0, .min_z = 0, .max_x = 1, .max_z = 1});
        // A force-loaded rectangle keeps its own two rings at the full
        // status, so the sweep covers the rectangle expanded by three chunks.
        expect(order.size() == 64U);
        if (order.size() != 64U) {
            return;
        }
        // The first ticket runs the three-by-three around its chunk in
        // ascending x and then z.
        expect(order[0] == (chunk_pos{.x = -1, .z = -1}));
        expect(order[1] == (chunk_pos{.x = -1, .z = 0}));
        expect(order[2] == (chunk_pos{.x = -1, .z = 1}));
        expect(order[3] == (chunk_pos{.x = 0, .z = -1}));
        // The four tickets cover the rectangle's own ring first.
        expect(order[15] == (chunk_pos{.x = 2, .z = 2}));
        // The propagated full ring two chunks out runs one more layer each.
        expect(order[16] == (chunk_pos{.x = -3, .z = -3}));
        expect(order.back() == (chunk_pos{.x = 4, .z = 4}));
        std::set<chunk_pos> unique{order.begin(), order.end()};
        expect(unique.size() == order.size());
        for (const auto &position : order) {
            expect(position.x >= -3 && position.x <= 4);
            expect(position.z >= -3 && position.z <= 4);
        }
        expect(force_load_decoration_order(chunk_rectangle{}).empty());
    };

    "a ticket sweep without a reference box is rejected"_test = [] {
        const auto created = chunk_generator::create(chunk_generator_config{
            .data_root = source_data_root(),
            .templates_root = "",
            .seed = 1,
            .kind = dimension_kind::overworld,
            .fixed_biome = "minecraft:plains",
            .target = generation_target::features,
            .structure_sets = {"oracle:no_structure_set"},
            .decorate_neighbours = true,
            .neighbours_ticket_sweep = true,
        });
        expect(!created.has_value());
        if (created) {
            return;
        }
        expect(created.error().code == error_code::invalid_argument);
    };

    boost::ut::tag("slow") /
        "a wide neighbour box keeps edge targets attached"_test = [] {
        if (!refrain::test_support::vanilla_data().available) {
            return;
        }
        // A 25-by-25 reference box with the target on its corner reaches 13
        // chunks from the target; dropping any of those attachments changes
        // which decorated chunks run and therefore the served chunk digest.
        constexpr chunk_pos pos{.x = 12, .z = 12};
        constexpr chunk_rectangle box{
            .min_x = -12, .min_z = -12, .max_x = 12, .max_z = 12};
        const auto make = [](bool sweep) {
            return chunk_generator::create(chunk_generator_config{
                .data_root = source_data_root(),
                .templates_root = "",
                .seed = 1,
                .kind = dimension_kind::overworld,
                .fixed_biome = "minecraft:lush_caves",
                .target = generation_target::features,
                .structure_sets = {"oracle:no_structure_set"},
                .decorate_neighbours = true,
                .neighbours_in_generation_order = !sweep,
                .neighbours_ticket_sweep = sweep,
                .neighbour_box = box,
            });
        };
        for (const bool sweep : {false, true}) {
            constexpr std::uint64_t expected_flat = 0xd61816dd8f71dfa1ULL;
            constexpr std::uint64_t expected_sweep = 0xe2d588c3b4989ee8ULL;
            auto generator = make(sweep);
            expect(generator.has_value())
                << (generator ? "" : generator.error().message);
            if (!generator) {
                return;
            }
            auto generated = (*generator)->generate(pos);
            expect(generated.has_value())
                << (generated ? "" : generated.error().message);
            if (!generated) {
                return;
            }
            const auto digest =
                tiled_chunk_digest(**generated, (*generator)->biome_names());
            const auto expected = sweep ? expected_sweep : expected_flat;
            expect(digest == expected)
                << "wide box sweep=" << sweep << " digest " << std::hex
                << digest << " expected " << expected << std::dec;
            expect(generated->get()->status() == chunk_status::features);
            auto repeat = (*generator)->generate(pos);
            expect(repeat.has_value() && same_chunk(**generated, **repeat));
        }
    };

    "an invalid neighbour configuration is rejected"_test = [] {
        const auto create = [](chunk_rectangle box, jint radius) {
            return chunk_generator::create(chunk_generator_config{
                .data_root = source_data_root(),
                .templates_root = "",
                .seed = 1,
                .kind = dimension_kind::overworld,
                .fixed_biome = "minecraft:lush_caves",
                .target = generation_target::features,
                .structure_sets = {"oracle:no_structure_set"},
                .decorate_neighbours = true,
                .neighbour_radius = radius,
                .neighbour_box = box,
            });
        };
        expect(!create(chunk_rectangle{}, -1).has_value());
        expect(!create(chunk_rectangle{}, 9).has_value());
        if (!refrain::test_support::vanilla_data().available) {
            return;
        }
        auto outside = create(
            chunk_rectangle{.min_x = 4, .min_z = 4, .max_x = 6, .max_z = 6}, 1);
        expect(outside.has_value()) << (outside ? "" : outside.error().message);
        if (!outside) {
            return;
        }
        const auto generated = (*outside)->generate(chunk_pos{.x = 0, .z = 0});
        expect(!generated.has_value());
        if (generated) {
            return;
        }
        expect(generated.error().code == error_code::invalid_argument);
    };

    "the neighbour terrain cache returns the same chunk on a repeat"_test = [] {
        auto generator = make_terrain_generator(generation_target::full,
                                                {"oracle:no_structure_set"});
        if (generator == nullptr) {
            return;
        }
        const std::array<chunk_pos, 4> area{{
            {.x = 0, .z = 0},
            {.x = 1, .z = 0},
            {.x = 0, .z = 1},
            {.x = 1, .z = 1},
        }};
        std::vector<std::unique_ptr<proto_chunk>> first;
        first.reserve(area.size());
        for (const auto &position : area) {
            auto generated = generator->generate(position);
            expect(generated.has_value())
                << (generated ? "" : generated.error().message);
            if (!generated) {
                return;
            }
            first.push_back(std::move(*generated));
        }
        // The first pass filled the cache; the second target of each chunk
        // reads its terrain back from the cache instead of sampling it.
        for (std::size_t index = 0; index < area.size(); ++index) {
            auto generated = generator->generate(area[index]);
            expect(generated.has_value())
                << (generated ? "" : generated.error().message);
            if (!generated) {
                return;
            }
            expect(same_chunk(*first[index], **generated))
                << "a cached neighbour differs from a fresh fill";
        }
    };

    "the target ladder advances terrain, features and full"_test = [] {
        auto terrain_generator = make_terrain_generator(
            generation_target::terrain, {"oracle:no_structure_set"});
        auto features_generator = make_terrain_generator(
            generation_target::features, {"oracle:no_structure_set"});
        auto full_generator = make_terrain_generator(
            generation_target::full, {"oracle:no_structure_set"});
        if (terrain_generator == nullptr || features_generator == nullptr ||
            full_generator == nullptr) {
            return;
        }
        auto terrain = terrain_generator->generate(chunk_pos{.x = 0, .z = 0});
        auto features = features_generator->generate(chunk_pos{.x = 0, .z = 0});
        auto full = full_generator->generate(chunk_pos{.x = 0, .z = 0});
        expect(terrain.has_value()) << (terrain ? "" : terrain.error().message);
        expect(features.has_value())
            << (features ? "" : features.error().message);
        expect(full.has_value()) << (full ? "" : full.error().message);
        if (!terrain || !features || !full) {
            return;
        }
        expect((*terrain)->status() == chunk_status::terrain);
        expect((*features)->status() == chunk_status::features);
        expect((*full)->status() == chunk_status::full);
        expect(same_chunk(**features, **full, false));
    };

    "a tiled chunk with village feature pool elements generates and keeps its "
    "digest"_test = [] { run_tile_feature_pool_case(); };

    "a bounded seed sweep generates tiled structure pieces without crashing"_test =
        [] { run_tile_structure_sweep(); };
};
