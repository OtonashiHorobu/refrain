// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/app/mod_profile.hpp>

#include <refrain/app/services.hpp>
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
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::app {

namespace io = core::io;

namespace {

constexpr std::int64_t bundle_format_version{1};
constexpr std::uint64_t max_manifest_bytes{1ULL * 1024ULL * 1024ULL};
constexpr std::uint64_t max_bundle_file_bytes{1024ULL * 1024ULL * 1024ULL};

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

[[nodiscard]] auto validate_relative_path(std::string_view value,
                                          std::string_view label) -> status {
    if (value.empty()) {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("composition bundle: {} must not be empty", label))};
    }
    if (value.front() == '/' || value.find('\\') != std::string_view::npos) {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("composition bundle: {} '{}' must be a relative "
                        "POSIX-style path",
                        label, value))};
    }
    if (value.size() >= 2 && value[1] == ':') {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("composition bundle: {} '{}' must be a relative "
                        "POSIX-style path",
                        label, value))};
    }
    auto start{std::size_t{0}};
    while (start <= value.size()) {
        const auto slash{value.find('/', start)};
        const auto segment{value.substr(start, slash == std::string_view::npos
                                                   ? value.size() - start
                                                   : slash - start)};
        if (segment.empty() || segment == "." || segment == "..") {
            return std::unexpected{make_error(
                error_code::parse_error,
                fmt::format("composition bundle: {} '{}' must not contain "
                            "empty, '.' or '..' path segments",
                            label, value))};
        }
        if (slash == std::string_view::npos) {
            break;
        }
        start = slash + 1;
    }
    return status_ok();
}

[[nodiscard]] auto resolve_relative(std::string_view root,
                                    std::string_view relative,
                                    std::string_view label)
    -> result<std::string> {
    auto valid{validate_relative_path(relative, label)};
    if (!valid) {
        return std::unexpected{std::move(valid.error())};
    }
    return data::join_path(root, relative);
}

[[nodiscard]] auto require_string(const core::config::document &doc,
                                  std::string_view key,
                                  std::string_view manifest)
    -> result<std::string> {
    const std::array<std::string_view, 1> key_path{key};
    auto value{doc.get_string_at(key_path)};
    if (!value) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       fmt::format("composition bundle '{}': {}: {}", manifest,
                                   key, value.error().message))};
    }
    if (value->empty()) {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("composition bundle '{}': {} must not be empty",
                        manifest, key))};
    }
    return value;
}

[[nodiscard]] auto check_exists_regular(std::string_view path,
                                        std::string_view manifest,
                                        std::string_view label) -> status {
    auto status{io::status_at(path)};
    if (!status) {
        return std::unexpected{std::move(status.error())};
    }
    if (!status->exists) {
        return std::unexpected{make_error(
            error_code::not_found,
            fmt::format("composition bundle '{}': {} '{}' does not exist",
                        manifest, label, path))};
    }
    if (!status->regular || status->symlink) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("composition bundle '{}': {} '{}' must be a regular "
                        "file",
                        manifest, label, path))};
    }
    return status_ok();
}

