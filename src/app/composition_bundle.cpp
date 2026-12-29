// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/app/mod_profile.hpp>

#include <refrain/app/services.hpp>
#include <refrain/archive/zip.hpp>
#include <refrain/core/config.hpp>
#include <refrain/core/error.hpp>
#include <refrain/core/io.hpp>
#include <refrain/core/version.hpp>
#include <refrain/data/checksum.hpp>
#include <refrain/data/path.hpp>
#include <refrain/mod/config_overlay.hpp>
#include <refrain/mod/discovery.hpp>
#include <refrain/mod/gamepack.hpp>
#include <refrain/platform/process.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace refrain::app {

namespace io = core::io;

namespace {

constexpr std::int64_t bundle_format_version{1};
constexpr std::uint64_t max_manifest_bytes{1ULL * 1024ULL * 1024ULL};
constexpr std::uint64_t max_bundle_file_bytes{1024ULL * 1024ULL * 1024ULL};
constexpr std::uint64_t max_bundle_total_bytes{2ULL * 1024ULL * 1024ULL *
                                               1024ULL};
constexpr std::size_t max_bundle_entries{65536};
constexpr std::size_t max_bundle_depth{64};

enum class bundle_entry_kind { regular_file, directory };

[[nodiscard]] auto manifest_root_and_path(std::string_view path)
    -> result<std::pair<std::string, std::string>> {
    if (path.empty()) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "composition bundle path is empty")};
    }
    auto status{io::status_at(path)};
    if (!status) {
        return std::unexpected{std::move(status.error())};
    }
    if (status->symlink) {
        return std::unexpected{make_error(
            error_code::permission_denied,
            fmt::format("composition bundle '{}' must not be a symbolic link",
                        path))};
    }
    if (status->directory) {
        return std::pair{std::string{path},
                         data::join_path(path, "bundle.toml")};
    }
    if (status->regular) {
        return std::pair{io::parent_directory(path), std::string{path}};
    }
    return std::unexpected{make_error(
        error_code::not_found,
        fmt::format("composition bundle '{}' does not exist", path))};
}

/// Resolve one validated relative bundle path one component at a time,
/// refusing symbolic links in the bundle root, intermediate directories and
/// the final entry so a link cannot escape the bundle root.
[[nodiscard]] auto
resolve_relative(std::string_view root, std::string_view relative,
                 std::string_view manifest, std::string_view label,
                 bundle_entry_kind kind) -> result<std::string> {
    if (!archive::safe_relative_path(relative)) {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("composition bundle '{}': {} '{}' must be a safe "
                        "relative path",
                        manifest, label, relative))};
    }
    auto root_status{io::status_at(root)};
    if (!root_status) {
        return std::unexpected{make_error(
            root_status.error().code,
            fmt::format("composition bundle '{}': root '{}': {}", manifest,
                        root, root_status.error().message))};
    }
    if (!root_status->exists) {
        return std::unexpected{make_error(
            error_code::not_found,
            fmt::format("composition bundle '{}': root '{}' does not exist",
                        manifest, root))};
    }
    if (root_status->symlink) {
        return std::unexpected{make_error(
            error_code::permission_denied,
            fmt::format("composition bundle '{}': root '{}' must not be a "
                        "symbolic link",
                        manifest, root))};
    }
    if (!root_status->directory) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("composition bundle '{}': root '{}' must be a "
                        "directory",
                        manifest, root))};
    }

    std::string current{root};
    std::size_t start{0};
    while (start < relative.size()) {
        const auto slash{relative.find('/', start)};
        const auto length{
            (slash == std::string_view::npos ? relative.size() : slash) -
            start};
        const auto segment{relative.substr(start, length)};
        current = data::join_path(current, segment);
        const bool last{slash == std::string_view::npos};
        auto status{io::status_at(current)};
        if (!status) {
            return std::unexpected{make_error(
                status.error().code,
                fmt::format("composition bundle '{}': {} '{}': {}", manifest,
                            label, current, status.error().message))};
        }
        if (!status->exists) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("composition bundle '{}': {} '{}' does not exist",
                            manifest, label, current))};
        }
        if (status->symlink) {
            return std::unexpected{make_error(
                error_code::permission_denied,
                fmt::format("composition bundle '{}': {} '{}' must not be a "
                            "symbolic link",
                            manifest, label, current))};
        }
        if (!last && !status->directory) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("composition bundle '{}': {} '{}' must be a "
                            "directory",
                            manifest, label, current))};
        }
        if (last) {
            if (kind == bundle_entry_kind::regular_file && !status->regular) {
                return std::unexpected{make_error(
                    error_code::invalid_argument,
                    fmt::format("composition bundle '{}': {} '{}' must be a "
                                "regular file",
                                manifest, label, current))};
            }
            if (kind == bundle_entry_kind::directory && !status->directory) {
                return std::unexpected{make_error(
                    error_code::invalid_argument,
                    fmt::format("composition bundle '{}': {} '{}' must be a "
                                "directory",
                                manifest, label, current))};
            }
            break;
        }
        start = slash + 1;
    }
    return current;
}

