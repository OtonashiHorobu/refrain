// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/world/migration.hpp>

#include <refrain/core/error.hpp>
#include <refrain/data/nbt.hpp>
#include <refrain/world/model.hpp>
#include <refrain/world/saved_data.hpp>
#include <refrain/world/store.hpp>
#include <refrain/world/version.hpp>

#include <fmt/format.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::world {
namespace {

namespace nbt = data::nbt;

/// Saved-data record that carries the world generation seed.
constexpr std::string_view generator_settings_object =
    "global/data/minecraft/world_gen_settings.dat";
constexpr std::string_view saved_data_prefix = "global/data/";
constexpr std::string_view player_data_kind = "playerdata";

[[nodiscard]] auto failing(error_code code, std::string message)
    -> std::unexpected<error> {
    return std::unexpected{make_error(code, std::move(message))};
}

/// One player NBT record read into memory before the rewrite phase.
struct player_record {
    std::string key;
    nbt::value document;
};

/// One saved-data record under `global/data/`.
struct saved_data_record {
    std::string path;
    nbt::value document;
};

[[nodiscard]] auto prefix_failure(std::string_view what, const error &failure)
    -> error {
    return make_error(failure.code,
                      fmt::format("{}: {}", what, failure.message),
                      failure.location);
}

[[nodiscard]] auto require_int_version(const nbt::value &document,
                                       std::string_view what)
    -> result<std::int32_t> {
    const auto *version{document.get("DataVersion")};
    if (version == nullptr) {
        return failing(error_code::parse_error,
                       fmt::format("{} has no DataVersion", what));
    }
    const auto value{version->as_int()};
    if (!value) {
        return failing(error_code::parse_error,
                       fmt::format("{} DataVersion is not an integer", what));
    }
    return *value;
}

[[nodiscard]] auto encode_nbt(const nbt::value &document)
    -> result<std::vector<std::byte>> {
    return nbt::write(document, "", nbt::compression::none);
}

} // namespace

auto plan_data_migration(std::int32_t from_version, std::int32_t to_version)
    -> result<data_migration_plan> {
    auto fixes{plan_datafix(from_version, to_version)};
    if (!fixes) {
        return std::unexpected{std::move(fixes.error())};
    }
    data_migration_plan plan{
        .from_version = from_version,
        .to_version = to_version,
    };
    if (from_version < to_version) {
        // The reference fix steps plus the version stamp written last.
        plan.steps = fixes->steps + 1;
    }
    return plan;
}

