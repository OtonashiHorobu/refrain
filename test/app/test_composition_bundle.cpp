// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Self-contained composition bundles: packaging, verification of the recorded
// profile/build id/lock/composition digest and discovery precedence between
// explicit, working-directory and executable-relative paths.

#include <refrain/app/mod_profile.hpp>

#include <refrain/core/io.hpp>
#include <refrain/core/version.hpp>
#include <refrain/mod/discovery.hpp>
#include <refrain/platform/process.hpp>
#include <refrain/platform/subprocess.hpp>

#include "support/scratch_directory.hpp"

#include <boost/ut.hpp>

#include <fmt/format.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace boost::ut;

namespace app = refrain::app;
namespace io = refrain::core::io;
namespace mod = refrain::mod;
namespace fs = std::filesystem;

constexpr std::string_view gamepack_id{"example.bundle"};
constexpr std::string_view gamepack_version{"1.0.0"};

[[nodiscard]] auto same_file(const fs::path &left, const fs::path &right)
    -> bool {
    std::error_code error;
    const auto equivalent{fs::equivalent(left, right, error)};
    return !error && equivalent;
}

void write_file(const fs::path &path, std::string_view text) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    expect(!error);
    expect(io::write_text(path.string(), text).has_value());
}

[[nodiscard]] auto make_gamepack(const fs::path &path,
                                 std::string_view id = gamepack_id,
                                 std::string_view version = gamepack_version)
    -> std::string {
    const auto text{fmt::format("[gamepack]\n"
                                "id = \"{}\"\n"
                                "version = \"{}\"\n"
                                "side = \"server\"\n"
                                "abi = \"1\"\n"
                                "auto_scan = true\n"
                                "[mods]\n"
                                "list = []\n",
                                id, version)};
    write_file(path, text);
    return path.string();
}

[[nodiscard]] auto make_lock(const fs::path &path, std::string_view id,
                             std::string_view version, std::string_view profile,
                             std::string_view build_id) -> mod::mod_lock {
    mod::mod_lock lock{};
    lock.gamepack_id = std::string{id};
    lock.gamepack_version = std::string{version};
    lock.profile = std::string{profile};
    lock.build_id = std::string{build_id};
    expect(mod::write_mod_lock(path.string(), lock).has_value());
    return lock;
}

[[nodiscard]] auto pack_fixture(const fs::path &scratch, const fs::path &out,
                                const fs::path &root = {},
                                const fs::path &content = {})
    -> refrain::result<app::composition_bundle> {
    const auto source{scratch / "source"};
    const auto gamepack{make_gamepack(source / "gamepack" / "gamepack.toml")};
    [[maybe_unused]] const auto lock{make_lock(
        source / "gamepack" / "mods.lock", gamepack_id, gamepack_version,
        refrain::version::mod_profile, refrain::version::mod_build_id)};
    if (!root.empty()) {
        write_file(root / "mods" / "example.mod" / "1.0.0.json", "{}");
    }
    if (!content.empty()) {
        write_file(content / "vanilla" / "26.3" / "report.txt", "synthetic");
    }
    return app::pack_composition_bundle(
        {.gamepack = gamepack,
         .lock = (source / "gamepack" / "mods.lock").string(),
         .roots = root.empty() ? std::vector<std::string>{}
                               : std::vector<std::string>{root.string()},
         .content_root = content.empty() ? std::string{} : content.string(),
         .out = out.string()});
}