[[nodiscard]] auto parse_manifest(std::string_view manifest_path,
                                  std::string_view root)
    -> result<composition_bundle> {
    auto parsed{core::config::document::parse_file(
        manifest_path, io::read_options{.max_bytes = max_manifest_bytes,
                                        .allow_symlink = false})};
    if (!parsed) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       fmt::format("composition bundle '{}': {}", manifest_path,
                                   parsed.error().message))};
    }
    const auto &doc{*parsed};
    constexpr std::array<std::string_view, 8> allowed_keys{
        "format_version", "profile", "build_id", "composition_digest",
        "gamepack",       "lock",    "roots",    "content_root"};
    for (const auto &key : doc.keys("")) {
        if (std::ranges::find(allowed_keys, key) == allowed_keys.end()) {
            return std::unexpected{make_error(
                error_code::parse_error,
                fmt::format("composition bundle '{}': unknown key '{}'",
                            manifest_path, key))};
        }
    }
    const std::array<std::string_view, 1> version_path{"format_version"};
    auto version{doc.get_int64_at(version_path)};
    if (!version) {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("composition bundle '{}': format_version: {}",
                        manifest_path, version.error().message))};
    }
    if (*version != bundle_format_version) {
        return std::unexpected{make_error(
            error_code::version_mismatch,
            fmt::format("composition bundle '{}': unsupported format_version "
                        "{} (expected {})",
                        manifest_path, *version, bundle_format_version))};
    }

    const auto require = [&](std::string_view key) -> result<std::string> {
        const std::array<std::string_view, 1> key_path{key};
        auto value{core::config::require_string(
            doc, key_path,
            fmt::format("composition bundle '{}': {}", manifest_path, key))};
        if (!value) {
            return std::unexpected{std::move(value.error())};
        }
        if (value->empty()) {
            return std::unexpected{make_error(
                error_code::parse_error,
                fmt::format("composition bundle '{}': {} must not be empty",
                            manifest_path, key))};
        }
        return value;
    };

    composition_bundle bundle{};
    bundle.root = std::string{root};
    bundle.manifest = std::string{manifest_path};
    auto profile{require("profile")};
    if (!profile) {
        return std::unexpected{std::move(profile.error())};
    }
    bundle.profile = std::move(*profile);
    auto build_id{require("build_id")};
    if (!build_id) {
        return std::unexpected{std::move(build_id.error())};
    }
    bundle.build_id = std::move(*build_id);
    auto digest{require("composition_digest")};
    if (!digest) {
        return std::unexpected{std::move(digest.error())};
    }
    bundle.composition_digest = std::move(*digest);
    auto parsed_digest{data::parse_digest(bundle.composition_digest)};
    if (!parsed_digest) {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("composition bundle '{}': composition_digest '{}' is "
                        "not a valid digest",
                        manifest_path, bundle.composition_digest))};
    }

    auto gamepack_rel{require("gamepack")};
    if (!gamepack_rel) {
        return std::unexpected{std::move(gamepack_rel.error())};
    }
    auto gamepack{resolve_relative(root, *gamepack_rel, manifest_path,
                                   "gamepack",
                                   bundle_entry_kind::regular_file)};
    if (!gamepack) {
        return std::unexpected{std::move(gamepack.error())};
    }
    bundle.gamepack = std::move(*gamepack);

    auto lock_rel{require("lock")};
    if (!lock_rel) {
        return std::unexpected{std::move(lock_rel.error())};
    }
    auto lock{resolve_relative(root, *lock_rel, manifest_path, "lock",
                               bundle_entry_kind::regular_file)};
    if (!lock) {
        return std::unexpected{std::move(lock.error())};
    }
    bundle.lock = std::move(*lock);

    const std::array<std::string_view, 1> roots_path{"roots"};
    if (doc.contains_at(roots_path)) {
        auto roots{doc.get_strings_at(roots_path)};
        if (!roots) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           fmt::format("composition bundle '{}': roots: {}",
                                       manifest_path, roots.error().message))};
        }
        for (std::size_t index = 0; index < roots->size(); ++index) {
            const auto label{fmt::format("roots[{}]", index)};
            auto resolved{resolve_relative(root, (*roots)[index], manifest_path,
                                           label,
                                           bundle_entry_kind::directory)};
            if (!resolved) {
                return std::unexpected{std::move(resolved.error())};
            }
            bundle.roots.push_back(std::move(*resolved));
        }
    }
    const std::array<std::string_view, 1> content_path{"content_root"};
    if (doc.contains_at(content_path)) {
        auto content_rel{require("content_root")};
        if (!content_rel) {
            return std::unexpected{std::move(content_rel.error())};
        }
        auto content{resolve_relative(root, *content_rel, manifest_path,
                                      "content_root",
                                      bundle_entry_kind::directory)};
        if (!content) {
            return std::unexpected{std::move(content.error())};
        }
        bundle.content_root = std::move(*content);
    }

    if (bundle.profile != version::mod_profile) {
        return std::unexpected{make_error(
            error_code::version_mismatch,
            fmt::format("composition bundle '{}' was written by build profile "
                        "'{}' but this binary was built with profile '{}' "
                        "(build {})",
                        manifest_path, bundle.profile, version::mod_profile,
                        version::mod_build_id))};
    }
    if (bundle.build_id != version::mod_build_id) {
        return std::unexpected{make_error(
            error_code::version_mismatch,
            fmt::format("composition bundle '{}' was written by build {} of "
                        "profile '{}' but this binary is build {} of profile "
                        "'{}'",
                        manifest_path, bundle.build_id, bundle.profile,
                        version::mod_build_id, version::mod_profile))};
    }

    auto lock_value{mod::read_mod_lock(bundle.lock)};
    if (!lock_value) {
        return std::unexpected{
            make_error(lock_value.error().code,
                       fmt::format("composition bundle '{}': {}", manifest_path,
                                   lock_value.error().message))};
    }
    auto lock_profile{check_lock_profile(*lock_value)};
    if (!lock_profile) {
        return std::unexpected{
            make_error(lock_profile.error().code,
                       fmt::format("composition bundle '{}': {}", manifest_path,
                                   lock_profile.error().message))};
    }
    if (lock_value->profile != bundle.profile ||
        lock_value->build_id != bundle.build_id) {
        return std::unexpected{make_error(
            error_code::version_mismatch,
            fmt::format("composition bundle '{}' records profile '{}' build "
                        "'{}' but its lock records profile '{}' build '{}'",
                        manifest_path, bundle.profile, bundle.build_id,
                        lock_value->profile, lock_value->build_id))};
    }
    auto spec{mod::load_gamepack_spec(bundle.gamepack, "server")};
    if (!spec) {
        return std::unexpected{
            make_error(spec.error().code,
                       fmt::format("composition bundle '{}': gamepack: {}",
                                   manifest_path, spec.error().message))};
    }
    if (spec->id != lock_value->gamepack_id ||
        spec->version != lock_value->gamepack_version) {
        return std::unexpected{make_error(
            error_code::version_mismatch,
            fmt::format("composition bundle '{}' gamepack '{}' is {}@{} but "
                        "its lock records {}@{}",
                        manifest_path, bundle.gamepack, spec->id, spec->version,
                        lock_value->gamepack_id,
                        lock_value->gamepack_version))};
    }
    auto digest_check{mod::verify_composition_digest(
        bundle.composition_digest, lock_value->fingerprint())};
    if (!digest_check) {
        return std::unexpected{
            make_error(digest_check.error().code,
                       fmt::format("composition bundle '{}': {}", manifest_path,
                                   digest_check.error().message))};
    }
    return bundle;
}