auto migrate_world_data(std::string_view root, std::int32_t from_version,
                        std::int32_t to_version,
                        const data_migration_options &options)
    -> result<data_migration_report> {
    if (root.empty()) {
        return failing(error_code::invalid_argument, "world path is empty");
    }
    auto plan{plan_data_migration(from_version, to_version)};
    if (!plan) {
        return std::unexpected{std::move(plan.error())};
    }
    const std::string base{root};
    auto opened{options.dry_run ? world_store::open_read_only(base)
                                : world_store::open(base)};
    if (!opened) {
        return std::unexpected{std::move(opened.error())};
    }
    auto &store{*opened};

    data_migration_report report{
        .from_version = from_version,
        .to_version = to_version,
        .steps = plan->steps,
        .dry_run = options.dry_run,
    };

    // --- level record ------------------------------------------------------
    auto meta_payload{store.read_meta()};
    if (!meta_payload) {
        return std::unexpected{std::move(meta_payload.error())};
    }
    auto meta_document{nbt::read(*meta_payload)};
    if (!meta_document) {
        return std::unexpected{std::move(meta_document.error())};
    }
    auto *level{meta_document->get("level")};
    if (level == nullptr || level->as_compound() == nullptr) {
        return failing(error_code::parse_error,
                       fmt::format("world '{}' level record has no 'level' "
                                   "compound",
                                   base));
    }
    const auto recorded{require_int_version(*level, "level record")};
    if (!recorded) {
        return std::unexpected{
            prefix_failure(fmt::format("world '{}'", base), recorded.error())};
    }
    if (*recorded == to_version) {
        // Already upgraded: a second open is a no-op, no record is read again.
        report.steps = 0;
        report.no_op = true;
        return report;
    }
    if (*recorded != from_version) {
        return failing(
            error_code::parse_error,
            fmt::format("world '{}' records data version {} but migration was "
                        "requested from {}",
                        base, *recorded, from_version));
    }
    if (const auto *meta_version{meta_document->get("data_version")};
        meta_version != nullptr) {
        const auto value{meta_version->as_int()};
        if (!value) {
            return failing(
                error_code::parse_error,
                fmt::format("world '{}' meta data_version is not an integer",
                            base));
        }
        if (*value != from_version && *value != to_version) {
            return failing(
                error_code::version_mismatch,
                fmt::format("world '{}' meta records data version {} while "
                            "its level record records {}",
                            base, *value, *recorded));
        }
    }
    {
        auto fixed{fix_document(*level, datafix_type::level, from_version,
                                to_version)};
        if (!fixed) {
            return std::unexpected{prefix_failure(
                fmt::format("world '{}' level record", base), fixed.error())};
        }
    }

    // --- saved data --------------------------------------------------------
    auto object_paths{store.objects().list(saved_data_prefix)};
    if (!object_paths) {
        return std::unexpected{std::move(object_paths.error())};
    }
    std::vector<saved_data_record> saved_data;
    bool generator_settings_found{false};
    for (const auto &path : *object_paths) {
        if (!path.ends_with(".dat")) {
            continue;
        }
        auto bytes{store.objects().read(path)};
        if (!bytes) {
            return std::unexpected{prefix_failure(
                fmt::format("world '{}' saved data '{}'", base, path),
                bytes.error())};
        }
        auto document{nbt::read(*bytes)};
        if (!document || document->as_compound() == nullptr) {
            return failing(
                error_code::parse_error,
                fmt::format("world '{}' saved data '{}' is not a valid NBT "
                            "compound",
                            base, path));
        }
        const auto *raw_version{document->get("DataVersion")};
        if (raw_version != nullptr) {
            const auto value{raw_version->as_int()};
            if (!value) {
                return failing(
                    error_code::parse_error,
                    fmt::format("world '{}' saved data '{}' DataVersion is not "
                                "an integer",
                                base, path));
            }
            if (*value > to_version) {
                return failing(
                    error_code::version_mismatch,
                    fmt::format("world '{}' saved data '{}' records data "
                                "version {}, newer than the migration target "
                                "{}",
                                base, path, *value, to_version));
            }
            if (*value < from_version) {
                return failing(
                    error_code::version_mismatch,
                    fmt::format("world '{}' saved data '{}' records data "
                                "version {}, older than the world's {}",
                                base, path, *value, from_version));
            }
        }
        {
            auto fixed{fix_document(*document, saved_data_type(path),
                                    from_version, to_version)};
            if (!fixed) {
                return std::unexpected{prefix_failure(
                    fmt::format("world '{}' saved data '{}'", base, path),
                    fixed.error())};
            }
        }
        if (path == generator_settings_object) {
            generator_settings_found = true;
            const auto *data{document->get("data")};
            if (data == nullptr || data->as_compound() == nullptr) {
                return failing(
                    error_code::parse_error,
                    fmt::format("world '{}' generator settings '{}' has no "
                                "'data' compound",
                                base, path));
            }
            const auto *seed{data->get("seed")};
            if (seed == nullptr || (!seed->as_long() && !seed->as_int())) {
                return failing(
                    error_code::parse_error,
                    fmt::format("world '{}' generator settings '{}' has no "
                                "integer 'seed'",
                                base, path));
            }
        }
        saved_data.push_back(
            saved_data_record{.path = path, .document = std::move(*document)});
    }
    if (!generator_settings_found) {
        return failing(
            error_code::not_found,
            fmt::format("world '{}' has no generator settings record '{}'; "
                        "the seed cannot be migrated without it",
                        base, generator_settings_object));
    }

    // --- player records ----------------------------------------------------
    auto player_keys{store.blobs().list(player_data_kind)};
    if (!player_keys) {
        return std::unexpected{std::move(player_keys.error())};
    }
    std::vector<player_record> players;
    players.reserve(player_keys->size());
    for (const auto &key : *player_keys) {
        auto bytes{store.blobs().read(player_data_kind, key)};
        if (!bytes) {
            return std::unexpected{prefix_failure(
                fmt::format("world '{}' player record '{}'", base, key),
                bytes.error())};
        }
        auto document{nbt::read(*bytes)};
        if (!document || document->as_compound() == nullptr) {
            return failing(
                error_code::parse_error,
                fmt::format("world '{}' player record '{}' is not a valid NBT "
                            "compound",
                            base, key));
        }
        const auto version{require_int_version(
            *document, fmt::format("player record '{}'", key))};
        if (!version) {
            return std::unexpected{prefix_failure(
                fmt::format("world '{}'", base), version.error())};
        }
        if (*version > to_version) {
            return failing(
                error_code::version_mismatch,
                fmt::format("world '{}' player record '{}' records data "
                            "version {}, newer than the migration target {}",
                            base, key, *version, to_version));
        }
        if (*version < from_version) {
            return failing(
                error_code::version_mismatch,
                fmt::format("world '{}' player record '{}' records data "
                            "version {}, older than the world's {}",
                            base, key, *version, from_version));
        }
        players.push_back(
            player_record{.key = key, .document = std::move(*document)});
    }

    // --- chunks ------------------------------------------------------------
    // TODO: entity and POI chunk blobs are opaque and this build does not
    // persist them yet, so a world it wrote has none to migrate. Once entity
    // persistence lands they need the same DataFixer pass the Anvil importer
    // runs, before those record types can be claimed as covered.
    auto positions{store.chunk_positions()};
    if (!positions) {
        return std::unexpected{std::move(positions.error())};
    }
    report.chunks_scanned = positions->size();
    for (const auto &pos : *positions) {
        auto chunk{store.read_chunk(pos)};
        if (!chunk) {
            return std::unexpected{prefix_failure(
                fmt::format("world '{}' chunk {}", base, format_chunk_pos(pos)),
                chunk.error())};
        }
        bool changed{false};
        for (std::size_t index{0}; index < chunk->block_entities.size();
             ++index) {
            auto &bytes{chunk->block_entities[index]};
            auto document{nbt::read(bytes)};
            if (!document || document->as_compound() == nullptr) {
                return failing(
                    error_code::parse_error,
                    fmt::format("world '{}' chunk {} block entity {} is not a "
                                "valid NBT compound",
                                base, format_chunk_pos(pos), index));
            }
            auto fixed{fix_document(*document, datafix_type::chunk,
                                    from_version, to_version)};
            if (!fixed) {
                return std::unexpected{prefix_failure(
                    fmt::format("world '{}' chunk {} block entity {}", base,
                                format_chunk_pos(pos), index),
                    fixed.error())};
            }
            if (!fixed->changed) {
                continue;
            }
            auto encoded{encode_nbt(*document)};
            if (!encoded) {
                return std::unexpected{prefix_failure(
                    fmt::format("world '{}' chunk {} block entity {}", base,
                                format_chunk_pos(pos), index),
                    encoded.error())};
            }
            if (encoded->size() > max_payload_bytes) {
                return failing(
                    error_code::parse_error,
                    fmt::format("world '{}' chunk {} block entity {} grew to "
                                "{} bytes (limit {})",
                                base, format_chunk_pos(pos), index,
                                encoded->size(), max_payload_bytes));
            }
            bytes.assign(encoded->begin(), encoded->end());
            changed = true;
        }
        if (!changed) {
            continue;
        }
        ++report.chunks_migrated;
        if (!options.dry_run) {
            if (auto written{store.write_chunk(pos, *chunk)}; !written) {
                return std::unexpected{
                    prefix_failure(fmt::format("world '{}' chunk {}", base,
                                               format_chunk_pos(pos)),
                                   written.error())};
            }
        }
    }

    // --- player records: item steps and version stamp ----------------------
    report.player_records_scanned = players.size();
    for (auto &record : players) {
        auto fixed{fix_document(record.document, datafix_type::player,
                                from_version, to_version)};
        if (!fixed) {
            return std::unexpected{prefix_failure(
                fmt::format("world '{}' player record '{}'", base, record.key),
                fixed.error())};
        }
        bool changed{fixed->changed};
        auto *version{record.document.get("DataVersion")};
        if (version != nullptr && version->as_int() != to_version) {
            static_cast<void>(
                record.document.set("DataVersion", nbt::make_int(to_version)));
            changed = true;
        }
        if (!changed) {
            continue;
        }
        ++report.player_records_migrated;
        if (options.dry_run) {
            continue;
        }
        auto encoded{encode_nbt(record.document)};
        if (!encoded) {
            return std::unexpected{prefix_failure(
                fmt::format("world '{}' player record '{}'", base, record.key),
                encoded.error())};
        }
        if (auto written{
                store.blobs().write(player_data_kind, record.key, *encoded)};
            !written) {
            return std::unexpected{prefix_failure(
                fmt::format("world '{}' player record '{}'", base, record.key),
                written.error())};
        }
    }

    // --- saved data: version stamp ----------------------------------------
    for (auto &record : saved_data) {
        const auto *raw{record.document.get("DataVersion")};
        const auto current{raw != nullptr ? raw->as_int()
                                          : std::optional<std::int32_t>{}};
        if (current.has_value() && *current == to_version) {
            continue;
        }
        static_cast<void>(
            record.document.set("DataVersion", nbt::make_int(to_version)));
        if (options.dry_run) {
            continue;
        }
        auto encoded{encode_nbt(record.document)};
        if (!encoded) {
            return std::unexpected{prefix_failure(
                fmt::format("world '{}' saved data '{}'", base, record.path),
                encoded.error())};
        }
        if (auto written{store.objects().write(record.path, *encoded,
                                               object_media::nbt)};
            !written) {
            return std::unexpected{prefix_failure(
                fmt::format("world '{}' saved data '{}'", base, record.path),
                written.error())};
        }
    }

    if (options.dry_run) {
        return report;
    }

    // Chunk regions and blob segments are committed before the version stamp
    // below: the stamp is the marker a later open trusts, so it is written
    // only after every upgraded record is durable.
    if (auto committed{store.commit()}; !committed) {
        return std::unexpected{
            prefix_failure(fmt::format("world '{}'", base), committed.error())};
    }

    // --- version stamp -----------------------------------------------------
    static_cast<void>(level->set("DataVersion", nbt::make_int(to_version)));
    static_cast<void>(
        meta_document->set("data_version", nbt::make_int(to_version)));
    auto stamped{encode_nbt(*meta_document)};
    if (!stamped) {
        return std::unexpected{prefix_failure(
            fmt::format("world '{}' level record", base), stamped.error())};
    }
    if (auto written{store.write_meta(*stamped)}; !written) {
        return std::unexpected{prefix_failure(
            fmt::format("world '{}' level record", base), written.error())};
    }
    return report;
}

} // namespace refrain::world