[[nodiscard]] auto check_exists_directory(std::string_view path,
                                          std::string_view manifest,
                                          std::string_view label) -> status {
    auto status{io::status_at(path)};
    if (!status) {
        return std::unexpected{std::move(status.error())};
    }
    if (!status->exists) {
        return std::unexpected{make_error(
            error_code::not_found,
            fmt::format("composition bundle '{}': {} '{}' does not exist",
                        manifest, label, path))};
    }
    if (!status->directory || status->symlink) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("composition bundle '{}': {} '{}' must be a directory",
                        manifest, label, path))};
    }
    return status_ok();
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

    composition_bundle bundle{};
    bundle.root = std::string{root};
    bundle.manifest = std::string{manifest_path};
    auto profile{require_string(doc, "profile", manifest_path)};
    if (!profile) {
        return std::unexpected{std::move(profile.error())};
    }
    bundle.profile = std::move(*profile);
    auto build_id{require_string(doc, "build_id", manifest_path)};
    if (!build_id) {
        return std::unexpected{std::move(build_id.error())};
    }
    bundle.build_id = std::move(*build_id);
    auto digest{require_string(doc, "composition_digest", manifest_path)};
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

    auto gamepack_rel{require_string(doc, "gamepack", manifest_path)};
    if (!gamepack_rel) {
        return std::unexpected{std::move(gamepack_rel.error())};
    }
    auto gamepack{resolve_relative(root, *gamepack_rel, "gamepack")};
    if (!gamepack) {
        return std::unexpected{std::move(gamepack.error())};
    }
    bundle.gamepack = std::move(*gamepack);

    auto lock_rel{require_string(doc, "lock", manifest_path)};
    if (!lock_rel) {
        return std::unexpected{std::move(lock_rel.error())};
    }
    auto lock{resolve_relative(root, *lock_rel, "lock")};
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
            auto resolved{resolve_relative(root, (*roots)[index],
                                           fmt::format("roots[{}]", index))};
            if (!resolved) {
                return std::unexpected{std::move(resolved.error())};
            }
            bundle.roots.push_back(std::move(*resolved));
        }
    }
    const std::array<std::string_view, 1> content_path{"content_root"};
    if (doc.contains_at(content_path)) {
        auto content_rel{require_string(doc, "content_root", manifest_path)};
        if (!content_rel) {
            return std::unexpected{std::move(content_rel.error())};
        }
        auto content{resolve_relative(root, *content_rel, "content_root")};
        if (!content) {
            return std::unexpected{std::move(content.error())};
        }
        bundle.content_root = std::move(*content);
    }

    auto valid{
        check_exists_regular(bundle.gamepack, manifest_path, "gamepack")};
    if (!valid) {
        return std::unexpected{std::move(valid.error())};
    }
    valid = check_exists_regular(bundle.lock, manifest_path, "lock");
    if (!valid) {
        return std::unexpected{std::move(valid.error())};
    }
    for (const auto &entry : bundle.roots) {
        valid = check_exists_directory(entry, manifest_path, "root");
        if (!valid) {
            return std::unexpected{std::move(valid.error())};
        }
    }
    if (!bundle.content_root.empty()) {
        valid = check_exists_directory(bundle.content_root, manifest_path,
                                       "content_root");
        if (!valid) {
            return std::unexpected{std::move(valid.error())};
        }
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

[[nodiscard]] auto copy_file_checked(std::string_view source,
                                     std::string_view destination) -> status {
    auto bytes{io::read_file(
        source, io::read_options{.max_bytes = max_bundle_file_bytes,
                                 .allow_symlink = false})};
    if (!bytes) {
        return std::unexpected{std::move(bytes.error())};
    }
    return io::atomic_write_file(destination, *bytes);
}

[[nodiscard]] auto copy_tree_checked(std::string_view source,
                                     std::string_view destination) -> status {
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
        return copy_file_checked(source, destination);
    }
    if (!status->directory) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("refusing to package non-regular entry '{}'", source))};
    }
    auto created{io::create_directories(destination)};
    if (!created) {
        return created;
    }
    auto entries{io::list_directory(source)};
    if (!entries) {
        return std::unexpected{std::move(entries.error())};
    }
    for (const auto &entry : *entries) {
        auto copied{copy_tree_checked(data::join_path(source, entry),
                                      data::join_path(destination, entry))};
        if (!copied) {
            return copied;
        }
    }
    return status_ok();
}

[[nodiscard]] auto validate_manifest_literal(std::string_view value,
                                             std::string_view label) -> status {
    for (const char character : value) {
        const auto byte{static_cast<unsigned char>(character)};
        if (byte < 0x20 || byte >= 0x7f || character == '"' ||
            character == '\\') {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("{} '{}' cannot be written to bundle.toml: it "
                            "must be printable ASCII without quotes or "
                            "backslashes",
                            label, value))};
        }
    }
    return status_ok();
}