struct copy_budget {
    std::uint64_t total_bytes{0};
    std::size_t entries{0};
};

[[nodiscard]] auto account_entry(copy_budget &budget) -> status {
    if (budget.entries >= max_bundle_entries) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       fmt::format("bundle copy exceeds the {} entry limit",
                                   max_bundle_entries))};
    }
    ++budget.entries;
    return status_ok();
}

[[nodiscard]] auto copy_file_checked(std::string_view source,
                                     std::string_view destination,
                                     copy_budget &budget) -> status {
    auto status{io::status_at(source)};
    if (!status) {
        return std::unexpected{std::move(status.error())};
    }
    if (!status->exists) {
        return std::unexpected{make_error(
            error_code::not_found,
            fmt::format("bundle source '{}' does not exist", source))};
    }
    if (status->symlink) {
        return std::unexpected{make_error(
            error_code::permission_denied,
            fmt::format("refusing to package symbolic link '{}'", source))};
    }
    if (!status->regular) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("refusing to package non-regular entry '{}'", source))};
    }
    auto entry{account_entry(budget)};
    if (!entry) {
        return entry;
    }
    auto size{io::file_size(source)};
    if (!size) {
        return std::unexpected{std::move(size.error())};
    }
    if (*size > max_bundle_file_bytes) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("bundle source file '{}' is {} bytes, exceeding the {} "
                        "byte limit",
                        source, *size, max_bundle_file_bytes))};
    }
    if (*size > max_bundle_total_bytes - budget.total_bytes) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("bundle copy exceeds the {} byte limit at '{}'",
                        max_bundle_total_bytes, source))};
    }
    auto bytes{io::read_file(
        source, io::read_options{.max_bytes = max_bundle_file_bytes,
                                 .allow_symlink = false})};
    if (!bytes) {
        return std::unexpected{std::move(bytes.error())};
    }
    if (bytes->size() > max_bundle_total_bytes - budget.total_bytes) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("bundle copy exceeds the {} byte limit at '{}'",
                        max_bundle_total_bytes, source))};
    }
    auto written{io::atomic_write_file(destination, *bytes)};
    if (!written) {
        return written;
    }
    budget.total_bytes += bytes->size();
    return status_ok();
}

