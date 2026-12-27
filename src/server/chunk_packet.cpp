// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/chunk_packet.hpp>

#include <refrain/data/nbt.hpp>
#include <refrain/net/base.hpp>
#include <refrain/net/primitives.hpp>
#include <refrain/protocol/current.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace refrain::server {

chunk_packet_source::~chunk_packet_source() = default;

/// Wire encoding of one runtime block state, resolved once when the state id
/// is entered into the dense encode table.
struct chunk_state_encoding {
    std::uint32_t vanilla_id{0};
    bool fluid{false};
};

/// Dense cache indexed by runtime `sim::block_state_id`. Readers load one
/// immutable snapshot; a growing registry publishes a replacement snapshot
/// instead of mutating the one readers hold.
struct chunk_encode_table {
    const sim::block_registry *registry{nullptr};
    const world_port *port{nullptr};
    const data::vanilla_tables *tables{nullptr};
    std::uint64_t registry_generation{0};
    std::uint64_t tables_identity{0};
    std::size_t built_states{0};
    std::uint32_t max_vanilla_id{0};
    std::mutex mutex{};
    std::atomic<std::shared_ptr<const std::vector<chunk_state_encoding>>>
        states{std::make_shared<const std::vector<chunk_state_encoding>>()};
};

namespace {

namespace play_cb = ::refrain::protocol::current::play::clientbound;

using net::encode_packet;
using net::pack_block_position;
using net::writer;

constexpr std::size_t section_entries{4096};
constexpr std::size_t biome_entries{64};
constexpr std::size_t light_bytes{2048};

[[nodiscard]] auto ceil_log2(std::size_t value) noexcept -> std::uint8_t {
    std::uint8_t bits{0};
    std::size_t capacity{1};
    while (capacity < value) {
        capacity <<= 1U;
        ++bits;
    }
    return bits;
}

[[nodiscard]] auto packed_words(std::size_t entries, std::uint8_t bits)
    -> std::size_t {
    if (bits == 0) {
        return 0;
    }
    const auto per_word{64U / bits};
    return (entries + per_word - 1) / per_word;
}

[[nodiscard]] auto packed_value(const std::vector<std::uint64_t> &words,
                                std::size_t index, std::uint8_t bits)
    -> std::uint32_t {
    if (bits == 0) {
        return 0;
    }
    const auto per_word{64U / bits};
    const auto word{words[index / per_word]};
    const auto shift{(index % per_word) * bits};
    return static_cast<std::uint32_t>((word >> shift) &
                                      ((std::uint64_t{1} << bits) - 1U));
}

void write_bitset(std::vector<std::byte> &out,
                  std::span<const std::uint64_t> words) {
    // BitSet is transmitted as a byte array: VarInt byte length followed by the
    // little-endian bytes, with trailing zero bytes omitted.
    std::size_t bytes{words.size() * sizeof(std::uint64_t)};
    while (bytes > 0) {
        const auto byte{static_cast<std::uint8_t>(
            words[(bytes - 1) / sizeof(std::uint64_t)] >>
            (((bytes - 1) % sizeof(std::uint64_t)) * 8U))};
        if (byte != 0) {
            break;
        }
        --bytes;
    }
    writer target{out};
    target.write_varint(static_cast<std::uint32_t>(bytes));
    for (std::size_t index{0}; index < bytes; ++index) {
        const auto byte{
            static_cast<std::uint8_t>((words[index / sizeof(std::uint64_t)] >>
                                       ((index % sizeof(std::uint64_t)) * 8U)) &
                                      0xFFU)};
        target.write_u8(byte);
    }
}

void set_bit(std::vector<std::uint64_t> &words, std::size_t index) {
    words[index / 64] |= std::uint64_t{1} << (index % 64);
}

[[nodiscard]] auto registry_id(const net::registry_catalog *catalog,
                               std::string_view registry, std::string_view name)
    -> std::optional<std::uint32_t> {
    if (catalog == nullptr) {
        return std::nullopt;
    }
    for (const auto &definition : catalog->registries()) {
        if (definition.key != registry) {
            continue;
        }
        for (const auto &entry : definition.entries) {
            if (entry.name == name) {
                return entry.id;
            }
        }
    }
    return std::nullopt;
}

[[nodiscard]] auto is_fluid(std::string_view key) noexcept -> bool {
    const auto bracket{key.find('[')};
    const auto name{key.substr(0, bracket)};
    if (name.ends_with("_cauldron")) {
        return false;
    }
    if (name == "minecraft:water" || name == "minecraft:lava" ||
        key.find("waterlogged=true") != std::string_view::npos) {
        return true;
    }
    return name == "minecraft:bubble_column" || name == "minecraft:kelp" ||
           name == "minecraft:kelp_plant" || name == "minecraft:seagrass" ||
           name == "minecraft:tall_seagrass";
}

[[nodiscard]] auto registry_size(const net::registry_catalog *catalog,
                                 std::string_view registry) -> std::size_t {
    if (catalog == nullptr) {
        return 0;
    }
    for (const auto &definition : catalog->registries()) {
        if (definition.key == registry) {
            return definition.entries.size();
        }
    }
    return 0;
}

[[nodiscard]] auto global_palette_bits(std::size_t entries) -> std::uint8_t {
    return std::max<std::uint8_t>(1,
                                  ceil_log2(std::max<std::size_t>(entries, 1)));
}

struct encoded_section {
    std::uint16_t non_empty{0};
    std::uint16_t fluids{0};
    std::uint8_t block_bits{0};
    bool block_global{false};
    std::vector<std::uint32_t> block_palette{};
    std::vector<std::uint64_t> block_words{};
    std::uint8_t biome_bits{0};
    bool biome_global{false};
    std::vector<std::uint32_t> biome_palette{};
    std::vector<std::uint64_t> biome_words{};
};

/// Generation-stamped reverse lookup from a vanilla state id to its index in
/// one section's local palette. Reused across sections without clearing.
struct palette_slot {
    std::uint32_t generation{0};
    std::uint32_t index{0};
};

struct encode_tables_view {
    std::shared_ptr<const std::vector<chunk_state_encoding>> states{};
    std::uint32_t max_vanilla_id{0};
};

struct light_data {
    std::vector<std::uint64_t> sky_mask{};
    std::vector<std::uint64_t> block_mask{};
    std::vector<std::uint64_t> empty_sky{};
    std::vector<std::uint64_t> empty_block{};
    std::vector<std::vector<std::byte>> sky_updates{};
    std::vector<std::vector<std::byte>> block_updates{};
};

/// Light section range of the protocol: one padding section below the lowest
/// block section and one above the highest.
struct light_range {
    std::int32_t minimum{0};
    std::size_t count{0};
};

[[nodiscard]] auto light_range_for(const chunk_packet_source &source)
    -> light_range {
    return light_range{
        .minimum = source.min_section_y - 1,
        .count = static_cast<std::size_t>(source.max_section_y -
                                          source.min_section_y + 3),
    };
}

/// Collect the light data of one column. `sections` selects absolute section Y
/// values to include (empty means every section of the range); sections that
/// are not selected carry no mask bit, which tells the client their data did
/// not change.
[[nodiscard]] auto build_light_data(const chunk_packet_source &source,
                                    const sim::chunk &chunk,
                                    std::span<const std::int8_t> sections)
    -> light_data {
    const auto range{light_range_for(source)};
    const auto word_count{(range.count + 63) / 64};
    light_data light{};
    light.sky_mask.assign(word_count, 0);
    light.block_mask.assign(word_count, 0);
    light.empty_sky.assign(word_count, 0);
    light.empty_block.assign(word_count, 0);
    std::array<bool, 130> selected{};
    for (const auto section_y : sections) {
        const auto index{static_cast<std::int32_t>(section_y) - range.minimum};
        if (index >= 0 && index < static_cast<std::int32_t>(range.count)) {
            selected[static_cast<std::size_t>(index)] = true;
        }
    }
    std::map<std::int32_t, const refrain::storage::light_section *>
        light_by_y{};
    for (const auto &layer : chunk.storage.light_sections) {
        light_by_y.emplace(layer.y, &layer);
    }
    std::optional<std::size_t> highest_light{};
    if (!light_by_y.empty()) {
        highest_light = static_cast<std::size_t>(light_by_y.rbegin()->first -
                                                 range.minimum);
    }
    for (std::size_t index{0}; index < range.count; ++index) {
        if (!sections.empty() && !selected[index]) {
            continue;
        }
        const auto y{static_cast<std::int32_t>(
            range.minimum + static_cast<std::int32_t>(index))};
        const auto found{light_by_y.find(y)};
        if (found == light_by_y.end()) {
            if (highest_light && index <= *highest_light) {
                set_bit(light.empty_sky, index);
                set_bit(light.empty_block, index);
            }
            continue;
        }
        const auto &layer{*found->second};
        if (layer.sky_light.size() == light_bytes) {
            if (std::all_of(
                    layer.sky_light.begin(), layer.sky_light.end(),
                    [](std::byte value) { return value == std::byte{0}; })) {
                set_bit(light.empty_sky, index);
            } else {
                set_bit(light.sky_mask, index);
                light.sky_updates.push_back(layer.sky_light);
            }
        } else {
            set_bit(light.empty_sky, index);
        }
        if (layer.block_light.size() == light_bytes) {
            if (std::all_of(
                    layer.block_light.begin(), layer.block_light.end(),
                    [](std::byte value) { return value == std::byte{0}; })) {
                set_bit(light.empty_block, index);
            } else {
                set_bit(light.block_mask, index);
                light.block_updates.push_back(layer.block_light);
            }
        } else {
            set_bit(light.empty_block, index);
        }
    }
    return light;
}

void write_light_data(std::vector<std::byte> &packet, const light_data &light) {
    write_bitset(packet, light.sky_mask);
    write_bitset(packet, light.block_mask);
    write_bitset(packet, light.empty_sky);
    write_bitset(packet, light.empty_block);
    writer out{packet};
    out.write_varint(static_cast<std::uint32_t>(light.sky_updates.size()));
    for (const auto &layer : light.sky_updates) {
        out.write_varint(static_cast<std::uint32_t>(layer.size()));
        out.write_bytes(layer);
    }
    out.write_varint(static_cast<std::uint32_t>(light.block_updates.size()));
    for (const auto &layer : light.block_updates) {
        out.write_varint(static_cast<std::uint32_t>(layer.size()));
        out.write_bytes(layer);
    }
}

[[nodiscard]] auto block_state(const sim::section &section, std::size_t index)
    -> sim::block_state_id {
    return section.uniform ? section.value : section.blocks[index];
}

[[nodiscard]] auto vanilla_state_id(const data::vanilla_tables *tables,
                                    std::string_view key) -> std::uint32_t {
    if (key.empty() || tables == nullptr) {
        return 0;
    }
    if (const auto dense{tables->find_state(key)}; dense) {
        return tables->state_at(*dense).vanilla_id;
    }
    // Imported worlds may store only the block name when every property value
    // is the default; resolve that form to the block's default state instead
    // of dropping it as air.
    const auto bracket{key.find('[')};
    const auto name{key.substr(0, bracket)};
    if (const auto block{tables->find_block(name)}; block) {
        const auto default_state{tables->block_at(*block).default_state};
        return tables->state_at(default_state).vanilla_id;
    }
    return 0;
}

/// Resolve the dense encoding table for the source's registry and content
/// tables. The registry assigns state ids in append-only order, so an existing
/// snapshot stays valid while new ids are appended; a different registry or
/// table container rebuilds the snapshot from scratch. Generations and content
/// identities catch replacements at the same address as well.
[[nodiscard]] auto acquire_encode_tables(const chunk_packet_source &source)
    -> encode_tables_view {
    const auto *registry{source.world == nullptr ? nullptr
                                                 : source.world->registry()};
    const auto *tables{source.tables};
    if (source.world == nullptr || tables == nullptr) {
        static const auto empty{
            std::make_shared<const std::vector<chunk_state_encoding>>()};
        return encode_tables_view{.states = empty, .max_vanilla_id = 0};
    }
    const bool direct{registry != nullptr};
    const auto current_size{
        direct ? registry->size()
               : static_cast<std::size_t>(source.world->block_state_count())};
    if (current_size == 0U) {
        static const auto empty{
            std::make_shared<const std::vector<chunk_state_encoding>>()};
        return encode_tables_view{.states = empty, .max_vanilla_id = 0};
    }
    static std::mutex init_mutex{};
    std::shared_ptr<chunk_encode_table> table{};
    {
        const std::lock_guard lock{init_mutex};
        table = source.encode_table;
        if (table == nullptr) {
            table = std::make_shared<chunk_encode_table>();
            source.encode_table = table;
        }
    }
    const auto generation{direct ? registry->generation() : std::uint64_t{0}};
    const auto identity{tables->identity()};
    const std::unique_lock lock{table->mutex};
    const bool source_changed{
        direct ? table->registry != registry || table->port != nullptr ||
                     table->registry_generation != generation
               : table->port != source.world || table->registry != nullptr ||
                     table->built_states > current_size};
    const bool rebuild{source_changed || table->tables != tables ||
                       table->tables_identity != identity};
    if (rebuild || table->built_states < current_size) {
        auto next{std::make_shared<std::vector<chunk_state_encoding>>()};
        if (!rebuild) {
            const auto previous{table->states.load(std::memory_order_acquire)};
            next->assign(previous->begin(),
                         previous->begin() +
                             std::min(previous->size(), table->built_states));
        }
        next->resize(current_size);
        auto max_id{rebuild ? 0U : table->max_vanilla_id};
        for (auto id{rebuild ? std::size_t{0} : table->built_states};
             id < current_size; ++id) {
            const auto state{static_cast<sim::block_state_id>(id)};
            const auto key{direct ? registry->key(state)
                                  : source.world->block_key(state)};
            const auto vanilla{vanilla_state_id(tables, key)};
            (*next)[id] = chunk_state_encoding{
                .vanilla_id = vanilla,
                .fluid = is_fluid(key),
            };
            max_id = std::max(max_id, vanilla);
        }
        table->registry = registry;
        table->port = direct ? nullptr : source.world;
        table->tables = tables;
        table->registry_generation = generation;
        table->tables_identity = identity;
        table->built_states = current_size;
        table->max_vanilla_id = max_id;
        std::shared_ptr<const std::vector<chunk_state_encoding>> published{
            std::move(next)};
        table->states.store(std::move(published), std::memory_order_release);
    }
    return encode_tables_view{
        .states = table->states.load(std::memory_order_acquire),
        .max_vanilla_id = table->max_vanilla_id,
    };
}

[[nodiscard]] auto
encoding_for(const std::vector<chunk_state_encoding> &encodings,
             sim::block_state_id state) noexcept -> chunk_state_encoding {
    return state < encodings.size() ? encodings[state] : chunk_state_encoding{};
}

[[nodiscard]] auto encode_section(
    const std::vector<chunk_state_encoding> &encodings,
    const data::vanilla_tables *tables, const net::registry_catalog *catalog,
    const sim::section &section, std::vector<palette_slot> &palette_slots,
    std::uint32_t palette_generation) -> result<encoded_section> {
    encoded_section encoded{};
    if (section.uniform) {
        const auto encoding{encoding_for(encodings, section.value)};
        encoded.non_empty = encoding.vanilla_id == 0 ? 0 : 4096;
        encoded.fluids = encoding.fluid ? 4096 : 0;
        encoded.block_palette.push_back(encoding.vanilla_id);
    } else {
        std::vector<std::uint32_t> vanilla{};
        vanilla.reserve(section_entries);
        for (std::size_t index{0}; index < section_entries; ++index) {
            const auto encoding{
                encoding_for(encodings, block_state(section, index))};
            vanilla.push_back(encoding.vanilla_id);
            if (encoding.vanilla_id != 0) {
                ++encoded.non_empty;
            }
            if (encoding.fluid) {
                ++encoded.fluids;
            }
        }

        for (const auto id : vanilla) {
            auto &slot{palette_slots[id]};
            if (slot.generation != palette_generation) {
                slot.generation = palette_generation;
                slot.index =
                    static_cast<std::uint32_t>(encoded.block_palette.size());
                encoded.block_palette.push_back(id);
            }
        }

        if (encoded.block_palette.size() == 1) {
            encoded.block_bits = 0;
        } else if (encoded.block_palette.size() <= 256) {
            encoded.block_bits = std::max<std::uint8_t>(
                4, ceil_log2(encoded.block_palette.size()));
        } else {
            encoded.block_global = true;
            encoded.block_bits = global_palette_bits(
                tables == nullptr ? 0 : tables->state_count());
        }
        encoded.block_words.assign(
            packed_words(section_entries, encoded.block_bits), 0);
        if (encoded.block_bits > 0) {
            const auto per_word{64U / encoded.block_bits};
            for (std::size_t index{0}; index < section_entries; ++index) {
                const auto value = encoded.block_global
                                       ? vanilla[index]
                                       : palette_slots[vanilla[index]].index;
                encoded.block_words[index / per_word] |=
                    static_cast<std::uint64_t>(value)
                    << ((index % per_word) * encoded.block_bits);
            }
        }
    }

    // Biomes: reuse the storage palette when its packed payload is valid,
    // otherwise use a single plains value. The wire palette stores ids while
    // the packed payload stores palette indices.
    const auto &base{section.base};
    if (base.biome_palette.empty()) {
        encoded.biome_palette.push_back(
            registry_id(catalog, "minecraft:worldgen/biome", "minecraft:plains")
                .value_or(41));
    } else {
        for (const auto &key : base.biome_palette) {
            encoded.biome_palette.push_back(
                registry_id(catalog, "minecraft:worldgen/biome", key)
                    .value_or(41));
        }
        if (base.biome_bits_per_entry == 0 || base.biome_data.empty() ||
            encoded.biome_palette.size() == 1) {
            encoded.biome_palette.resize(1);
        } else if (encoded.biome_palette.size() <= 8) {
            encoded.biome_bits = ceil_log2(encoded.biome_palette.size());
            const auto per_word{64U / encoded.biome_bits};
            encoded.biome_words.assign(
                packed_words(biome_entries, encoded.biome_bits), 0);
            for (std::size_t index{0}; index < biome_entries; ++index) {
                const auto palette_value{packed_value(
                    base.biome_data, index, base.biome_bits_per_entry)};
                if (palette_value >= encoded.biome_palette.size()) {
                    return std::unexpected{make_error(
                        error_code::parse_error,
                        "biome palette index is outside the section palette")};
                }
                encoded.biome_words[index / per_word] |=
                    static_cast<std::uint64_t>(palette_value)
                    << ((index % per_word) * encoded.biome_bits);
            }
        } else {
            encoded.biome_global = true;
            const auto registry_entries{
                registry_size(catalog, "minecraft:worldgen/biome")};
            encoded.biome_bits = global_palette_bits(
                registry_entries == 0 ? 64 : registry_entries);
            encoded.biome_words.assign(
                packed_words(biome_entries, encoded.biome_bits), 0);
            const auto per_word{64U / encoded.biome_bits};
            for (std::size_t index{0}; index < biome_entries; ++index) {
                const auto palette_value{packed_value(
                    base.biome_data, index, base.biome_bits_per_entry)};
                if (palette_value >= encoded.biome_palette.size()) {
                    return std::unexpected{make_error(
                        error_code::parse_error,
                        "biome palette index is outside the section palette")};
                }
                encoded.biome_words[index / per_word] |=
                    static_cast<std::uint64_t>(
                        encoded.biome_palette[palette_value])
                    << ((index % per_word) * encoded.biome_bits);
            }
        }
    }
    return encoded;
}

/// Computed from the column's own sections, so the encoder never reads the
/// world per block: an absent section is air, exactly like `block_at` on an
/// unloaded section.
[[nodiscard]] auto computed_heightmap(const sim::chunk &chunk)
    -> std::vector<std::uint64_t> {
    constexpr std::uint8_t bits{9};
    constexpr std::size_t per_word{7};
    constexpr std::size_t columns{256};
    constexpr std::int32_t chunk_height{24 * 16};
    std::vector<std::uint64_t> words(packed_words(columns, bits), 0);
    std::map<std::int32_t, const sim::section *> sections{};
    for (const auto &section : chunk.sections) {
        sections.emplace(section.y, &section);
    }
    const auto base_x{chunk.pos.x * 16};
    const auto base_z{chunk.pos.z * 16};
    const auto min_y{chunk.y_pos * 16};
    for (std::int32_t z{0}; z < 16; ++z) {
        for (std::int32_t x{0}; x < 16; ++x) {
            std::uint64_t top{0};
            for (std::int32_t y{min_y + chunk_height - 1}; y >= min_y; --y) {
                const auto section_y{y >= 0 ? y / 16 : (y - 15) / 16};
                const auto found{sections.find(section_y)};
                if (found == sections.end()) {
                    continue;
                }
                const auto local_y{y - section_y * 16};
                const auto index{static_cast<std::size_t>(
                    (local_y * 16 + ((base_z + z) & 15)) * 16 +
                    ((base_x + x) & 15))};
                if (block_state(*found->second, index) != sim::air_block) {
                    // Heightmap raw values are relative to the chunk's
                    // minimum Y; the client adds it back when reading.
                    top = static_cast<std::uint64_t>(y + 1 - min_y);
                    break;
                }
            }
            const auto index{static_cast<std::size_t>(z * 16 + x)};
            words[index / per_word] |= top << ((index % per_word) * bits);
        }
    }
    return words;
}

[[nodiscard]] auto encode_block_entity(const net::registry_catalog *catalog,
                                       std::span<const std::byte> raw,
                                       std::vector<std::byte> &out) -> bool {
    auto parsed{data::nbt::read(raw)};
    if (!parsed) {
        return false;
    }
    const auto *id{parsed->get("id")};
    if (id == nullptr || !id->as_string()) {
        return false;
    }
    const auto type{
        registry_id(catalog, "minecraft:block_entity_type", *id->as_string())};
    if (!type) {
        return false;
    }
    const auto *x{parsed->get("x")};
    const auto *y{parsed->get("y")};
    const auto *z{parsed->get("z")};
    if (x == nullptr || y == nullptr || z == nullptr || !x->as_int() ||
        !y->as_int() || !z->as_int()) {
        return false;
    }
    writer target{out};
    const auto packed_xz{static_cast<std::uint8_t>(((*x->as_int() & 15) << 4) |
                                                   (*z->as_int() & 15))};
    target.write_u8(packed_xz);
    target.write_u16(static_cast<std::uint16_t>(*y->as_int()));
    target.write_varint(*type);
    target.write_bool(false); // no update tag in the first implementation
    return true;
}

} // namespace