[[nodiscard]] auto candidate_bundle_roots(std::string_view working_directory,
                                          std::string_view executable)
    -> std::vector<std::string> {
    std::vector<std::string> roots{};
    if (!working_directory.empty()) {
        roots.emplace_back(working_directory);
    }
    if (!executable.empty()) {
        auto directory{io::parent_directory(executable)};
        for (std::size_t depth = 0; depth < 4 && !directory.empty(); ++depth) {
            if (std::ranges::find(roots, directory) == roots.end()) {
                roots.push_back(directory);
            }
            const auto parent{io::parent_directory(directory)};
            if (parent == directory || parent.empty()) {
                break;
            }
            directory = parent;
        }
    }
    return roots;
}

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
    for (const auto &root : candidate_bundle_roots(working, executable)) {
        const auto candidate{data::join_path(
            data::join_path(root, "composition.bundle"), "bundle.toml")};
        if (!io::is_regular_file(candidate)) {
            continue;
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
    auto literal{validate_manifest_literal(lock->profile, "profile")};
    if (!literal) {
        return std::unexpected{std::move(literal.error())};
    }
    literal = validate_manifest_literal(lock->build_id, "build_id");
    if (!literal) {
        return std::unexpected{std::move(literal.error())};
    }
    for (const auto &root : options.roots) {
        auto status{io::status_at(root)};
        if (!status) {
            return std::unexpected{std::move(status.error())};
        }
        if (!status->exists) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("mods bundle: root '{}' does not exist", root))};
        }
        if (!status->directory || status->symlink) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("mods bundle: root '{}' must be a directory",
                            root))};
        }
    }
    if (!options.content_root.empty()) {
        auto status{io::status_at(options.content_root)};
        if (!status) {
            return std::unexpected{std::move(status.error())};
        }
        if (!status->exists) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("mods bundle: content root '{}' does not exist",
                            options.content_root))};
        }
        if (!status->directory || status->symlink) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("mods bundle: content root '{}' must be a "
                            "directory",
                            options.content_root))};
        }
    }
    auto out_status{io::status_at(options.out)};
    if (!out_status) {
        return std::unexpected{std::move(out_status.error())};
    }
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
    } else {
        auto created{io::create_directories(options.out)};
        if (!created) {
            return std::unexpected{std::move(created.error())};
        }
    }

    const auto gamepack_dest{
        data::join_path(options.out, "gamepack/gamepack.toml")};
    auto created{
        io::create_directories(data::join_path(options.out, "gamepack"))};
    if (!created) {
        return std::unexpected{std::move(created.error())};
    }
    auto copied{copy_file_checked(options.gamepack, gamepack_dest)};
    if (!copied) {
        return std::unexpected{std::move(copied.error())};
    }
    const auto lock_dest{data::join_path(options.out, "mods.lock")};
    copied = copy_file_checked(lock_path, lock_dest);
    if (!copied) {
        return std::unexpected{std::move(copied.error())};
    }
    std::vector<std::string> root_entries{};
    for (std::size_t index = 0; index < options.roots.size(); ++index) {
        const auto relative{fmt::format("roots/{}", index)};
        auto copied_root{copy_tree_checked(
            options.roots[index], data::join_path(options.out, relative))};
        if (!copied_root) {
            return std::unexpected{std::move(copied_root.error())};
        }
        root_entries.push_back(relative);
    }
    bool has_content_root{false};
    if (!options.content_root.empty()) {
        auto copied_content{copy_tree_checked(
            options.content_root, data::join_path(options.out, "content"))};
        if (!copied_content) {
            return std::unexpected{std::move(copied_content.error())};
        }
        has_content_root = true;
    }

    auto manifest{fmt::format("format_version = {}\n"
                              "profile = \"{}\"\n"
                              "build_id = \"{}\"\n"
                              "composition_digest = \"{}\"\n"
                              "gamepack = \"gamepack/gamepack.toml\"\n"
                              "lock = \"mods.lock\"\n",
                              bundle_format_version, lock->profile,
                              lock->build_id, lock->fingerprint())};
    if (!root_entries.empty()) {
        manifest += "roots = [";
        for (std::size_t index = 0; index < root_entries.size(); ++index) {
            if (index > 0) {
                manifest += ", ";
            }
            manifest += fmt::format("\"{}\"", root_entries[index]);
        }
        manifest += "]\n";
    }
    if (has_content_root) {
        manifest += "content_root = \"content\"\n";
    }
    auto written{io::atomic_write_text(
        data::join_path(options.out, "bundle.toml"), manifest)};
    if (!written) {
        return std::unexpected{std::move(written.error())};
    }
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