[[nodiscard]] auto copy_tree_checked(std::string_view source,
                                     std::string_view destination,
                                     std::size_t depth, copy_budget &budget)
    -> status {
    if (depth > max_bundle_depth) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("bundle source '{}' exceeds the {} level directory "
                        "depth limit",
                        source, max_bundle_depth))};
    }
    auto status{io::status_at(source)};
    if (!status) {
        return std::unexpected{std::move(status.error())};
    }
    if (!status->exists) {
        return std::unexpected{make_error(
            error_code::not_found,
            fmt::format("bundle source '{}' does not exist", source))};
    }
    if (status->symlink) {
        return std::unexpected{make_error(
            error_code::permission_denied,
            fmt::format("refusing to package symbolic link '{}'", source))};
    }
    if (status->regular) {
        return copy_file_checked(source, destination, budget);
    }
    if (!status->directory) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("refusing to package non-regular entry '{}'", source))};
    }
    auto entry{account_entry(budget)};
    if (!entry) {
        return entry;
    }
    auto created{io::create_directories(destination)};
    if (!created) {
        return created;
    }
    auto entries{io::list_directory(source)};
    if (!entries) {
        return std::unexpected{std::move(entries.error())};
    }
    for (const auto &name : *entries) {
        auto copied{copy_tree_checked(data::join_path(source, name),
                                      data::join_path(destination, name),
                                      depth + 1, budget)};
        if (!copied) {
            return copied;
        }
    }
    return status_ok();
}

