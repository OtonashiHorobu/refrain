// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/io.hpp>
#include <refrain/data/json.hpp>
#include <refrain/platform/file.hpp>
#include <refrain/worldgen/chunk/block_state_registry.hpp>
#include <refrain/worldgen/content.hpp>
#include <refrain/worldgen/density/density_router.hpp>
#include <refrain/worldgen/structure/structure_data.hpp>

#include "support/scratch_directory.hpp"
#include "support/vanilla_data.hpp"

#include <boost/ut.hpp>

#include <array>
#include <barrier>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>

using namespace boost::ut;
using namespace refrain::worldgen;

namespace {
namespace io = refrain::core::io;
using refrain::test_support::scratch_directory;

// Stored ZIP with one file, test/worldgen/a.json containing {}. Keeping the
// bytes fixed also lets us exercise extraction failure with a bad CRC.
constexpr char pack[] =
    "\x50\x4b\x03\x04\x14\x00\x00\x00\x00\x00\x00\x00\x21\x00"
    "\x43\xbf\xa6\xa3\x02\x00\x00\x00\x02\x00\x00\x00\x14\x00"
    "\x00\x00\x74\x65\x73\x74\x2f\x77\x6f\x72\x6c\x64\x67\x65"
    "\x6e\x2f\x61\x2e\x6a\x73\x6f\x6e\x7b\x7d\x50\x4b\x01\x02"
    "\x14\x03\x14\x00\x00\x00\x00\x00\x00\x00\x21\x00\x43\xbf"
    "\xa6\xa3\x02\x00\x00\x00\x02\x00\x00\x00\x14\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x80\x01\x00\x00\x00\x00"
    "\x74\x65\x73\x74\x2f\x77\x6f\x72\x6c\x64\x67\x65\x6e\x2f"
    "\x61\x2e\x6a\x73\x6f\x6e\x50\x4b\x05\x06\x00\x00\x00\x00"
    "\x01\x00\x01\x00\x42\x00\x00\x00\x34\x00\x00\x00\x00\x00";
constexpr std::string_view snapshot{pack, sizeof(pack) - 1};
} // namespace

