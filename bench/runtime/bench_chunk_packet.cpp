// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Chunk packet encoding benchmark: generate a deterministic set of overworld
// columns, adopt them into a runtime world with the content tables and protocol
// registry the server loads, then time `encode_full_chunk` over the whole set.
// Every timed pass reports a digest of the encoded packet bodies so two runs
// can prove byte-identical output while their timings are compared.
//
// The benchmark is data-driven: it needs the extracted datapack root in
// `REFRAIN_VANILLA_WORLDGEN` (or `--data-root`) and the content table container
// next to it. Without them it prints a skip line and exits successfully, so it
// can live in a CI image that does not ship game data.
//
// Example:
//   REFRAIN_VANILLA_WORLDGEN=content/vanilla/26.3/data
//   ./build/bench/bin/refrain-bench-chunk-packet --chunks 16 --repeat 5
//
// Numbers measured on a machine that is also compiling or serving are
// indicative only; compare runs from the same idle benchmark host.
//
// To compare an encoder change, run the same command on the base tree with
// only this benchmark source and its CMake target registration applied, then
// on the changed tree. Both legs hash the encoded packet bodies outside the
// timed region, so equal `chunk_digest` values prove byte-identical output.

#include <refrain/core/io.hpp>
#include <refrain/data/vanilla.hpp>
#include <refrain/net/registry.hpp>
#include <refrain/server/chunk_packet.hpp>
#include <refrain/server/world_port.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/proto_bridge.hpp>
#include <refrain/world/store.hpp>
#include <refrain/worldgen/chunk_generator.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace refrain;
using clock_type = std::chrono::steady_clock;

struct options {
    std::string data_root{};
    std::string tables_path{};
    std::string protocol_path{};
    std::string templates_root{};
    std::string biome{};
    worldgen::jlong seed{12345};
    std::int32_t chunks{16};
    std::int32_t tile_size{8};
    std::int32_t repeat{5};
    std::string output{};
};

[[nodiscard]] auto skip_message(std::string_view reason) -> int {
    fmt::print("bench-chunk-packet: skipped, {}\n", reason);
    return 0;
}

[[nodiscard]] auto parse_integer(std::string_view text, std::int64_t &out)
    -> bool {
    if (text.empty()) {
        return false;
    }
    const auto *begin = text.data();
    const auto *end = begin + text.size();
    const auto result = std::from_chars(begin, end, out);
    return result.ec == std::errc{} && result.ptr == end;
}

[[nodiscard]] auto env_or_default(const char *name, std::string fallback)
    -> std::string {
    const auto *value = std::getenv(name);
    return value == nullptr ? std::move(fallback) : std::string{value};
}