[[nodiscard]] auto canonical_path(std::string_view path, std::string_view label)
    -> result<std::filesystem::path> {
    std::error_code error;
    const std::filesystem::path absolute{std::filesystem::absolute(
        std::filesystem::path{std::string{path}}, error)};
    if (error) {
        return std::unexpected{
            make_error(error_code::io_error,
                       fmt::format("mods bundle: failed to resolve {} '{}': {}",
                                   label, path, error.message()))};
    }
    const auto canonical{std::filesystem::weakly_canonical(absolute, error)};
    if (error) {
        return std::unexpected{
            make_error(error_code::io_error,
                       fmt::format("mods bundle: failed to resolve {} '{}': {}",
                                   label, path, error.message()))};
    }
    return canonical.lexically_normal();
}

[[nodiscard]] auto path_is_within(std::string_view child,
                                  std::string_view parent) -> result<bool> {
    auto child_path{canonical_path(child, "output")};
    if (!child_path) {
        return std::unexpected{std::move(child_path.error())};
    }
    auto parent_path{canonical_path(parent, "input tree")};
    if (!parent_path) {
        return std::unexpected{std::move(parent_path.error())};
    }
    auto child_it{child_path->begin()};
    for (auto parent_it{parent_path->begin()}; parent_it != parent_path->end();
         ++parent_it, ++child_it) {
        if (child_it == child_path->end() || *child_it != *parent_it) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] auto check_source_directory(std::string_view path,
                                          std::string_view label) -> status {
    auto status{io::status_at(path)};
    if (!status) {
        return std::unexpected{std::move(status.error())};
    }
    if (!status->exists) {
        return std::unexpected{make_error(
            error_code::not_found,
            fmt::format("mods bundle: {} '{}' does not exist", label, path))};
    }
    if (!status->directory || status->symlink) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       fmt::format("mods bundle: {} '{}' must be a directory",
                                   label, path))};
    }
    return status_ok();
}

struct staging_guard {
    std::string path{};
    bool active{true};

    explicit staging_guard(std::string_view directory) : path{directory} {}
    staging_guard(const staging_guard &) = delete;
    auto operator=(const staging_guard &) -> staging_guard & = delete;
    ~staging_guard() {
        if (active && !path.empty()) {
            (void)io::remove_tree(path);
        }
    }
};

} // namespace

auto load_composition_bundle(std::string_view path)
    -> result<composition_bundle> {
    auto located{manifest_root_and_path(path)};
    if (!located) {
        return std::unexpected{std::move(located.error())};
    }
    const auto &[root, manifest]{*located};
    auto status{io::status_at(manifest)};
    if (!status) {
        return std::unexpected{std::move(status.error())};
    }
    if (!status->exists) {
        return std::unexpected{make_error(
            error_code::not_found,
            fmt::format("composition bundle '{}' has no bundle.toml", path))};
    }
    if (!status->regular || status->symlink) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("composition bundle '{}' manifest '{}' must be a "
                        "regular file",
                        path, manifest))};
    }
    return parse_manifest(manifest, root);
}