auto prepare_chunk_encode_tables(const chunk_packet_source &source)
    -> std::size_t {
    return acquire_encode_tables(source).states->size();
}

auto prepared_chunk_encode_states(const chunk_packet_source &source)
    -> std::size_t {
    const auto table{source.encode_table};
    if (table == nullptr) {
        return 0;
    }
    const std::lock_guard lock{table->mutex};
    return table->built_states;
}

auto encode_full_chunk(const chunk_packet_source &source, sim::chunk_pos pos)
    -> result<std::vector<std::byte>> {
    if (source.world == nullptr) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "chunk source has no world")};
    }
    auto loaded{source.world->chunk_load(pos)};
    if (!loaded) {
        return std::unexpected{std::move(loaded.error())};
    }
    const auto &chunk{**loaded};
    const auto view{acquire_encode_tables(source)};
    std::vector<palette_slot> palette_slots(
        static_cast<std::size_t>(view.max_vanilla_id) + 1);
    std::uint32_t palette_generation{0};

    std::map<std::int32_t, const sim::section *> sections{};
    for (const auto &section : chunk.sections) {
        sections.emplace(section.y, &section);
    }

    std::vector<std::byte> packet;
    writer out{packet};
    out.write_varint(46); // level_chunk_with_light
    out.write_i32(pos.x);
    out.write_i32(pos.z);

    // Heightmaps. The three maps marked `sendToClient()` by the protocol are
    // WORLD_SURFACE, MOTION_BLOCKING and MOTION_BLOCKING_NO_LEAVES. Stored
    // nine-bit payloads are authoritative; the computed surface is only a
    // fallback for chunks that never carried heightmaps.
    std::optional<std::vector<std::uint64_t>> computed{};
    constexpr std::size_t heightmap_words{37};
    std::array<std::pair<std::string_view, std::uint32_t>, 3> requested{{
        {"WORLD_SURFACE", 1},
        {"MOTION_BLOCKING", 4},
        {"MOTION_BLOCKING_NO_LEAVES", 5},
    }};
    out.write_varint(static_cast<std::uint32_t>(requested.size()));
    for (const auto [name, type] : requested) {
        std::span<const std::uint64_t> words{};
        for (const auto &stored : chunk.storage.heightmaps) {
            if (stored.name == name && stored.bits_per_entry == 9 &&
                stored.data.size() == heightmap_words) {
                words = stored.data;
                break;
            }
        }
        if (words.empty()) {
            if (!computed) {
                computed = computed_heightmap(chunk);
            }
            words = *computed;
        }
        out.write_varint(type);
        out.write_varint(static_cast<std::uint32_t>(words.size()));
        for (const auto word : words) {
            out.write_i64(static_cast<std::int64_t>(word));
        }
    }

    std::vector<std::byte> section_bytes;
    for (std::int32_t y{source.min_section_y}; y <= source.max_section_y; ++y) {
        encoded_section encoded{};
        const auto found{sections.find(y)};
        if (found != sections.end()) {
            if (++palette_generation == 0) {
                std::ranges::fill(palette_slots, palette_slot{});
                palette_generation = 1;
            }
            auto result{encode_section(*view.states, source.tables,
                                       source.registries, *found->second,
                                       palette_slots, palette_generation)};
            if (!result) {
                return std::unexpected{std::move(result.error())};
            }
            encoded = std::move(*result);
        } else {
            encoded.non_empty = 0;
            encoded.fluids = 0;
            encoded.block_bits = 0;
            encoded.block_palette.push_back(0);
            encoded.biome_bits = 0;
            encoded.biome_palette.push_back(
                registry_id(source.registries, "minecraft:worldgen/biome",
                            "minecraft:plains")
                    .value_or(41));
        }

        writer section{section_bytes};
        section.write_u16(encoded.non_empty);
        section.write_u16(encoded.fluids);
        section.write_u8(encoded.block_bits);
        if (encoded.block_bits == 0) {
            section.write_varint(encoded.block_palette.empty()
                                     ? 0
                                     : encoded.block_palette.front());
        } else if (!encoded.block_global) {
            section.write_varint(
                static_cast<std::uint32_t>(encoded.block_palette.size()));
            for (const auto id : encoded.block_palette) {
                section.write_varint(id);
            }
        }
        for (const auto word : encoded.block_words) {
            section.write_i64(static_cast<std::int64_t>(word));
        }

        section.write_u8(encoded.biome_bits);
        if (encoded.biome_bits == 0) {
            section.write_varint(encoded.biome_palette.empty()
                                     ? 41
                                     : encoded.biome_palette.front());
        } else if (!encoded.biome_global) {
            section.write_varint(
                static_cast<std::uint32_t>(encoded.biome_palette.size()));
            for (const auto id : encoded.biome_palette) {
                section.write_varint(id);
            }
        }
        for (const auto word : encoded.biome_words) {
            section.write_i64(static_cast<std::int64_t>(word));
        }
    }
    out.write_varint(static_cast<std::uint32_t>(section_bytes.size()));
    out.write_bytes(section_bytes);

    std::vector<std::byte> entity_entries;
    std::uint32_t entity_count{0};
    for (const auto &raw : chunk.storage.block_entities) {
        if (encode_block_entity(source.registries, raw, entity_entries)) {
            ++entity_count;
        }
    }
    std::vector<std::byte> block_entities;
    writer entity_prefix{block_entities};
    entity_prefix.write_varint(entity_count);
    block_entities.insert(block_entities.end(), entity_entries.begin(),
                          entity_entries.end());
    out.write_bytes(block_entities);

    // Light: one mask entry per light section; the whole range is sent.
    write_light_data(packet, build_light_data(source, chunk, {}));

    if (packet.size() > net::max_frame_length) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       fmt::format("chunk ({}, {}) is too large for one frame",
                                   pos.x, pos.z))};
    }
    return packet;
}