suite<"worldgen/content"> worldgen_content_tests = [] {
    "worldgen ZIP refuses a blocked lock without cleaning another writer staging area"_test =
        [] {
            const scratch_directory dir;
            const auto path = dir.string() + "/pack.zip";
            expect(fatal(io::write_text(path, snapshot).has_value()));
            const auto first = materialize_worldgen_data(path);
            expect(fatal(first.has_value()));
            const auto store =
                io::parent_directory(io::parent_directory(*first));
            const auto lock = store + "/content/.lock";
            expect(
                fatal(io::create_directories(store + "/staging").has_value()));
            expect(fatal(io::write_text(lock, "blocked").has_value()));
            expect(!materialize_worldgen_data(path).has_value());
            expect(io::exists(store + "/staging"));
            expect(io::exists(*first + "/test/worldgen/a.json"));
        };

    "worldgen ZIP rejects a linked cache directory"_test = [] {
        const scratch_directory dir, other;
        const auto path = dir.string() + "/pack.zip";
        expect(fatal(io::write_text(path, snapshot).has_value()));
        std::error_code ec;
        std::filesystem::create_directory_symlink(
            other.path(), dir.path() / ".refrain-worldgen", ec);
        if (ec) {
            // Creating symbolic links can require an additional OS privilege.
            return;
        }
        const auto root = materialize_worldgen_data(path);
        expect(fatal(!root.has_value()));
        expect(root.error().code == refrain::error_code::permission_denied);
        expect(std::filesystem::is_empty(other.path()));
    };

    "worldgen ZIP reuses a complete generation and preserves old readers on repair"_test =
        [] {
            const scratch_directory dir;
            const auto path = dir.string() + "/pack.zip";
            expect(fatal(io::write_text(path, snapshot).has_value()));
            const auto first = materialize_worldgen_data(path);
            expect(fatal(first.has_value()));
            const auto generation = io::parent_directory(*first);
            const auto store = io::parent_directory(generation);
            const auto marker = generation + "/.ready";
            const auto digest = io::read_text(marker);
            expect(fatal(digest.has_value()));
            expect(digest->size() == 64U);
            expect(std::filesystem::path{store} ==
                   dir.path() / ".refrain-worldgen" / *digest);
            expect(refrain::platform::file::is_owner_private_directory(
                io::parent_directory(store)));
            expect(fatal(
                io::write_text(*first + "/sentinel", "keep").has_value()));
            expect(fatal(
                io::create_directories(store + "/staging/data").has_value()));
            expect(materialize_worldgen_data(path).value_or("") == *first);
            expect(io::exists(*first + "/sentinel"));
            expect(!io::exists(store + "/staging"));
            expect(fatal(io::write_text(marker, "wrong").has_value()));
            const auto repaired = materialize_worldgen_data(path);
            expect(fatal(repaired.has_value()));
            expect(*repaired != *first);
            expect(io::exists(*first + "/sentinel"));
            expect(!io::exists(*repaired + "/sentinel"));
            expect(io::read_text(*repaired + "/test/worldgen/a.json")
                       .value_or("") == "{}");
            expect(materialize_worldgen_data(path).value_or("") == *repaired);
            expect(fatal(io::remove_tree(*repaired).has_value()));
            const auto restored = materialize_worldgen_data(path);
            expect(fatal(restored.has_value()));
            expect(io::exists(*restored + "/test/worldgen/a.json"));
        };

    "worldgen ZIP concurrent callers share only their own data directory"_test =
        [] {
            const scratch_directory a, b;
            const std::array paths{a.string() + "/same.zip",
                                   b.string() + "/same.zip"};
            for (const auto &path : paths) {
                expect(fatal(io::write_text(path, snapshot).has_value()));
            }
            std::array<std::string, 6> roots;
            std::barrier start{static_cast<std::ptrdiff_t>(roots.size())};
            {
                std::array<std::jthread, 6> workers;
                for (std::size_t i = 0; i < workers.size(); ++i) {
                    workers[i] = std::jthread([&, i] {
                        start.arrive_and_wait();
                        roots[i] =
                            materialize_worldgen_data(paths[i % paths.size()])
                                .value_or("");
                    });
                }
            }
            expect(roots[0] != roots[1]);
            for (std::size_t i = 0; i < roots.size(); ++i) {
                expect(fatal(!roots[i].empty()));
                expect(roots[i] == roots[i % paths.size()]);
                expect(io::is_regular_file(roots[i] + "/test/worldgen/a.json"));
            }
            for (std::size_t i = 0; i < paths.size(); ++i) {
                const auto store =
                    io::parent_directory(io::parent_directory(roots[i]));
                expect(!io::exists(store + "/staging"));
                expect(!io::exists(store + "/content/.lock"));
            }
        };

    "worldgen ZIP failed extraction cleans staging and releases the lock"_test =
        [] {
            const scratch_directory dir;
            const auto path = dir.string() + "/pack.zip";
            std::string corrupt{snapshot};
            corrupt.at(corrupt.find("{}")) = '[';
            expect(fatal(io::write_text(path, corrupt).has_value()));
            expect(!materialize_worldgen_data(path).has_value());
            const auto cache = dir.string() + "/.refrain-worldgen";
            const auto stores = io::list_directory(cache);
            expect(fatal(stores && stores->size() == 1U));
            const auto store = cache + "/" + stores->front();
            expect(!io::exists(store + "/staging"));
            expect(!io::exists(store + "/content/.lock"));
            expect(!io::exists(store + "/0"));
            expect(fatal(io::write_text(path, snapshot).has_value()));
            expect(materialize_worldgen_data(path).has_value());
        };

    "the shipped snapshot materialises without the game directory"_test = [] {
        const auto snapshot = refrain::test_support::vanilla_data();
        if (!snapshot.available) {
            return;
        }
        const std::string archive = snapshot.path;
        const auto root = materialize_worldgen_data(archive);
        expect(root.has_value()) << "cannot materialise the snapshot";
        if (!root) {
            return;
        }
        const auto tags = load_block_tags(archive);
        expect(tags.has_value()) << "cannot load block tags";
        const auto structures = structure::load_structure_data(archive);
        expect(structures.has_value()) << "cannot load structure data";
        if (!structures) {
            return;
        }
        expect(structures->sets.size() >= 20U);
        const auto buried =
            structures->structures.find("minecraft:buried_treasure");
        expect(buried != structures->structures.end());
        if (buried != structures->structures.end()) {
            expect(structures->allows_biome(buried->second, "minecraft:beach"));
        }
        const auto settings = density::load_noise_settings(
            archive, "minecraft/overworld", algorithm::xoroshiro, 12345);
        expect(settings.has_value()) << "cannot load overworld noise settings";
        if (settings) {
            expect(settings->router.final_density != nullptr);
            expect(settings->sea_level == 63);
        }
    };

    "a missing snapshot reports the generation command"_test = [] {
        const auto root = materialize_worldgen_data(
            std::string{REFRAIN_SOURCE_DIR} + "/content/vanilla/26.3/missing");
        expect(!root.has_value());
        if (root) {
            return;
        }
        expect(root.error().code == refrain::error_code::not_found);
        expect(root.error().message.find("scripts/fetch-content.sh") !=
               std::string::npos);
    };

    "the manifest records the archive hash and entry count"_test = [] {
        const std::string directory =
            std::string{REFRAIN_SOURCE_DIR} + "/content/vanilla/26.3";
        // The manifest is generated together with the datapack.
        std::error_code error;
        if (!std::filesystem::is_regular_file(directory + "/MANIFEST.json",
                                              error)) {
            return;
        }
        auto manifest = refrain::data::json::value::parse_file(
            directory + "/MANIFEST.json");
        expect(manifest.has_value()) << "cannot read MANIFEST.json";
        if (!manifest) {
            return;
        }
        const auto *version = manifest->find("game_version");
        const auto *archive = manifest->find("datapack");
        const auto *hash = manifest->find("content_sha256");
        const auto *entries = manifest->find("entry_count");
        expect(version != nullptr && archive != nullptr && hash != nullptr &&
               entries != nullptr);
        if (version == nullptr || archive == nullptr || hash == nullptr ||
            entries == nullptr) {
            return;
        }
        expect(version->as_string() == "26.3");
        expect(archive->as_string() == "data");
        expect(hash->as_string()->size() == 64U);
        expect(entries->as_int64().value_or(0) > 1000);
    };
};