[[nodiscard]] auto parse_options(int argc, char **argv)
    -> std::optional<options> {
    options config{};
    config.data_root = env_or_default("REFRAIN_VANILLA_WORLDGEN", {});
    config.templates_root = env_or_default("REFRAIN_VANILLA_STRUCTURES", {});
    for (int index{1}; index < argc; ++index) {
        const std::string_view argument{argv[index]};
        if (index + 1 >= argc) {
            fmt::print(stderr, "bench-chunk-packet: missing value for {}\n",
                       argument);
            return std::nullopt;
        }
        const std::string_view value{argv[++index]};
        if (argument == "--data-root") {
            config.data_root = std::string{value};
        } else if (argument == "--tables") {
            config.tables_path = std::string{value};
        } else if (argument == "--protocol") {
            config.protocol_path = std::string{value};
        } else if (argument == "--templates") {
            config.templates_root = std::string{value};
        } else if (argument == "--biome") {
            config.biome = std::string{value};
        } else if (argument == "--seed") {
            std::int64_t parsed{0};
            if (!parse_integer(value, parsed)) {
                fmt::print(stderr, "bench-chunk-packet: invalid seed {}\n",
                           value);
                return std::nullopt;
            }
            config.seed = parsed;
        } else if (argument == "--chunks") {
            std::int64_t parsed{0};
            if (!parse_integer(value, parsed) || parsed <= 0) {
                fmt::print(stderr, "bench-chunk-packet: invalid chunks {}\n",
                           value);
                return std::nullopt;
            }
            config.chunks = static_cast<std::int32_t>(parsed);
        } else if (argument == "--tile-size") {
            std::int64_t parsed{0};
            if (!parse_integer(value, parsed) || parsed <= 0) {
                fmt::print(stderr, "bench-chunk-packet: invalid tile size {}\n",
                           value);
                return std::nullopt;
            }
            config.tile_size = static_cast<std::int32_t>(parsed);
        } else if (argument == "--repeat") {
            std::int64_t parsed{0};
            if (!parse_integer(value, parsed) || parsed <= 0) {
                fmt::print(stderr, "bench-chunk-packet: invalid repeat {}\n",
                           value);
                return std::nullopt;
            }
            config.repeat = static_cast<std::int32_t>(parsed);
        } else if (argument == "--output") {
            config.output = std::string{value};
        } else {
            fmt::print(stderr, "bench-chunk-packet: unknown argument {}\n",
                       argument);
            return std::nullopt;
        }
    }
    if (config.tables_path.empty() && !config.data_root.empty()) {
        config.tables_path =
            (std::filesystem::path{config.data_root} / ".." / "tables.rvtb")
                .lexically_normal()
                .string();
    }
    if (config.protocol_path.empty() && !config.data_root.empty()) {
        config.protocol_path = (std::filesystem::path{config.data_root} / ".." /
                                "protocol_registry.json")
                                   .lexically_normal()
                                   .string();
    }
    return config;
}

[[nodiscard]] auto square_side(std::int32_t chunks) -> std::int32_t {
    std::int32_t side{1};
    while (side * side < chunks) {
        ++side;
    }
    return side;
}

[[nodiscard]] auto milliseconds(clock_type::duration duration) -> double {
    return std::chrono::duration<double, std::milli>(duration).count();
}

[[nodiscard]] auto scratch_root() -> std::filesystem::path {
    const auto stamp{clock_type::now().time_since_epoch().count()};
    return std::filesystem::temp_directory_path() /
           fmt::format("refrain_bench_chunk_packet_{}", stamp);
}

auto hash_bytes(std::uint64_t hash, std::span<const std::byte> bytes)
    -> std::uint64_t {
    constexpr std::uint64_t prime{1099511628211ULL};
    for (const auto byte : bytes) {
        hash ^= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(byte));
        hash *= prime;
    }
    hash ^= bytes.size();
    hash *= prime;
    return hash;
}

struct emit_fn {
    std::ostream *stream{nullptr};

    void operator()(const std::string &line) const {
        fmt::print("{}\n", line);
        if (stream != nullptr) {
            *stream << line << '\n';
        }
    }
};

struct pass_result {
    std::uint64_t digest{14695981039346656037ULL};
    std::size_t bytes{0};
    double wall_ms{0.0};
    double digest_ms{0.0};
};

/// Time only `encode_full_chunk` (plus moving each result into a reusable
/// buffer); digest the encoded bytes afterwards so hashing does not dilute the
/// reported encode cost.
[[nodiscard]] auto encode_pass(const server::chunk_packet_source &source,
                               std::span<const world::chunk_pos> positions,
                               std::vector<std::vector<std::byte>> &packets)
    -> pass_result {
    packets.clear();
    const auto begin{clock_type::now()};
    pass_result result{};
    for (const auto position : positions) {
        auto packet{server::encode_full_chunk(source, position)};
        if (!packet) {
            fmt::print(stderr,
                       "bench-chunk-packet: encoding ({}, {}) failed: {}\n",
                       position.x, position.z, packet.error().message);
            std::abort();
        }
        result.bytes += packet->size();
        packets.push_back(std::move(*packet));
    }
    result.wall_ms = milliseconds(clock_type::now() - begin);
    const auto digest_begin{clock_type::now()};
    for (const auto &packet : packets) {
        result.digest = hash_bytes(result.digest, packet);
    }
    result.digest_ms = milliseconds(clock_type::now() - digest_begin);
    return result;
}