auto discover_composition_bundle(const composition_bundle_options &options)
    -> result<std::optional<composition_bundle>> {
    if (!options.bundle.empty()) {
        auto bundle{load_composition_bundle(options.bundle)};
        if (!bundle) {
            return std::unexpected{std::move(bundle.error())};
        }
        return std::optional<composition_bundle>{std::move(*bundle)};
    }
    auto working{options.working_directory};
    if (working.empty()) {
        auto current{io::current_path()};
        if (!current) {
            return std::unexpected{std::move(current.error())};
        }
        working = std::move(*current);
    }
    auto executable{options.executable};
    if (executable.empty()) {
        auto path{platform::executable_path()};
        if (!path) {
            return std::unexpected{std::move(path.error())};
        }
        executable = std::move(*path);
    }
    for (const auto &root : io::candidate_roots(working, executable)) {
        const auto candidate{data::join_path(
            data::join_path(root, "composition.bundle"), "bundle.toml")};
        auto status{io::status_at(candidate)};
        if (!status) {
            return std::unexpected{make_error(
                status.error().code,
                fmt::format("failed to inspect composition bundle candidate "
                            "'{}': {}",
                            candidate, status.error().message))};
        }
        if (!status->exists) {
            continue;
        }
        if (status->symlink) {
            return std::unexpected{make_error(
                error_code::permission_denied,
                fmt::format("composition bundle '{}' must not be a symbolic "
                            "link",
                            candidate))};
        }
        if (!status->regular) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("composition bundle '{}' manifest '{}' must be a "
                            "regular file",
                            candidate, candidate))};
        }
        auto bundle{load_composition_bundle(candidate)};
        if (!bundle) {
            return std::unexpected{std::move(bundle.error())};
        }
        return std::optional<composition_bundle>{std::move(*bundle)};
    }
    return std::optional<composition_bundle>{std::nullopt};
}

