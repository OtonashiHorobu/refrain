// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/worldgen/content.hpp>

#include <refrain/archive/zip.hpp>
#include <refrain/core/io.hpp>
#include <refrain/data/checksum.hpp>
#include <refrain/data/path.hpp>
#include <refrain/data/store_lock.hpp>
#include <refrain/platform/file.hpp>

#include <cstdint>
#include <span>
#include <string>

namespace refrain::worldgen {

namespace {

auto is_zip(std::string_view path) -> bool {
    return path.size() > 4 && path.substr(path.size() - 4) == ".zip";
}

namespace io = core::io;
using data::join_path;

// The ZIP reader opens by path. Give it the exact bytes we hashed, even if
// the operator replaces the source archive during extraction.
auto unpack(std::span<const std::byte> bytes, const std::string &stage)
    -> status {
    const auto input = join_path(stage, "input.zip");
    const auto tree = join_path(stage, "data");
    if (auto created = io::create_directories(tree); !created) {
        return created;
    }
    if (auto written = io::write_file(input, bytes); !written) {
        return written;
    }
    auto reader = archive::zip_reader::open(input);
    if (!reader) {
        return std::unexpected{reader.error()};
    }
    std::uint64_t remaining = 1024ULL * 1024ULL * 1024ULL;
    for (const auto &entry : reader->entries()) {
        if (entry.directory) {
            continue;
        }
        if (entry.size > remaining) {
            return std::unexpected{
                make_error(error_code::limit_exceeded,
                           "worldgen: expanded snapshot exceeds 1GiB")};
        }
        remaining -= entry.size;
        if (auto extracted = reader->extract(entry, tree); !extracted) {
            return extracted;
        }
    }
    return status_ok();
}

auto publish(std::span<const std::byte> bytes, const std::string &stage,
             const std::string &target, std::string_view digest) -> status {
    if (auto extracted = unpack(bytes, stage); !extracted) {
        return extracted;
    }
    if (auto removed = io::remove_tree(join_path(stage, "input.zip"));
        !removed) {
        return removed;
    }
    if (auto ready = io::atomic_write_text(join_path(stage, ".ready"), digest);
        !ready) {
        return ready;
    }
    return io::rename_path(stage, target);
}

} // namespace

auto materialize_worldgen_data(std::string_view path) -> result<std::string> {
    if (!is_zip(path)) {
        if (!core::io::is_directory(path)) {
            return std::unexpected{
                make_error(error_code::not_found,
                           "worldgen: datapack snapshot '" + std::string{path} +
                               "' is missing; run scripts/fetch-content.sh "
                               "<server.jar>")};
        }
        return std::string{path};
    }
    auto archive_bytes{
        core::io::read_file(path, {.max_bytes = 256ULL * 1024ULL * 1024ULL,
                                   .allow_symlink = false})};
    if (!archive_bytes) {
        return std::unexpected{archive_bytes.error()};
    }
    const auto digest{data::to_hex(data::blake3(*archive_bytes))};
    const auto cache =
        join_path(io::parent_directory(path), ".refrain-worldgen");
    const auto store = join_path(cache, digest);
    const auto linked = io::has_symlink_component(join_path(
        join_path(store, "content"), data::content_store_lock_directory_name));
    if (!linked) {
        return std::unexpected{linked.error()};
    }
    if (*linked) {
        return std::unexpected{
            make_error(error_code::permission_denied,
                       "worldgen: refusing a linked cache path: " + store)};
    }
    if (auto created = platform::file::create_private_directory(cache);
        !created) {
        return std::unexpected{created.error()};
    }
    auto writer = data::store_lock::acquire(store, 60000, {});
    if (!writer) {
        return std::unexpected{writer.error()};
    }
    const auto stage = join_path(store, "staging");
    if (auto cleaned = io::remove_tree(stage); !cleaned) {
        return std::unexpected{cleaned.error()};
    }

    // Loaders keep paths after releasing the lock. Never remove or rewrite a
    // published tree, even if its marker is damaged. Bound repeated repairs.
    for (unsigned generation = 0; generation < 16; ++generation) {
        const auto target = join_path(store, std::to_string(generation));
        const auto tree = join_path(target, "data");
        const auto state = io::status_at(target);
        if (!state) {
            return std::unexpected{state.error()};
        }
        if (state->symlink || state->exists) {
            if (state->directory && !state->symlink && !io::is_symlink(tree) &&
                io::is_directory(tree)) {
                const auto marker = io::read_text(
                    join_path(target, ".ready"),
                    {.max_bytes = digest.size(), .allow_symlink = false});
                if (marker && *marker == digest) {
                    return tree;
                }
            }
            continue;
        }
        if (auto published = publish(*archive_bytes, stage, target, digest);
            !published) {
            if (auto cleaned = io::remove_tree(stage); !cleaned) {
                return std::unexpected{make_error(
                    published.error().code,
                    std::string{published.error().message} +
                        "; failed to clean the worldgen staging tree: " +
                        cleaned.error().message)};
            }
            return std::unexpected{published.error()};
        }
        return tree;
    }
    return std::unexpected{make_error(error_code::limit_exceeded,
                                      "worldgen: no usable snapshot in " +
                                          store + "; clear the cache offline")};
}

} // namespace refrain::worldgen