[[nodiscard]] auto adopt_columns(worldgen::chunk_generator &generator,
                                 sim::world &owner, std::int32_t side,
                                 std::int32_t origin_x, std::int32_t origin_z)
    -> std::vector<world::chunk_pos> {
    auto protos{generator.generate_area_tiled(
        worldgen::chunk_pos{.x = origin_x, .z = origin_z}, side, side, 1)};
    if (!protos) {
        fmt::print(stderr, "bench-chunk-packet: tile generation failed: {}\n",
                   protos.error().message);
        return {};
    }
    std::vector<std::pair<world::chunk_pos, world::chunk>> columns{};
    columns.reserve(protos->size());
    for (auto &proto : *protos) {
        if (proto == nullptr) {
            fmt::print(stderr,
                       "bench-chunk-packet: the generator returned an empty "
                       "column\n");
            return {};
        }
        const world::chunk_pos position{.x = proto->chunk_x(),
                                        .z = proto->chunk_z()};
        auto column{world::from_proto_chunk(*proto, generator.biome_names())};
        if (!column) {
            fmt::print(stderr,
                       "bench-chunk-packet: chunk conversion failed: "
                       "{}\n",
                       column.error().message);
            return {};
        }
        columns.emplace_back(position, std::move(*column));
    }
    std::sort(columns.begin(), columns.end(),
              [](const auto &left, const auto &right) {
                  return left.first < right.first;
              });
    std::vector<world::chunk_pos> positions{};
    positions.reserve(columns.size());
    for (auto &[position, column] : columns) {
        auto adopted{owner.insert_chunk(position, std::move(column))};
        if (!adopted) {
            fmt::print(stderr,
                       "bench-chunk-packet: chunk adoption failed: "
                       "{}\n",
                       adopted.error().message);
            return {};
        }
        positions.push_back(position);
    }
    return positions;
}

void emit_pass(const emit_fn &emit, std::string_view scenario,
               std::int32_t repeat_index, const options &config,
               const data::vanilla_tables &tables,
               const sim::block_registry &registry,
               std::size_t sections_per_column, std::size_t column_count,
               const pass_result &pass) {
    const auto per_column_ms{pass.wall_ms / static_cast<double>(column_count)};
    const auto per_section_us{per_column_ms * 1000.0 /
                              static_cast<double>(sections_per_column)};
    emit(fmt::format(
        "RESULT scenario={} repeat={} seed={} chunks={} tile={} "
        "tables_states={} registry_states={} chunk_digest={:016x} "
        "packet_bytes={} encode_ms={:.3f} encode_ms_per_column={:.4f} "
        "encode_us_per_section={:.2f} digest_ms={:.3f}",
        scenario, repeat_index, config.seed, column_count, config.tile_size,
        tables.state_count(), registry.size(), pass.digest, pass.bytes,
        pass.wall_ms, per_column_ms, per_section_us, pass.digest_ms));
}

} // namespace