const suite composition_bundle_tests = [] {
    "bundle/pack and load round-trips the recorded composition"_test = [] {
        refrain::test_support::scratch_directory scratch{};
        const auto root{scratch.path() / "store"};
        const auto content{scratch.path() / "content-root"};
        const auto out{scratch.path() / "bundle"};
        auto packed{pack_fixture(scratch.path(), out, root, content)};
        expect(packed.has_value()) << (packed ? "" : packed.error().message);
        if (!packed) {
            return;
        }
        auto loaded{app::load_composition_bundle(out.string())};
        expect(loaded.has_value()) << (loaded ? "" : loaded.error().message);
        if (!loaded) {
            return;
        }
        expect(same_file(loaded->root, out));
        expect(same_file(loaded->manifest, out / "bundle.toml"));
        expect(loaded->profile == refrain::version::mod_profile);
        expect(loaded->build_id == refrain::version::mod_build_id);
        expect(loaded->composition_digest == packed->composition_digest);
        expect(loaded->composition_digest.size() == 64);
        expect(fs::exists(loaded->gamepack));
        expect(fs::exists(loaded->lock));
        expect(loaded->roots.size() == 1);
        if (loaded->roots.size() == 1) {
            expect(fs::exists(fs::path{loaded->roots[0]} / "mods" /
                              "example.mod" / "1.0.0.json"));
        }
        expect(!loaded->content_root.empty());
        if (!loaded->content_root.empty()) {
            expect(fs::exists(fs::path{loaded->content_root} / "vanilla" /
                              "26.3" / "report.txt"));
        }
    };

    "bundle/discovery prefers explicit over cwd over executable paths"_test =
        [] {
            refrain::test_support::scratch_directory scratch{};
            const auto working{scratch.path() / "working"};
            const auto install{scratch.path() / "install"};
            const auto explicit_bundle{scratch.path() / "explicit"};
            const auto cwd_bundle{working / "composition.bundle"};
            const auto exe_bundle{install / "composition.bundle"};
            std::error_code error;
            expect(fs::create_directories(working, error));
            expect(!error);
            expect(fs::create_directories(install / "bin", error));
            expect(!error);
            expect(pack_fixture(scratch.path() / "a", explicit_bundle)
                       .has_value());
            expect(pack_fixture(scratch.path() / "b", cwd_bundle).has_value());
            expect(pack_fixture(scratch.path() / "c", exe_bundle).has_value());

            auto explicit_found{app::discover_composition_bundle(
                {.working_directory = working.string(),
                 .executable = (install / "bin" / "refrain-server").string(),
                 .bundle = explicit_bundle.string()})};
            expect(explicit_found.has_value() && explicit_found->has_value());
            if (explicit_found && explicit_found->has_value()) {
                expect(same_file((*explicit_found)->root, explicit_bundle));
            }

            auto cwd_found{app::discover_composition_bundle(
                {.working_directory = working.string(),
                 .executable = (install / "bin" / "refrain-server").string()})};
            expect(cwd_found.has_value() && cwd_found->has_value());
            if (cwd_found && cwd_found->has_value()) {
                expect(same_file((*cwd_found)->root, cwd_bundle));
            }

            const auto empty_working{scratch.path() / "empty"};
            expect(fs::create_directories(empty_working, error));
            expect(!error);
            auto exe_found{app::discover_composition_bundle(
                {.working_directory = empty_working.string(),
                 .executable = (install / "bin" / "refrain-server").string()})};
            expect(exe_found.has_value() && exe_found->has_value());
            if (exe_found && exe_found->has_value()) {
                expect(same_file((*exe_found)->root, exe_bundle));
            }

            auto none_found{app::discover_composition_bundle(
                {.working_directory = empty_working.string(),
                 .executable =
                     (scratch.path() / "elsewhere" / "bin" / "refrain-server")
                         .string()})};
            expect(none_found.has_value());
            if (none_found) {
                expect(!none_found->has_value());
            }
        };

    "bundle/invalid cwd bundle fails closed before executable fallback"_test =
        [] {
            refrain::test_support::scratch_directory scratch{};
            const auto working{scratch.path() / "working"};
            const auto install{scratch.path() / "install"};
            const auto cwd_bundle{working / "composition.bundle"};
            const auto exe_bundle{install / "composition.bundle"};
            expect(pack_fixture(scratch.path() / "a", cwd_bundle).has_value());
            expect(pack_fixture(scratch.path() / "b", exe_bundle).has_value());
            write_file(cwd_bundle / "bundle.toml", "format_version = 2\n");
            auto found{app::discover_composition_bundle(
                {.working_directory = working.string(),
                 .executable = (install / "bin" / "refrain-server").string()})};
            expect(!found.has_value());
            if (!found) {
                expect(found.error().code ==
                       refrain::error_code::version_mismatch);
            }
        };

    "bundle/profile and build id mismatches fail closed"_test = [] {
        refrain::test_support::scratch_directory scratch{};
        const auto out{scratch.path() / "bundle"};
        expect(pack_fixture(scratch.path(), out).has_value());
        auto original{io::read_text((out / "bundle.toml").string())};
        expect(original.has_value());
        if (!original) {
            return;
        }
        const auto profile_line{
            fmt::format("profile = \"{}\"", refrain::version::mod_profile)};
        const auto build_line{
            fmt::format("build_id = \"{}\"", refrain::version::mod_build_id)};
        auto tampered{*original};
        const auto at{tampered.find(profile_line)};
        expect(at != std::string::npos);
        if (at != std::string::npos) {
            tampered.replace(at, profile_line.size(),
                             "profile = \"another-profile\"");
            write_file(out / "bundle.toml", tampered);
            auto refused{app::load_composition_bundle(out.string())};
            expect(!refused.has_value());
            if (!refused) {
                expect(refused.error().code ==
                       refrain::error_code::version_mismatch);
                expect(refused.error().message.find("another-profile") !=
                       std::string::npos);
                expect(refused.error().message.find("build profile") !=
                       std::string::npos);
            }
        }
        tampered = *original;
        const auto build_at{tampered.find(build_line)};
        expect(build_at != std::string::npos);
        if (build_at != std::string::npos) {
            tampered.replace(build_at, build_line.size(),
                             "build_id = \"0000000000000000\"");
            write_file(out / "bundle.toml", tampered);
            auto refused{app::load_composition_bundle(out.string())};
            expect(!refused.has_value());
            if (!refused) {
                expect(refused.error().code ==
                       refrain::error_code::version_mismatch);
                expect(refused.error().message.find("0000000000000000") !=
                       std::string::npos);
                expect(refused.error().message.find("this binary is build") !=
                       std::string::npos);
            }
        }
    };

    "bundle/composition digest mismatch fails closed"_test = [] {
        refrain::test_support::scratch_directory scratch{};
        const auto out{scratch.path() / "bundle"};
        expect(pack_fixture(scratch.path(), out).has_value());
        auto text{io::read_text((out / "bundle.toml").string())};
        expect(text.has_value());
        if (!text) {
            return;
        }
        const auto prefix{std::string{"composition_digest = \""}};
        const auto at{text->find(prefix)};
        expect(at != std::string::npos);
        if (at == std::string::npos) {
            return;
        }
        const auto digest_start{at + prefix.size()};
        text->replace(digest_start, 64, std::string(64, '0'));
        write_file(out / "bundle.toml", *text);
        auto refused{app::load_composition_bundle(out.string())};
        expect(!refused.has_value());
        if (!refused) {
            expect(refused.error().code ==
                   refrain::error_code::version_mismatch);
            expect(refused.error().message.find(
                       "composition digest mismatch") != std::string::npos);
        }
    };

    "bundle/lock profile mismatch fails closed"_test = [] {
        refrain::test_support::scratch_directory scratch{};
        const auto out{scratch.path() / "bundle"};
        const auto gamepack{make_gamepack(out / "gamepack" / "gamepack.toml")};
        const auto lock{make_lock(out / "mods.lock", gamepack_id,
                                  gamepack_version, "another-profile",
                                  refrain::version::mod_build_id)};
        write_file(out / "bundle.toml",
                   fmt::format("format_version = 1\n"
                               "profile = \"{}\"\n"
                               "build_id = \"{}\"\n"
                               "composition_digest = \"{}\"\n"
                               "gamepack = \"gamepack/gamepack.toml\"\n"
                               "lock = \"mods.lock\"\n",
                               refrain::version::mod_profile,
                               refrain::version::mod_build_id,
                               lock.fingerprint()));
        auto refused{app::load_composition_bundle(out.string())};
        expect(!refused.has_value());
        if (!refused) {
            expect(refused.error().code ==
                   refrain::error_code::version_mismatch);
            expect(refused.error().message.find("another-profile") !=
                   std::string::npos);
            expect(refused.error().message.find("mods.lock") !=
                   std::string::npos);
        }
    };

    "bundle/rejects unknown keys, unsupported versions and escaping paths"_test =
        [] {
            refrain::test_support::scratch_directory scratch{};
            const auto out{scratch.path() / "bundle"};
            expect(pack_fixture(scratch.path(), out).has_value());
            auto original{io::read_text((out / "bundle.toml").string())};
            expect(original.has_value());
            if (!original) {
                return;
            }
            write_file(out / "bundle.toml", *original + "unexpected = true\n");
            auto unknown{app::load_composition_bundle(out.string())};
            expect(!unknown.has_value());
            if (!unknown) {
                expect(unknown.error().code ==
                       refrain::error_code::parse_error);
                expect(unknown.error().message.find("unknown key") !=
                       std::string::npos);
            }

            auto version{*original};
            version.replace(0, 18, "format_version = 2");
            write_file(out / "bundle.toml", version);
            auto unsupported{app::load_composition_bundle(out.string())};
            expect(!unsupported.has_value());
            if (!unsupported) {
                expect(unsupported.error().code ==
                       refrain::error_code::version_mismatch);
                expect(unsupported.error().message.find("format_version") !=
                       std::string::npos);
            }

            auto escaping{*original};
            const auto key{"gamepack = \"gamepack/gamepack.toml\""};
            const auto at{escaping.find(key)};
            expect(at != std::string::npos);
            if (at != std::string::npos) {
                escaping.replace(at, std::string_view{key}.size(),
                                 "gamepack = \"../outside.toml\"");
                write_file(out / "bundle.toml", escaping);
                auto refused{app::load_composition_bundle(out.string())};
                expect(!refused.has_value());
                if (!refused) {
                    expect(refused.error().code ==
                           refrain::error_code::parse_error);
                    expect(refused.error().message.find("..") !=
                           std::string::npos);
                }
            }
        };

    "bundle/missing manifest and missing embedded inputs fail closed"_test =
        [] {
            refrain::test_support::scratch_directory scratch{};
            auto missing{app::load_composition_bundle(
                (scratch.path() / "absent").string())};
            expect(!missing.has_value());
            if (!missing) {
                expect(missing.error().code == refrain::error_code::not_found);
            }
            const auto out{scratch.path() / "bundle"};
            expect(pack_fixture(scratch.path(), out).has_value());
            std::error_code error;
            fs::remove(out / "mods.lock", error);
            expect(!error);
            auto absent{app::load_composition_bundle(out.string())};
            expect(!absent.has_value());
            if (!absent) {
                expect(absent.error().code == refrain::error_code::not_found);
                expect(absent.error().message.find("lock") !=
                       std::string::npos);
            }
        };

    "bundle/pack rejects mismatched gamepack and non-empty output"_test = [] {
        refrain::test_support::scratch_directory scratch{};
        const auto source{scratch.path() / "source"};
        const auto gamepack{make_gamepack(source / "gamepack" / "gamepack.toml",
                                          "example.other")};
        expect(make_lock(source / "gamepack" / "mods.lock", gamepack_id,
                         gamepack_version, refrain::version::mod_profile,
                         refrain::version::mod_build_id)
                   .fingerprint()
                   .size() == 64);
        auto mismatched{app::pack_composition_bundle(
            {.gamepack = gamepack,
             .lock = (source / "gamepack" / "mods.lock").string(),
             .out = (scratch.path() / "out").string()})};
        expect(!mismatched.has_value());
        if (!mismatched) {
            expect(mismatched.error().code ==
                   refrain::error_code::version_mismatch);
            expect(mismatched.error().message.find("example.other") !=
                   std::string::npos);
        }

        const auto out{scratch.path() / "bundle"};
        expect(pack_fixture(scratch.path(), out).has_value());
        auto occupied{app::pack_composition_bundle(
            {.gamepack =
                 (scratch.path() / "source" / "gamepack" / "gamepack.toml")
                     .string(),
             .lock = (scratch.path() / "source" / "gamepack" / "mods.lock")
                         .string(),
             .out = out.string()})};
        expect(!occupied.has_value());
        if (!occupied) {
            expect(occupied.error().code ==
                   refrain::error_code::already_exists);
        }
    };

    "bundle/symlinked entries, intermediate directories and roots fail closed"_test =
        [] {
            refrain::test_support::scratch_directory scratch{};
            const auto root{scratch.path() / "store"};
            const auto out{scratch.path() / "bundle"};
            auto packed{pack_fixture(scratch.path(), out, root)};
            expect(packed.has_value())
                << (packed ? "" : packed.error().message);
            if (!packed) {
                return;
            }
            const auto outside{scratch.path() / "outside.lock"};
            write_file(outside, "outside");
            std::error_code error;
            fs::remove(out / "mods.lock", error);
            expect(!error);
            fs::create_symlink(outside, out / "mods.lock", error);
            expect(!error);
            auto linked_lock{app::load_composition_bundle(out.string())};
            expect(!linked_lock.has_value());
            if (!linked_lock) {
                expect(linked_lock.error().code ==
                       refrain::error_code::permission_denied);
                expect(linked_lock.error().message.find("symbolic link") !=
                       std::string::npos);
            }
            fs::remove(out / "mods.lock", error);
            expect(!error);
            // Restore a valid lock, then replace an intermediate root directory
            // with a symlink to a directory outside the bundle.
            const auto original{scratch.path() / "source" / "gamepack" /
                                "mods.lock"};
            fs::copy_file(original, out / "mods.lock", error);
            expect(!error);
            const auto outside_root{scratch.path() / "outside-root"};
            expect(fs::create_directories(outside_root / "mods" / "example.mod",
                                          error));
            expect(!error);
            fs::remove_all(out / "roots", error);
            expect(!error);
            fs::create_directory_symlink(outside_root, out / "roots", error);
            expect(!error);
            auto linked_root{app::load_composition_bundle(out.string())};
            expect(!linked_root.has_value());
            if (!linked_root) {
                expect(linked_root.error().code ==
                       refrain::error_code::permission_denied);
                expect(linked_root.error().message.find("symbolic link") !=
                       std::string::npos);
            }
            const auto link{scratch.path() / "bundle-link"};
            fs::create_directory_symlink(out, link, error);
            expect(!error);
            auto linked_root_bundle{
                app::load_composition_bundle(link.string())};
            expect(!linked_root_bundle.has_value());
            if (!linked_root_bundle) {
                expect(linked_root_bundle.error().code ==
                       refrain::error_code::permission_denied);
                expect(linked_root_bundle.error().message.find(
                           "symbolic link") != std::string::npos);
            }
        };

    "bundle/discovery fails closed on non-regular or symlinked candidates"_test =
        [] {
            refrain::test_support::scratch_directory scratch{};
            const auto working{scratch.path() / "working"};
            const auto install{scratch.path() / "install"};
            const auto exe_bundle{install / "composition.bundle"};
            expect(pack_fixture(scratch.path() / "a", exe_bundle).has_value());
            std::error_code error;
            const auto candidate{working / "composition.bundle" /
                                 "bundle.toml"};
            expect(fs::create_directories(candidate, error));
            expect(!error);
            auto non_regular{app::discover_composition_bundle(
                {.working_directory = working.string(),
                 .executable = (install / "bin" / "refrain-server").string()})};
            expect(!non_regular.has_value());
            if (!non_regular) {
                expect(non_regular.error().code ==
                       refrain::error_code::invalid_argument);
                expect(non_regular.error().message.find("regular file") !=
                       std::string::npos);
            }
            fs::remove_all(working / "composition.bundle", error);
            expect(!error);
            const auto working_bundle{working / "composition.bundle"};
            expect(
                pack_fixture(scratch.path() / "b", working_bundle).has_value());
            const auto target{scratch.path() / "elsewhere.toml"};
            write_file(target, "format_version = 1\n");
            fs::remove(working_bundle / "bundle.toml", error);
            expect(!error);
            fs::create_symlink(target, working_bundle / "bundle.toml", error);
            expect(!error);
            auto linked{app::discover_composition_bundle(
                {.working_directory = working.string(),
                 .executable = (install / "bin" / "refrain-server").string()})};
            expect(!linked.has_value());
            if (!linked) {
                expect(linked.error().code ==
                       refrain::error_code::permission_denied);
                expect(linked.error().message.find("symbolic link") !=
                       std::string::npos);
            }
            fs::remove(working_bundle / "bundle.toml", error);
            expect(!error);
            fs::create_symlink(scratch.path() / "missing.toml",
                               working_bundle / "bundle.toml", error);
            expect(!error);
            auto dangling{app::discover_composition_bundle(
                {.working_directory = working.string(),
                 .executable = (install / "bin" / "refrain-server").string()})};
            expect(!dangling.has_value());
            if (!dangling) {
                expect(dangling.error().code ==
                       refrain::error_code::permission_denied);
                expect(dangling.error().message.find("symbolic link") !=
                       std::string::npos);
            }
        };

    "bundle/manifest gamepack that disagrees with the lock fails closed"_test =
        [] {
            refrain::test_support::scratch_directory scratch{};
            const auto out{scratch.path() / "bundle"};
            expect(pack_fixture(scratch.path(), out).has_value());
            expect(make_gamepack(out / "gamepack" / "gamepack.toml",
                                 "example.other")
                       .size() > 0);
            auto refused{app::load_composition_bundle(out.string())};
            expect(!refused.has_value());
            if (!refused) {
                expect(refused.error().code ==
                       refrain::error_code::version_mismatch);
                expect(refused.error().message.find("gamepack") !=
                       std::string::npos);
                expect(refused.error().message.find("records") !=
                       std::string::npos);
            }
        };

    "bundle/pack rejects output inside inputs and cleans failed staging"_test =
        [] {
            refrain::test_support::scratch_directory scratch{};
            const auto source{scratch.path() / "source"};
            const auto root{scratch.path() / "store"};
            const auto content{scratch.path() / "content-root"};
            const auto gamepack{
                make_gamepack(source / "gamepack" / "gamepack.toml")};
            const auto lock_path{(source / "gamepack" / "mods.lock").string()};
            expect(make_lock(lock_path, gamepack_id, gamepack_version,
                             refrain::version::mod_profile,
                             refrain::version::mod_build_id)
                       .fingerprint()
                       .size() == 64);
            write_file(root / "mods" / "example.mod" / "1.0.0.json", "{}");
            write_file(content / "vanilla" / "26.3" / "report.txt",
                       "synthetic");
            auto inside_root{app::pack_composition_bundle(
                {.gamepack = gamepack,
                 .lock = lock_path,
                 .roots = {root.string()},
                 .content_root = content.string(),
                 .out = (root / "nested-bundle").string()})};
            expect(!inside_root.has_value());
            if (!inside_root) {
                expect(inside_root.error().code ==
                       refrain::error_code::invalid_argument);
                expect(inside_root.error().message.find("must not be inside") !=
                       std::string::npos);
            }
            expect(!fs::exists(root / "nested-bundle"));
            auto inside_content{app::pack_composition_bundle(
                {.gamepack = gamepack,
                 .lock = lock_path,
                 .roots = {root.string()},
                 .content_root = content.string(),
                 .out = (content / "nested-bundle").string()})};
            expect(!inside_content.has_value());
            if (!inside_content) {
                expect(inside_content.error().code ==
                       refrain::error_code::invalid_argument);
                expect(inside_content.error().message.find(
                           "must not be inside") != std::string::npos);
            }
            expect(!fs::exists(content / "nested-bundle"));
            auto contains_root{
                app::pack_composition_bundle({.gamepack = gamepack,
                                              .lock = lock_path,
                                              .roots = {root.string()},
                                              .content_root = content.string(),
                                              .out = scratch.path().string()})};
            expect(!contains_root.has_value());
            if (!contains_root) {
                expect(contains_root.error().code ==
                       refrain::error_code::invalid_argument);
                expect(contains_root.error().message.find(
                           "must not be inside") != std::string::npos);
            }

            std::error_code error;
            const auto link_root{scratch.path() / "linked-root"};
            write_file(link_root / "mods" / "example.mod" / "1.0.0.json", "{}");
            fs::create_directory_symlink(root / "mods", link_root / "linked",
                                         error);
            expect(!error);
            const auto failed_out{scratch.path() / "failed-bundle"};
            auto failed{app::pack_composition_bundle(
                {.gamepack = gamepack,
                 .lock = lock_path,
                 .roots = {link_root.string()},
                 .out = failed_out.string() + "/"})};
            expect(!failed.has_value());
            if (!failed) {
                expect(failed.error().code ==
                       refrain::error_code::permission_denied);
                expect(failed.error().message.find("symbolic link") !=
                       std::string::npos);
            }
            expect(!fs::exists(failed_out));
            bool stale_staging{false};
            for (const auto &entry : fs::directory_iterator(scratch.path())) {
                if (entry.path().filename().string().starts_with(
                        "failed-bundle.staging-")) {
                    stale_staging = true;
                }
            }
            expect(!stale_staging);

            const auto short_scratch{
                fs::temp_directory_path() /
                fmt::format("rd{}", refrain::platform::process_id())};
            expect(fs::create_directories(short_scratch, error));
            expect(!error);
            const auto deep_root{short_scratch / "r"};
            fs::path nested{deep_root};
            for (int index = 0; index < 66; ++index) {
                nested /= "d";
            }
            expect(fs::create_directories(nested, error));
            expect(!error);
            write_file(nested / "entry.txt", "deep");
            const auto deep_out{short_scratch / "o"};
            auto too_deep{
                app::pack_composition_bundle({.gamepack = gamepack,
                                              .lock = lock_path,
                                              .roots = {deep_root.string()},
                                              .out = deep_out.string()})};
            expect(!too_deep.has_value());
            if (!too_deep) {
                expect(too_deep.error().code ==
                       refrain::error_code::invalid_argument);
                expect(too_deep.error().message.find("depth limit") !=
                       std::string::npos);
            }
            expect(!fs::exists(deep_out));
            fs::remove_all(short_scratch, error);
        };

    "bundle/pack normalizes trailing output separators and replaces empty output"_test =
        [] {
            refrain::test_support::scratch_directory scratch{};
            const auto source{scratch.path() / "source"};
            const auto gamepack{
                make_gamepack(source / "gamepack" / "gamepack.toml")};
            const auto lock_path{(source / "gamepack" / "mods.lock").string()};
            expect(make_lock(lock_path, gamepack_id, gamepack_version,
                             refrain::version::mod_profile,
                             refrain::version::mod_build_id)
                       .fingerprint()
                       .size() == 64);

            const auto slash_out{scratch.path() / "slash-bundle"};
            auto packed{app::pack_composition_bundle(
                {.gamepack = gamepack,
                 .lock = lock_path,
                 .out = slash_out.string() + "/"})};
            expect(packed.has_value())
                << (packed ? "" : packed.error().message);
            if (packed) {
                expect(packed->root == slash_out.string());
                expect(fs::exists(slash_out / "bundle.toml"));
            }

            const auto empty_out{scratch.path() / "empty-bundle"};
            std::error_code error;
            expect(fs::create_directories(empty_out, error));
            expect(!error);
            auto replaced{app::pack_composition_bundle(
                {.gamepack = gamepack,
                 .lock = lock_path,
                 .out = empty_out.string() + "/"})};
            expect(replaced.has_value())
                << (replaced ? "" : replaced.error().message);
            if (replaced) {
                expect(replaced->root == empty_out.string());
                expect(fs::exists(empty_out / "bundle.toml"));
            }

            const auto dot_out{scratch.path() / "dot-bundle"};
            expect(fs::create_directories(dot_out, error));
            expect(!error);
            auto dot_packed{app::pack_composition_bundle(
                {.gamepack = gamepack,
                 .lock = lock_path,
                 .out = (dot_out / ".").string()})};
            expect(dot_packed.has_value())
                << (dot_packed ? "" : dot_packed.error().message);
            if (dot_packed) {
                expect(dot_packed->root == dot_out.string());
                expect(fs::exists(dot_out / "bundle.toml"));
            }

            const auto dotdot_parent{scratch.path() / "dotdot-bundle"};
            expect(fs::create_directories(dotdot_parent, error));
            expect(!error);
            auto dotdot_packed{app::pack_composition_bundle(
                {.gamepack = gamepack,
                 .lock = lock_path,
                 .out = (dotdot_parent / "missing" / "..").string()})};
            expect(dotdot_packed.has_value())
                << (dotdot_packed ? "" : dotdot_packed.error().message);
            if (dotdot_packed) {
                expect(dotdot_packed->root == dotdot_parent.string());
                expect(fs::exists(dotdot_parent / "bundle.toml"));
            }

            bool stale_staging{false};
            for (const auto &entry : fs::directory_iterator(scratch.path())) {
                const auto name{entry.path().filename().string()};
                if (name.starts_with("slash-bundle.staging-") ||
                    name.starts_with("empty-bundle.staging-") ||
                    name.starts_with("dot-bundle.staging-") ||
                    name.starts_with("dotdot-bundle.staging-")) {
                    stale_staging = true;
                }
            }
            expect(!stale_staging);
        };

    "bundle/symlinked parent directories fail closed for inputs and bundle roots"_test =
        [] {
            refrain::test_support::scratch_directory scratch{};
            const auto source{scratch.path() / "source"};
            const auto gamepack{
                make_gamepack(source / "gamepack" / "gamepack.toml")};
            const auto lock_path{(source / "gamepack" / "mods.lock").string()};
            expect(make_lock(lock_path, gamepack_id, gamepack_version,
                             refrain::version::mod_profile,
                             refrain::version::mod_build_id)
                       .fingerprint()
                       .size() == 64);
            const auto root{scratch.path() / "store"};
            write_file(root / "mods" / "example.mod" / "1.0.0.json", "{}");

            std::error_code error;
            const auto linked_source{scratch.path() / "linked-source"};
            fs::create_directory_symlink(source, linked_source, error);
            expect(!error);
            const auto linked_root{scratch.path() / "linked-store"};
            fs::create_directory_symlink(root, linked_root, error);
            expect(!error);

            const auto linked_gamepack_out{scratch.path() / "out-gamepack"};
            auto via_gamepack{app::pack_composition_bundle(
                {.gamepack =
                     (linked_source / "gamepack" / "gamepack.toml").string(),
                 .lock = lock_path,
                 .out = linked_gamepack_out.string()})};
            expect(!via_gamepack.has_value());
            if (!via_gamepack) {
                expect(via_gamepack.error().code ==
                       refrain::error_code::permission_denied);
                expect(via_gamepack.error().message.find("symbolic link") !=
                       std::string::npos);
            }
            expect(!fs::exists(linked_gamepack_out));

            const auto linked_lock_out{scratch.path() / "out-lock"};
            auto via_lock{app::pack_composition_bundle(
                {.gamepack = gamepack,
                 .lock = (linked_source / "gamepack" / "mods.lock").string(),
                 .out = linked_lock_out.string()})};
            expect(!via_lock.has_value());
            if (!via_lock) {
                expect(via_lock.error().code ==
                       refrain::error_code::permission_denied);
                expect(via_lock.error().message.find("symbolic link") !=
                       std::string::npos);
            }
            expect(!fs::exists(linked_lock_out));

            const auto linked_root_out{scratch.path() / "out-root"};
            auto via_root{app::pack_composition_bundle(
                {.gamepack = gamepack,
                 .lock = lock_path,
                 .roots = {linked_root.string()},
                 .out = linked_root_out.string()})};
            expect(!via_root.has_value());
            if (!via_root) {
                expect(via_root.error().code ==
                       refrain::error_code::permission_denied);
                expect(via_root.error().message.find("symbolic link") !=
                       std::string::npos);
            }
            expect(!fs::exists(linked_root_out));

            const auto linked_escape_out{scratch.path() / "out-linked-escape"};
            auto via_linked_escape{app::pack_composition_bundle(
                {.gamepack = gamepack,
                 .lock = lock_path,
                 .out =
                     (linked_source / ".." / "out-linked-escape").string()})};
            expect(!via_linked_escape.has_value());
            if (!via_linked_escape) {
                expect(via_linked_escape.error().code ==
                       refrain::error_code::permission_denied);
                expect(via_linked_escape.error().message.find(
                           "symbolic link") != std::string::npos);
            }
            expect(!fs::exists(linked_escape_out));

            const auto bundle{scratch.path() / "bundle"};
            expect(app::pack_composition_bundle({.gamepack = gamepack,
                                                 .lock = lock_path,
                                                 .out = bundle.string()})
                       .has_value());
            const auto linked_bundle{scratch.path() / "linked-bundle"};
            fs::create_directory_symlink(bundle, linked_bundle, error);
            expect(!error);
            auto via_linked_manifest{app::load_composition_bundle(
                (linked_bundle / "bundle.toml").string())};
            expect(!via_linked_manifest.has_value());
            if (!via_linked_manifest) {
                expect(via_linked_manifest.error().code ==
                       refrain::error_code::permission_denied);
                expect(via_linked_manifest.error().message.find(
                           "symbolic link") != std::string::npos);
            }
            auto via_linked_directory{
                app::load_composition_bundle(linked_bundle.string())};
            expect(!via_linked_directory.has_value());
            if (!via_linked_directory) {
                expect(via_linked_directory.error().code ==
                       refrain::error_code::permission_denied);
                expect(via_linked_directory.error().message.find(
                           "symbolic link") != std::string::npos);
            }
        };

    "bundle/CLI packs and starts a composition from one artifact"_test = [] {
        refrain::test_support::scratch_directory scratch{};
        const auto gamepack_root{scratch.path() / "source"};
        const auto gamepack_dir{gamepack_root / "gamepack"};
        const auto mods_root{gamepack_root / "mods"};
        std::error_code error;
        expect(fs::create_directories(mods_root / "mods", error));
        expect(!error);
        const auto gamepack_path{gamepack_dir / "gamepack.toml"};
        write_file(gamepack_path, "[gamepack]\n"
                                  "id = \"synthetic.bundle\"\n"
                                  "version = \"1.0.0\"\n"
                                  "side = \"server\"\n"
                                  "abi = \"1\"\n"
                                  "auto_scan = true\n"
                                  "[mods]\n"
                                  "list = []\n");
        const auto executable{refrain::platform::executable_path()};
        expect(executable.has_value());
        if (!executable) {
            return;
        }
        const fs::path executable_path{std::string{*executable}};
        const auto suffix{executable_path.extension() == ".exe" ? ".exe" : ""};
        const auto build_root{executable_path.parent_path().parent_path()};
        const auto tools{
            fmt::format("{}/bin/refrain-tools{}", build_root.string(), suffix)};
        const auto server{fmt::format("{}/bin/refrain-server{}",
                                      build_root.string(), suffix)};
        const auto image{(build_root / "generated" / "builtin.image").string()};
        const auto lock_path{(gamepack_dir / "mods.lock").string()};
        const auto bundle{scratch.path() / "artifact"};
        auto lock_result{refrain::platform::run_process(
            {.program = tools,
             .arguments = {"mods", "lock", "--gamepack", gamepack_path.string(),
                           "--mods", mods_root.string(), "--image", image,
                           "--write"},
             .timeout = std::chrono::seconds{120}})};
        expect(lock_result.has_value() && lock_result->exit_code == 0);
        if (!lock_result || lock_result->exit_code != 0) {
            return;
        }
        auto pack_result{refrain::platform::run_process(
            {.program = tools,
             .arguments = {"mods", "bundle", "--gamepack",
                           gamepack_path.string(), "--lock", lock_path,
                           "--mods", mods_root.string(), "--out",
                           bundle.string()},
             .timeout = std::chrono::seconds{120}})};
        expect(pack_result.has_value() && pack_result->exit_code == 0);
        if (!pack_result || pack_result->exit_code != 0) {
            return;
        }
        const auto unrelated{scratch.path() / "unrelated"};
        expect(fs::create_directories(unrelated, error));
        expect(!error);
        auto check_result{refrain::platform::run_process(
            {.program = server,
             .arguments = {"--bundle", bundle.string(), "--check"},
             .working_directory = unrelated.string(),
             .timeout = std::chrono::seconds{120}})};
        expect(check_result.has_value() && check_result->exit_code == 0);
    };
};

} // namespace