auto pack_composition_bundle(const composition_bundle_pack_options &options)
    -> result<composition_bundle> {
    if (options.gamepack.empty()) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "mods bundle: --gamepack <path> is required")};
    }
    if (options.out.empty()) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "mods bundle: --out <directory> is required")};
    }
    const auto lock_path{
        options.lock.empty()
            ? data::join_path(io::parent_directory(options.gamepack),
                              "mods.lock")
            : options.lock};
    auto lock{mod::read_mod_lock(lock_path)};
    if (!lock) {
        return std::unexpected{std::move(lock.error())};
    }
    auto lock_profile{check_lock_profile(*lock)};
    if (!lock_profile) {
        return std::unexpected{std::move(lock_profile.error())};
    }
    auto spec{mod::load_gamepack_spec(options.gamepack, "server")};
    if (!spec) {
        return std::unexpected{std::move(spec.error())};
    }
    if (spec->id != lock->gamepack_id ||
        spec->version != lock->gamepack_version) {
        return std::unexpected{make_error(
            error_code::version_mismatch,
            fmt::format("mods bundle: gamepack '{}' is {}@{} but '{}' was "
                        "written for {}@{}",
                        options.gamepack, spec->id, spec->version, lock_path,
                        lock->gamepack_id, lock->gamepack_version))};
    }
    for (const auto &root : options.roots) {
        auto valid{check_source_directory(root, "root")};
        if (!valid) {
            return std::unexpected{std::move(valid.error())};
        }
        auto within{path_is_within(options.out, root)};
        if (!within) {
            return std::unexpected{std::move(within.error())};
        }
        if (*within) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("mods bundle: output '{}' must not be inside "
                            "input tree '{}'",
                            options.out, root))};
        }
    }
    if (!options.content_root.empty()) {
        auto valid{
            check_source_directory(options.content_root, "content root")};
        if (!valid) {
            return std::unexpected{std::move(valid.error())};
        }
        auto within{path_is_within(options.out, options.content_root)};
        if (!within) {
            return std::unexpected{std::move(within.error())};
        }
        if (*within) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("mods bundle: output '{}' must not be inside "
                            "input tree '{}'",
                            options.out, options.content_root))};
        }
    }
    auto out_status{io::status_at(options.out)};
    if (!out_status) {
        return std::unexpected{std::move(out_status.error())};
    }
    bool out_exists_empty{false};
    if (out_status->exists) {
        if (!out_status->directory || out_status->symlink) {
            return std::unexpected{make_error(
                error_code::already_exists,
                fmt::format("mods bundle: output '{}' already exists",
                            options.out))};
        }
        auto entries{io::list_directory(options.out)};
        if (!entries) {
            return std::unexpected{std::move(entries.error())};
        }
        if (!entries->empty()) {
            return std::unexpected{make_error(
                error_code::already_exists,
                fmt::format("mods bundle: output directory '{}' is not empty",
                            options.out))};
        }
        out_exists_empty = true;
    }

    const auto staging{
        fmt::format("{}.staging-{}", options.out, platform::process_id())};
    auto staging_status{io::status_at(staging)};
    if (!staging_status) {
        return std::unexpected{std::move(staging_status.error())};
    }
    if (staging_status->exists) {
        return std::unexpected{make_error(
            error_code::already_exists,
            fmt::format("mods bundle: staging directory '{}' already exists",
                        staging))};
    }
    staging_guard cleanup{staging};
    auto created{io::create_directories(staging)};
    if (!created) {
        return std::unexpected{std::move(created.error())};
    }

    copy_budget budget{};
    const auto gamepack_dest{
        data::join_path(staging, "gamepack/gamepack.toml")};
    created = io::create_directories(data::join_path(staging, "gamepack"));
    if (!created) {
        return std::unexpected{std::move(created.error())};
    }
    auto copied{copy_file_checked(options.gamepack, gamepack_dest, budget)};
    if (!copied) {
        return std::unexpected{std::move(copied.error())};
    }
    const auto lock_dest{data::join_path(staging, "mods.lock")};
    copied = copy_file_checked(lock_path, lock_dest, budget);
    if (!copied) {
        return std::unexpected{std::move(copied.error())};
    }
    std::vector<std::string> root_entries{};
    for (std::size_t index = 0; index < options.roots.size(); ++index) {
        const auto relative{fmt::format("roots/{}", index)};
        auto copied_root{copy_tree_checked(options.roots[index],
                                           data::join_path(staging, relative),
                                           0, budget)};
        if (!copied_root) {
            return std::unexpected{std::move(copied_root.error())};
        }
        root_entries.push_back(relative);
    }
    bool has_content_root{false};
    if (!options.content_root.empty()) {
        auto copied_content{
            copy_tree_checked(options.content_root,
                              data::join_path(staging, "content"), 0, budget)};
        if (!copied_content) {
            return std::unexpected{std::move(copied_content.error())};
        }
        has_content_root = true;
    }

    auto manifest{fmt::format(
        "format_version = {}\n"
        "profile = {}\n"
        "build_id = {}\n"
        "composition_digest = {}\n"
        "gamepack = {}\n"
        "lock = {}\n",
        bundle_format_version, core::config::toml_string(lock->profile),
        core::config::toml_string(lock->build_id),
        core::config::toml_string(lock->fingerprint()),
        core::config::toml_string("gamepack/gamepack.toml"),
        core::config::toml_string("mods.lock"))};
    if (!root_entries.empty()) {
        manifest += "roots = [";
        for (std::size_t index = 0; index < root_entries.size(); ++index) {
            if (index > 0) {
                manifest += ", ";
            }
            manifest += core::config::toml_string(root_entries[index]);
        }
        manifest += "]\n";
    }
    if (has_content_root) {
        manifest += fmt::format("content_root = {}\n",
                                core::config::toml_string("content"));
    }
    auto written{io::atomic_write_text(data::join_path(staging, "bundle.toml"),
                                       manifest)};
    if (!written) {
        return std::unexpected{std::move(written.error())};
    }
    auto staged{load_composition_bundle(staging)};
    if (!staged) {
        return std::unexpected{std::move(staged.error())};
    }
    if (out_exists_empty) {
        auto removed{io::remove_tree(options.out)};
        if (!removed) {
            return std::unexpected{std::move(removed.error())};
        }
    }
    auto renamed{io::rename_path(staging, options.out)};
    if (!renamed) {
        return std::unexpected{std::move(renamed.error())};
    }
    cleanup.active = false;
    return load_composition_bundle(options.out);
}

auto run_composition_bundle_pack(const composition_bundle_pack_options &options)
    -> int {
    auto bundle{pack_composition_bundle(options)};
    if (!bundle) {
        return report_error(bundle.error());
    }
    fmt::print(
        "packed composition bundle '{}': profile '{}' build '{}' digest {}\n",
        bundle->root, bundle->profile, bundle->build_id,
        bundle->composition_digest);
    return 0;
}

} // namespace refrain::app