auto main(int argc, char **argv) -> int {
    const auto parsed = parse_options(argc, argv);
    if (!parsed) {
        return 1;
    }
    const auto &config = *parsed;
    if (config.data_root.empty()) {
        return skip_message(
            "REFRAIN_VANILLA_WORLDGEN is not set and --data-root is absent");
    }
    if (!core::io::exists(config.tables_path)) {
        return skip_message(
            fmt::format("the content table container {} does not exist",
                        config.tables_path));
    }
    auto tables_bytes{core::io::read_file(config.tables_path)};
    if (!tables_bytes) {
        return skip_message(
            fmt::format("the content table container {} cannot be read: {}",
                        config.tables_path, tables_bytes.error().message));
    }
    auto tables{data::vanilla_tables::open(*tables_bytes)};
    if (!tables) {
        return skip_message(
            fmt::format("the content table container {} is invalid: {}",
                        config.tables_path, tables.error().message));
    }
    std::optional<net::registry_catalog> registries{};
    if (!config.protocol_path.empty() &&
        core::io::exists(config.protocol_path)) {
        auto loaded{net::registry_catalog::load(config.protocol_path)};
        if (loaded) {
            registries = std::move(*loaded);
        } else {
            fmt::print(stderr,
                       "bench-chunk-packet: protocol registry {} cannot be "
                       "loaded: {}\n",
                       config.protocol_path, loaded.error().message);
            return 1;
        }
    }

    auto created{
        worldgen::chunk_generator::create(worldgen::chunk_generator_config{
            .data_root = config.data_root,
            .templates_root = config.templates_root,
            .seed = config.seed,
            .kind = worldgen::dimension_kind::overworld,
            .fixed_biome = config.biome,
            .target = worldgen::generation_target::full,
            .tile_size = config.tile_size,
        })};
    if (!created) {
        fmt::print(stderr,
                   "bench-chunk-packet: chunk generator creation "
                   "failed: {}\n",
                   created.error().message);
        return 1;
    }
    auto generator = std::move(*created);

    std::ofstream output{};
    std::ostream *stream{nullptr};
    if (!config.output.empty()) {
        output.open(config.output, std::ios::app);
        if (!output) {
            fmt::print(stderr,
                       "bench-chunk-packet: cannot open output file "
                       "{}\n",
                       config.output);
            return 1;
        }
        stream = &output;
    }
    const emit_fn emit{.stream = stream};
    const auto side{square_side(config.chunks)};
    const auto root{scratch_root()};
    auto store{world::world_store::create(root.string())};
    if (!store) {
        fmt::print(stderr,
                   "bench-chunk-packet: cannot create the world store: "
                   "{}\n",
                   store.error().message);
        return 1;
    }
    auto owner{sim::world::attach(*store)};
    owner.set_block_light_table(sim::block_light_table::from_tables(*tables));
    const auto positions{adopt_columns(*generator, owner, side, 0, 0)};
    if (positions.size() !=
        static_cast<std::size_t>(side) * static_cast<std::size_t>(side)) {
        fmt::print(stderr,
                   "bench-chunk-packet: adopted {} columns, expected {}\n",
                   positions.size(), side * side);
        return 1;
    }
    auto port{server::make_borrowed_world_port(owner)};
    const server::chunk_packet_source source{
        .world = port.get(),
        .tables = &*tables,
        .registries = registries ? &*registries : nullptr,
    };
    const auto sections_per_column{static_cast<std::size_t>(
        source.max_section_y - source.min_section_y + 1)};
    fmt::print(
        "bench-chunk-packet: seed={} biome={} chunks={} tile={} "
        "repeat={} target=full tables={} protocol={}\n",
        config.seed, config.biome.empty() ? "(dimension source)" : config.biome,
        positions.size(), config.tile_size, config.repeat, config.tables_path,
        registries ? config.protocol_path : std::string{"none"});

    // One un-timed pass primes the encode tables and establishes the digest
    // that every timed pass must reproduce.
    std::vector<std::vector<std::byte>> packets{};
    packets.reserve(positions.size());
    const auto warm{encode_pass(source, positions, packets)};
    emit_pass(emit, "chunk_packet_warm", 0, config, *tables, owner.registry(),
              sections_per_column, positions.size(), warm);
    for (std::int32_t repeat{0}; repeat < config.repeat; ++repeat) {
        const auto pass{encode_pass(source, positions, packets)};
        if (pass.digest != warm.digest) {
            fmt::print(stderr,
                       "bench-chunk-packet: digest mismatch on repeat "
                       "{}: {:016x} != {:016x}\n",
                       repeat, pass.digest, warm.digest);
            return 1;
        }
        emit_pass(emit, "chunk_packet_encode", repeat, config, *tables,
                  owner.registry(), sections_per_column, positions.size(),
                  pass);
    }
    std::error_code error{};
    std::filesystem::remove_all(root, error);
    return 0;
}