auto encode_light_update(const chunk_packet_source &source, sim::chunk_pos pos,
                         std::span<const std::int8_t> sections)
    -> result<std::vector<std::byte>> {
    if (source.world == nullptr) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "chunk source has no world")};
    }
    auto loaded{source.world->chunk_load(pos)};
    if (!loaded) {
        return std::unexpected{std::move(loaded.error())};
    }
    std::vector<std::byte> packet;
    writer out{packet};
    out.write_varint(49); // light_update
    out.write_varint(static_cast<std::uint32_t>(pos.x));
    out.write_varint(static_cast<std::uint32_t>(pos.z));
    write_light_data(packet, build_light_data(source, **loaded, sections));
    return packet;
}

auto encode_block_update(const chunk_packet_source &source,
                         const sim::block_change &change)
    -> result<std::vector<std::byte>> {
    if (source.world == nullptr) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "chunk source has no world")};
    }
    const auto view{acquire_encode_tables(source)};
    play_cb::block_update update{
        .position =
            pack_block_position(change.pos.x, change.pos.y, change.pos.z),
        .state = encoding_for(*view.states, change.new_state).vanilla_id,
    };
    return encode_packet(play_cb::block_update::packet_id, update,
                         play_cb::encode_block_update);
}

} // namespace refrain::server
