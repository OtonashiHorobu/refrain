// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Resource-pack delivery policy. The archive contract (deterministic bytes,
// merge rules, validation ceilings) is covered in
// `test/data/test_resource_pack.cpp` and the packet lifecycle in
// `test/net/test_resource_pack.cpp`; the suite here pins what delivery alone
// decides: that a pack is never announced at an address no client can fetch,
// that identical content emits no protocol traffic, that the embedded image and
// the mounted layers merge into one archive, that a mod bundle's nested tree
// reaches the path the client reads, and that a failed composition keeps the
// working pack instead of withdrawing it.

#include <refrain/builtin/image.hpp>
#include <refrain/core/config.hpp>
#include <refrain/core/io.hpp>
#include <refrain/data/builtin_image.hpp>
#include <refrain/data/content_view.hpp>
#include <refrain/data/resource_pack.hpp>
#include <refrain/data/vfs.hpp>
#include <refrain/net/message.hpp>
#include <refrain/server/resource_pack_delivery.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "support/scratch_directory.hpp"

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace fs = std::filesystem;
using refrain::core::config::document;
using refrain::core::config::store;
using refrain::core::config::view;
using refrain::data::build_builtin_image;
using refrain::data::builtin_image_input;
using refrain::data::content_source;
using refrain::data::content_source_kind;
using refrain::data::content_view;
using refrain::data::open_builtin_image_pack;
using refrain::data::open_zip_pack;
using refrain::data::pack;
using refrain::server::default_resource_pack_description;
using refrain::server::resource_pack_config_keys;
using refrain::server::resource_pack_delivery;
using refrain::server::resource_pack_delivery_settings;
using refrain::server::resource_pack_settings_from_config;
using refrain::test_support::scratch_directory;

constexpr std::string_view root_table{"assets/refrain/lang/en_us.json"};
constexpr std::string_view bundle_table{
    "mods/demo/assets/demo/lang/en_us.json"};
constexpr std::string_view bundle_index{"mods/mods.index.toml"};
constexpr std::string_view bundle_data{
    "mods/demo/data/refrain/lang/en_us.json"};
constexpr std::string_view promoted_table{"assets/demo/lang/en_us.json"};
constexpr std::string_view vanilla_table{"assets/minecraft/lang/en_us.json"};
constexpr std::string_view vanilla_bundle_table{
    "mods/demo/assets/minecraft/lang/en_us.json"};

/// A one-key language table in the shape a client parses.
[[nodiscard]] auto table(std::string_view key, std::string_view text)
    -> std::string {
    return "{\"" + std::string{key} + "\":\"" + std::string{text} + "\"}";
}

[[nodiscard]] auto bytes_of(std::string_view text) -> std::vector<std::byte> {
    const std::span<const std::byte> raw{
        std::as_bytes(std::span<const char>{text.data(), text.size()})};
    return {raw.begin(), raw.end()};
}

/// Write one file under a layer root, creating parent directories. A test layer
/// carries only client-asset and bundle paths, so no pack manifest is required
/// to mount it: a manifest belongs to the composed archive, not to a layer.
[[nodiscard]] auto write_file(const fs::path &root, std::string_view relative,
                              std::string_view text) -> bool {
    const auto target{root / fs::path{std::string{relative}}};
    std::error_code error{};
    fs::create_directories(target.parent_path(), error);
    if (error) {
        return false;
    }
    return refrain::core::io::write_file(
               target.string(),
               std::as_bytes(std::span{text.data(), text.size()}))
        .has_value();
}

[[nodiscard]] auto directory_layer(const fs::path &root, std::string_view label)
    -> content_source {
    return content_source{
        .kind = content_source_kind::directory,
        .path = root.string(),
        .label = std::string{label},
    };
}

/// A view mounting the given layers in the given order. An empty layer list is
/// a valid empty view, which is how the no-content case is reached.
[[nodiscard]] auto view_of(std::initializer_list<content_source> layers)
    -> std::optional<content_view> {
    const std::vector<content_source> sources{layers};
    auto built{content_view::build(std::span<const content_source>{sources})};
    if (!built) {
        return std::nullopt;
    }
    return std::move(*built);
}

/// A built-in content image, i.e. the tree that exists before any mod bundle is
/// mounted as a content layer. `kept` must outlive the returned pack because
/// the pack borrows the image bytes.
[[nodiscard]] auto
builtin_pack(std::initializer_list<std::pair<std::string, std::string>> files,
             std::vector<std::byte> &kept) -> std::unique_ptr<pack> {
    std::vector<builtin_image_input> inputs{};
    for (const auto &[path, text] : files) {
        inputs.push_back(builtin_image_input{
            .path = path,
            .data = bytes_of(text),
        });
    }
    auto built{
        build_builtin_image(std::span<const builtin_image_input>{inputs})};
    if (!built) {
        return {};
    }
    kept = std::move(*built);
    auto opened{
        open_builtin_image_pack(std::span<const std::byte>{kept}, "builtin")};
    if (!opened) {
        kept.clear();
        return {};
    }
    return std::move(*opened);
}

/// A configuration view over the given `network` body, so the operator-facing
/// reader is exercised without writing a file. A view holds an immutable
/// snapshot, so it stays valid after the store goes away.
[[nodiscard]] auto network_view(std::string_view body) -> std::optional<view> {
    auto parsed{document::parse_text(body, "<memory>")};
    if (!parsed) {
        return std::nullopt;
    }
    auto mounted{store::empty()};
    if (auto applied{mounted.apply_document("network", *parsed)}; !applied) {
        return std::nullopt;
    }
    auto opened{mounted.module("network")};
    if (!opened) {
        return std::nullopt;
    }
    return std::move(*opened);
}

/// Delivery the composition can actually be announced under: an archive
/// directory and a base URL, both under the test's control.
[[nodiscard]] auto usable_settings(const scratch_directory &scratch)
    -> resource_pack_delivery_settings {
    resource_pack_delivery_settings settings{};
    settings.directory = scratch.path() / "packs";
    settings.base_url = "https://packs.example.test/refrain";
    return settings;
}

[[nodiscard]] auto file_exists(const fs::path &path) -> bool {
    std::error_code error{};
    return !path.empty() && fs::exists(path, error) && !error;
}

/// Number of archive entries whose path is exactly `path`.
[[nodiscard]] auto entry_count(const pack &archive, std::string_view path)
    -> std::size_t {
    std::size_t found{};
    for (const auto &file : archive.entries()) {
        found += file.path == path ? 1U : 0U;
    }
    return found;
}

/// The delivered table for one archive path, or an empty string when the
/// archive cannot be opened or has no such entry.
[[nodiscard]] auto delivered_text(const fs::path &archive,
                                  std::string_view path) -> std::string {
    auto opened{open_zip_pack(archive.string(), "published")};
    if (!opened) {
        return {};
    }
    auto text{(*opened)->read_text(path)};
    return text ? std::move(*text) : std::string{};
}

[[nodiscard]] auto delivered_entry_count(const fs::path &archive,
                                         std::string_view path) -> std::size_t {
    auto opened{open_zip_pack(archive.string(), "published")};
    if (!opened) {
        return 0U;
    }
    return entry_count(**opened, path);
}

[[nodiscard]] auto has_manifest(const fs::path &archive) -> bool {
    auto opened{open_zip_pack(archive.string(), "published")};
    return opened && (*opened)->find("pack.mcmeta") != nullptr;
}

} // namespace

suite<"server/resource-pack-delivery"> resource_pack_delivery_tests = [] {
    "delivery stays silent without a fetchable address"_test = [] {
        const scratch_directory scratch{};
        const auto layers{directory_layer(scratch.path(), "layer")};
        const bool written{write_file(scratch.path(), root_table,
                                      table("refrain.a", "first"))};
        expect(written);
        auto mounted{view_of({layers})};
        expect(mounted.has_value());
        if (!mounted) {
            return;
        }
        // The content is deliverable; only the address is missing, so the layer
        // list is non-empty while the announcement is suppressed.
        const auto content{
            resource_pack_delivery::layers_for(&*mounted, nullptr)};
        expect(content.options.layers.size() == 1U);

        resource_pack_delivery delivery{};
        expect(not delivery.enabled());
        expect(delivery.unavailable_reason().find("base url") !=
               std::string_view::npos);
        auto published{delivery.republish(&*mounted)};
        // Silence is not failure: a server that was never configured to deliver
        // packs must keep booting and must not report an error to the operator.
        expect(published.has_value());
        if (published) {
            expect(not published->has_value());
        }
        expect(delivery.path().empty());
        expect(not delivery.changed());
        expect(delivery.hash().empty());
        expect(delivery.last_error().empty());
        // Without a publisher there is nothing to tear down, so withdrawal is
        // silent rather than a pop packet a client never received a push for.
        auto withdrawn{delivery.withdraw()};
        expect(withdrawn.has_value());
        if (withdrawn) {
            expect(not withdrawn->has_value());
        }
        expect(not delivery.changed());
    };

    "configuring an address later starts delivery"_test = [] {
        const scratch_directory scratch{};
        const auto layers{directory_layer(scratch.path(), "layer")};
        const bool written{write_file(scratch.path(), root_table,
                                      table("refrain.a", "first"))};
        expect(written);
        auto mounted{view_of({layers})};
        expect(mounted.has_value());
        if (!mounted) {
            return;
        }
        resource_pack_delivery delivery{};
        expect(not delivery.enabled());
        // Reconfiguration must rebuild the publisher, not leave the earlier
        // disabled decision in place.
        delivery.configure(usable_settings(scratch));
        expect(delivery.enabled());
        expect(delivery.unavailable_reason().empty());
        const auto published{delivery.republish(&*mounted)};
        expect(published.has_value())
            << (published ? std::string{"ok"} : published.error().message);
        if (!published || !published->has_value()) {
            return;
        }
        expect((*published)
                   ->descriptor.url.starts_with(
                       "https://packs.example.test/refrain/"));
        expect(file_exists(delivery.path()));
    };

    "a bare host is enough to name the archive"_test = [] {
        const scratch_directory scratch{};
        const auto layers{directory_layer(scratch.path(), "layer")};
        const bool written{write_file(scratch.path(), root_table,
                                      table("refrain.a", "first"))};
        expect(written);
        auto mounted{view_of({layers})};
        expect(mounted.has_value());
        if (!mounted) {
            return;
        }
        auto settings{usable_settings(scratch)};
        settings.base_url.clear();
        settings.server_host = "play.example.test";
        resource_pack_delivery delivery{settings};
        expect(delivery.enabled());
        const auto published{delivery.republish(&*mounted)};
        expect(published.has_value());
        if (!published || !published->has_value()) {
            return;
        }
        // An operator who serves the pack on the server's own address should
        // not have to repeat that address in a second key.
        expect((*published)->descriptor.url ==
               "https://play.example.test/" + (*published)->descriptor.hash +
                   ".zip");
    };

    "a base url without a scheme fails the announcement"_test = [] {
        const scratch_directory scratch{};
        const auto layers{directory_layer(scratch.path(), "layer")};
        const bool written{write_file(scratch.path(), root_table,
                                      table("refrain.a", "first"))};
        expect(written);
        auto mounted{view_of({layers})};
        expect(mounted.has_value());
        if (!mounted) {
            return;
        }
        auto settings{usable_settings(scratch)};
        settings.base_url = "packs.example.test";
        resource_pack_delivery delivery{settings};
        auto published{delivery.republish(&*mounted)};
        // A scheme-less address is a typo, not a policy choice, so it must be
        // reported rather than delivered as a URL no client can parse.
        expect(not published.has_value());
        if (published) {
            return;
        }
        expect(delivery.last_error().find("scheme") != std::string_view::npos);
        expect(not delivery.changed());
        expect(delivery.hash().empty());
        // Nothing may be left on disk for a pack that was never announced.
        expect(not file_exists(delivery.path()));
    };

    "the operator keys reach the delivery settings"_test = [] {
        const auto blank{network_view("server_name = \"plain\"")};
        expect(blank.has_value());
        if (!blank) {
            return;
        }
        const auto defaults{resource_pack_settings_from_config(*blank)};
        expect(defaults.directory.empty());
        expect(defaults.base_url.empty());
        expect(defaults.server_host.empty());
        expect(defaults.required == false);
        expect(defaults.prompt.empty());
        expect(defaults.description.empty());
        expect(defaults.pack_format == 0);
        expect(defaults.min_format == 0);
        expect(defaults.max_format == 0);
        expect(defaults.max_archive_bytes == 0U);
        expect(defaults.max_content_bytes == 0U);

        // Each advertised key must move exactly its own setting, so the list
        // the default writer and the documentation share cannot drift from the
        // reader.
        struct probe {
            std::string_view key;
            std::string_view body;
        };
        const std::vector<probe> probes{
            probe{"resource_pack_directory",
                  "resource_pack_directory = \"packs\""},
            probe{"resource_pack_base_url",
                  "resource_pack_base_url = \"https://cdn.example.test/v3\""},
            probe{"resource_pack_host", "resource_pack_host = \"play.test\""},
            probe{"resource_pack_required", "resource_pack_required = true"},
            probe{"resource_pack_prompt",
                  "resource_pack_prompt = \"join with the pack\""},
            probe{"resource_pack_description",
                  "resource_pack_description = \"the pack\""},
            probe{"resource_pack_format", "resource_pack_format = 31"},
            probe{"resource_pack_min_format", "resource_pack_min_format = 29"},
            probe{"resource_pack_max_format", "resource_pack_max_format = 34"},
            probe{"resource_pack_max_archive_bytes",
                  "resource_pack_max_archive_bytes = 4096"},
            probe{"resource_pack_max_content_bytes",
                  "resource_pack_max_content_bytes = 8192"},
        };
        expect(probes.size() == std::size(resource_pack_config_keys));
        for (std::size_t index{}; index < probes.size(); ++index) {
            const auto &entry{probes[index]};
            expect(entry.key == resource_pack_config_keys[index]);
            const auto single{network_view(entry.body)};
            expect(single.has_value());
            if (!single) {
                continue;
            }
            const auto read{resource_pack_settings_from_config(*single)};
            const bool moved{
                read.directory != defaults.directory ||
                read.base_url != defaults.base_url ||
                read.server_host != defaults.server_host ||
                read.required != defaults.required ||
                read.prompt != defaults.prompt ||
                read.description != defaults.description ||
                read.pack_format != defaults.pack_format ||
                read.min_format != defaults.min_format ||
                read.max_format != defaults.max_format ||
                read.max_archive_bytes != defaults.max_archive_bytes ||
                read.max_content_bytes != defaults.max_content_bytes};
            expect(moved) << "advertised key " << std::string{entry.key}
                          << " is not read";
        }

        // An unlisted key is ignored rather than rejected, so an operator
        // editing a shared file cannot break the server with an unrelated typo.
        const auto extra{network_view("resource_pack_unlisted = \"x\"")};
        expect(extra.has_value());
        if (extra) {
            const auto ignored{resource_pack_settings_from_config(*extra)};
            expect(ignored.directory == defaults.directory);
            expect(ignored.base_url == defaults.base_url);
        }
    };

    "an empty composition announces nothing"_test = [] {
        const scratch_directory scratch{};
        auto empty{view_of({})};
        expect(empty.has_value());
        if (!empty) {
            return;
        }
        const auto settings{usable_settings(scratch)};
        resource_pack_delivery delivery{settings};
        expect(delivery.enabled());
        auto published{delivery.republish(&*empty)};
        // A server with only datapack content has no pack to deliver, and that
        // is normal rather than an error: no announcement, no file, no report.
        expect(published.has_value());
        if (published) {
            expect(not published->has_value());
        }
        expect(delivery.path().empty());
        expect(not delivery.report().has_value());
        expect(not delivery.pop_packets().has_value());
        expect(not delivery.changed());
        expect(delivery.last_error().empty());
    };

    "identical content publishes no new traffic"_test = [] {
        const scratch_directory scratch{};
        const auto layers{directory_layer(scratch.path(), "layer")};
        const bool written{write_file(scratch.path(), root_table,
                                      table("refrain.a", "first"))};
        expect(written);
        auto mounted{view_of({layers})};
        expect(mounted.has_value());
        if (!mounted) {
            return;
        }
        const auto settings{usable_settings(scratch)};
        resource_pack_delivery delivery{settings};
        const auto first{delivery.republish(&*mounted)};
        expect(first.has_value() && first->has_value());
        if (!first || !first->has_value()) {
            return;
        }
        expect(delivery.changed());
        expect((*first)->descriptor.hash == delivery.hash());
        expect((*first)->push.configuration.size() > 0U);
        expect((*first)->push.play.size() > 0U);
        expect(delivery.report().has_value());
        const fs::path archive{delivery.path()};
        expect(file_exists(archive));
        expect(archive.filename().string() ==
               (*first)->descriptor.hash + ".zip");
        // The archive must be a real pack the client can read, and the embedded
        // description must reach its manifest.
        expect(delivered_entry_count(archive, root_table) == 1U);
        const auto text{delivered_text(archive, root_table)};
        expect(text.find("refrain.a") != std::string_view::npos);
        expect(text.find("first") != std::string_view::npos);
        expect(has_manifest(archive));

        // A reload of unchanged content is the common case: the same
        // announcement is produced but `changed()` is false, so the caller
        // emits nothing and no connection or reconnect costs a download.
        const auto second{delivery.republish(&*mounted)};
        expect(second.has_value() && second->has_value());
        if (!second || !second->has_value()) {
            return;
        }
        expect(not delivery.changed());
        expect(delivery.hash() == (*first)->descriptor.hash);
        expect((*second)->descriptor.id == (*first)->descriptor.id);
        expect((*second)->descriptor.url == (*first)->descriptor.url);
        expect(not delivery.pop_packets().has_value());
        expect(delivery.path() == archive);
        // The archive is not rewritten for identical bytes either.
        std::error_code error{};
        const auto before{fs::last_write_time(archive, error)};
        expect(!error);
        const auto third{delivery.republish(&*mounted)};
        expect(third.has_value());
        const auto after{fs::last_write_time(archive, error)};
        expect(!error);
        expect(before == after);
    };

    "changed content changes the hash and the identity"_test = [] {
        const scratch_directory scratch{};
        resource_pack_delivery delivery{usable_settings(scratch)};
        const auto first_layer{directory_layer(scratch.path() / "one", "one")};
        const bool written{write_file(scratch.path() / "one", root_table,
                                      table("refrain.a", "first"))};
        expect(written);
        auto first_view{view_of({first_layer})};
        expect(first_view.has_value());
        if (!first_view) {
            return;
        }
        const auto announced{delivery.republish(&*first_view)};
        expect(announced.has_value() && announced->has_value());
        if (!announced || !announced->has_value()) {
            return;
        }
        const std::string previous_hash{delivery.hash()};
        const fs::path previous_path{delivery.path()};
        const auto previous_id{(*announced)->descriptor.id};

        const auto second_layer{directory_layer(scratch.path() / "two", "two")};
        const bool rewritten{write_file(scratch.path() / "two", root_table,
                                        table("refrain.a", "second"))};
        expect(rewritten);
        auto second_view{view_of({second_layer})};
        expect(second_view.has_value());
        if (!second_view) {
            return;
        }
        const auto replaced{delivery.republish(&*second_view)};
        expect(replaced.has_value() && replaced->has_value());
        if (!replaced || !replaced->has_value()) {
            return;
        }
        expect(delivery.changed());
        expect(delivery.hash() != previous_hash);
        expect(delivery.hash().size() == 40U);
        // A new hash needs a new pack identity, or a client that already
        // accepted the old pack would treat the new one as already installed.
        expect((*replaced)->descriptor.id != previous_id);
        expect((*replaced)->descriptor.hash == delivery.hash());
        expect((*replaced)->push.configuration.size() > 0U);
        // The replacement must carry a tear-down so the old pack leaves the
        // client instead of stacking beneath the new one.
        expect(delivery.pop_packets().has_value());
        expect(delivery.pop_packets()->configuration.size() > 0U);
        expect(delivery.pop_packets()->play.size() > 0U);
        // Only one archive may remain, or a long-running server accumulates
        // packs.
        expect(delivery.path() != previous_path);
        expect(not file_exists(previous_path));
        expect(file_exists(delivery.path()));
    };

    "the embedded image and mounted layers merge into one archive"_test = [] {
        const scratch_directory scratch{};
        std::vector<std::byte> kept{};
        const auto image{builtin_pack(
            {
                {std::string{promoted_table}, table("demo.hello", "image")},
                {std::string{bundle_table}, table("demo.hello", "bundled")},
                {std::string{bundle_data}, table("refrain.a", "datapack")},
                {std::string{bundle_index}, "[mods]\n"},
            },
            kept)};
        expect(image != nullptr);
        expect(!kept.empty());
        if (image == nullptr) {
            return;
        }
        const auto layers{directory_layer(scratch.path(), "layer")};
        const bool written{write_file(scratch.path(), root_table,
                                      table("refrain.a", "server")) &&
                           write_file(scratch.path(), promoted_table,
                                      table("demo.hello", "layer"))};
        expect(written);
        auto mounted{view_of({layers})};
        expect(mounted.has_value());
        if (!mounted) {
            return;
        }
        const auto content{
            resource_pack_delivery::layers_for(&*mounted, image.get())};
        // The image's own `assets/` tree contributes a root layer and its
        // nested bundle a promoted one, so both shapes reach the archive.
        expect(content.options.layers.size() >= 3U);
        resource_pack_delivery delivery{usable_settings(scratch)};
        const auto announced{delivery.republish(&*mounted, image.get())};
        expect(announced.has_value() && announced->has_value());
        if (!announced || !announced->has_value()) {
            return;
        }
        const fs::path archive{delivery.path()};
        // A client reads tables at the archive root, so a bundle's nested tree
        // has to be promoted: that promotion is what makes a mod's localisation
        // arrive, and it must not leave the nested copy behind.
        expect(delivered_entry_count(archive, root_table) == 1U);
        expect(delivered_entry_count(archive, promoted_table) == 1U);
        expect(delivered_entry_count(archive, bundle_table) == 0U);
        expect(delivered_entry_count(archive, bundle_data) == 0U);
        // A mod's data-side language file is not client content, and the
        // image's manifest is not the archive's: all are counted, none are
        // emitted.
        expect(delivery.report().has_value());
        if (delivery.report()) {
            // The report is the operator's view of what the merge decided. The
            // image's own root layer drops its bundle tree because a promoted
            // layer carries it, so those nested entries are counted as excluded
            // rather than silently missing; the nested data-side table and the
            // image index are counted as ignored because a client never reads
            // them from this archive.
            expect(delivery.report()->excluded == 3U)
                << "excluded=" << delivery.report()->excluded
                << " ignored=" << delivery.report()->ignored;
            expect(delivery.report()->ignored == 3U);
            expect(delivery.report()->languages.size() == 2U);
            // The composer reports emitted paths in sorted order, which is the
            // order they appear in the archive, so no re-sorting is needed
            // here: re-sorting would hide a change in the emitted order.
            const std::vector<std::string> expected{std::string{promoted_table},
                                                    std::string{root_table},
                                                    "pack.mcmeta"};
            expect(delivery.report()->files == expected);
        }
        // One archive serves every locale, so a client switching language costs
        // no new download: the hash already covers both tables. The higher
        // priority layer wins a shared key, so the merged text is the
        // operator's.
        const auto merged{delivered_text(archive, promoted_table)};
        expect(merged.find("demo.hello") != std::string_view::npos);
        expect(merged.find("layer") != std::string_view::npos);
        expect(merged.find("image") == std::string_view::npos);
        expect(delivery.hash() == (*announced)->descriptor.hash);
    };

    "a bundle shipping a vanilla table is refused and the pack survives"_test =
        [] {
            const scratch_directory scratch{};
            const auto good_layer{
                directory_layer(scratch.path() / "good", "good")};
            const bool good{write_file(scratch.path() / "good", root_table,
                                       table("refrain.a", "first"))};
            expect(good);
            const auto bad_layer{
                directory_layer(scratch.path() / "bad", "bad")};
            // The hazard: a mod bundle that ships the client's own English
            // table would overwrite the vanilla localisation for every player
            // whose language the server does not know, and it would
            // redistribute game assets the repository must not carry.
            const bool bad{
                write_file(scratch.path() / "bad", vanilla_bundle_table,
                           table("menu.singleplayer", "taken over"))};
            expect(bad);
            auto good_view{view_of({good_layer})};
            auto bad_view{view_of({bad_layer})};
            expect(good_view.has_value() && bad_view.has_value());
            if (!good_view || !bad_view) {
                return;
            }
            resource_pack_delivery delivery{usable_settings(scratch)};
            const auto announced{delivery.republish(&*good_view)};
            expect(announced.has_value() && announced->has_value());
            if (!announced || !announced->has_value()) {
                return;
            }
            const std::string working_hash{delivery.hash()};
            const auto rejected{delivery.republish(&*bad_view)};
            expect(not rejected.has_value());
            if (rejected) {
                return;
            }
            expect(delivery.last_error().find("vanilla") !=
                   std::string_view::npos);
            // A broken content layer is the author's mistake and must not cost
            // every connected client its localisation.
            expect(delivery.hash() == working_hash);
            expect(delivery.announcement().has_value());
            expect(not delivery.changed());
            expect(file_exists(delivery.path()));

            // The same table above the bundle directory is excluded rather than
            // refused, because a tree that carries legitimate content also
            // carries the client's own vanilla namespace: dropping it is the
            // documented policy.
            const auto mixed_layer{
                directory_layer(scratch.path() / "mixed", "mixed")};
            const bool mixed{write_file(scratch.path() / "mixed", root_table,
                                        table("refrain.a", "third")) &&
                             write_file(scratch.path() / "mixed", vanilla_table,
                                        table("menu.singleplayer", "ignored"))};
            expect(mixed);
            auto mixed_view{view_of({mixed_layer})};
            expect(mixed_view.has_value());
            if (!mixed_view) {
                return;
            }
            const auto replaced{delivery.republish(&*mixed_view)};
            expect(replaced.has_value() && replaced->has_value());
            if (!replaced || !replaced->has_value() || !delivery.report()) {
                return;
            }
            expect(delivery.last_error().empty());
            expect(delivery.report()->excluded == 1U);
            expect(delivered_entry_count(delivery.path(), vanilla_table) == 0U);
            expect(delivered_entry_count(delivery.path(), root_table) == 1U);
        };

    "a layer over its size ceiling fails instead of growing the pack"_test =
        [] {
            const scratch_directory scratch{};
            const auto layers{directory_layer(scratch.path(), "layer")};
            const bool written{write_file(scratch.path(), root_table,
                                          table("refrain.a", "first"))};
            expect(written);
            auto mounted{view_of({layers})};
            expect(mounted.has_value());
            if (!mounted) {
                return;
            }
            auto settings{usable_settings(scratch)};
            settings.max_content_bytes = 16U;
            resource_pack_delivery delivery{settings};
            const auto rejected{delivery.republish(&*mounted)};
            // The ceiling is the operator's, so the error must be actionable:
            // it names the limit that was hit rather than failing the reload
            // generically.
            expect(not rejected.has_value());
            if (rejected) {
                return;
            }
            expect(delivery.last_error().find("byte limit") !=
                   std::string_view::npos);
            expect(not delivery.announcement().has_value());
            expect(delivery.hash().empty());
            expect(not file_exists(delivery.path()));
        };

    "withdraw removes the pack and announces the tear-down"_test = [] {
        const scratch_directory scratch{};
        const auto layers{directory_layer(scratch.path(), "layer")};
        const bool written{write_file(scratch.path(), root_table,
                                      table("refrain.a", "first"))};
        expect(written);
        auto mounted{view_of({layers})};
        expect(mounted.has_value());
        if (!mounted) {
            return;
        }
        resource_pack_delivery delivery{usable_settings(scratch)};
        const auto announced{delivery.republish(&*mounted)};
        expect(announced.has_value() && announced->has_value());
        if (!announced || !announced->has_value()) {
            return;
        }
        const fs::path archive{delivery.path()};
        const auto popped{delivery.withdraw()};
        expect(popped.has_value() && popped->has_value());
        if (!popped || !popped->has_value()) {
            return;
        }
        expect((*popped)->configuration.size() > 0U);
        expect((*popped)->play.size() > 0U);
        expect(delivery.pop_packets().has_value());
        expect(not delivery.announcement().has_value());
        expect(not delivery.report().has_value());
        expect(delivery.hash().empty());
        expect(delivery.changed());
        expect(not file_exists(archive));
        // Withdrawing twice stays safe, because a reload that lands on a
        // content-free state and an explicit shutdown both end here. The pop is
        // re-issued for a pack the client may still hold, but the transition is
        // already recorded so the caller does not repeat traffic.
        const auto again{delivery.withdraw()};
        expect(again.has_value() && again->has_value());
        expect(not delivery.changed());
        expect(not delivery.announcement().has_value());
    };

    "the built-in image alone is deliverable"_test = [] {
        const scratch_directory scratch{};
        std::vector<std::byte> kept{};
        const auto image{builtin_pack(
            {{std::string{bundle_table}, table("demo.hello", "bundled")}},
            kept)};
        expect(image != nullptr);
        if (image == nullptr) {
            return;
        }
        const auto settings{usable_settings(scratch)};
        resource_pack_delivery delivery{settings};
        expect(delivery.set_builtin_image(std::span<const std::byte>{kept})
                   .has_value());
        // A content reload with no mounted view still has to deliver the
        // baseline, or a server without datapacks loses its mod localisation.
        const auto announced{delivery.republish(nullptr)};
        expect(announced.has_value() && announced->has_value())
            << std::string{delivery.last_error()};
        if (!announced || !announced->has_value()) {
            return;
        }
        expect(delivery.hash().size() == 40U);
        expect(delivered_entry_count(delivery.path(), promoted_table) == 1U);
        // A repeated hand-off of the same buffer is ignored: the image is
        // immutable for the process, so it must not change the announcement.
        expect(delivery.set_builtin_image(std::span<const std::byte>{kept})
                   .has_value());
        const auto same{delivery.republish(nullptr)};
        expect(same.has_value() && same->has_value());
        expect(not delivery.changed());
        // An empty image clears the baseline instead of keeping a stale one, so
        // the archive is withdrawn rather than announced empty.
        expect(delivery.set_builtin_image({}).has_value());
        const auto withdrawn{delivery.republish(nullptr)};
        expect(withdrawn.has_value());
        if (withdrawn) {
            expect(not withdrawn->has_value());
        }
        expect(delivery.hash().empty());
        expect(delivery.changed());
    };

    "the built-in image is the lowest priority layer"_test = [] {
        const scratch_directory scratch{};
        std::vector<std::byte> kept{};
        const auto image{builtin_pack(
            {{std::string{root_table}, table("refrain.a", "image")}}, kept)};
        expect(image != nullptr);
        if (image == nullptr) {
            return;
        }
        const auto layers{directory_layer(scratch.path(), "layer")};
        const bool written{write_file(scratch.path(), root_table,
                                      table("refrain.a", "server"))};
        expect(written);
        auto mounted{view_of({layers})};
        expect(mounted.has_value());
        if (!mounted) {
            return;
        }
        const auto content{
            resource_pack_delivery::layers_for(&*mounted, image.get())};
        expect(content.options.layers.size() == 2U);
        if (content.options.layers.size() != 2U) {
            return;
        }
        // Layer order is priority order, so the image must come first and the
        // operator's tree last; reversing them would let a stale image win.
        expect(content.options.layers[0].source == image.get());
        expect(content.options.layers[1].source != image.get());
        expect(content.pool.size() >= 2U);
        // A null view must not be added to the layer set twice or out of order,
        // and an already-mounted image is not stacked beneath itself.
        const auto only_image{
            resource_pack_delivery::layers_for(nullptr, image.get())};
        expect(only_image.options.layers.size() == 1U);

        resource_pack_delivery delivery{usable_settings(scratch)};
        const auto announced{delivery.republish(&*mounted, image.get())};
        expect(announced.has_value() && announced->has_value());
        if (!announced) {
            return;
        }
        const auto text{delivered_text(delivery.path(), root_table)};
        expect(text.find("server") != std::string_view::npos);
        expect(text.find("image") == std::string_view::npos);
        expect(delivered_entry_count(delivery.path(), root_table) == 1U);
    };

    "a default description reaches the manifest"_test = [] {
        const scratch_directory scratch{};
        const auto layers{directory_layer(scratch.path(), "layer")};
        const bool written{write_file(scratch.path(), root_table,
                                      table("refrain.a", "first"))};
        expect(written);
        auto mounted{view_of({layers})};
        expect(mounted.has_value());
        if (!mounted) {
            return;
        }
        resource_pack_delivery delivery{usable_settings(scratch)};
        const auto announced{delivery.republish(&*mounted)};
        expect(announced.has_value() && announced->has_value());
        if (!announced) {
            return;
        }
        // A required pack is shown to the player before they accept it, so an
        // unset description must never reach the client as an empty line.
        const auto manifest{delivered_text(delivery.path(), "pack.mcmeta")};
        expect(manifest.find(default_resource_pack_description) !=
               std::string_view::npos);
        expect((*announced)->descriptor.required == false);
        expect(not(*announced)->descriptor.prompt.has_value());
    };

    "a required pack carries its prompt to the client"_test = [] {
        const scratch_directory scratch{};
        const auto layers{directory_layer(scratch.path(), "layer")};
        const bool written{write_file(scratch.path(), root_table,
                                      table("refrain.a", "first"))};
        expect(written);
        auto mounted{view_of({layers})};
        expect(mounted.has_value());
        if (!mounted) {
            return;
        }
        auto settings{usable_settings(scratch)};
        settings.required = true;
        settings.prompt = "Refrain needs its resources to show translated text";
        settings.description = "operator text";
        resource_pack_delivery delivery{settings};
        const auto announced{delivery.republish(&*mounted)};
        expect(announced.has_value() && announced->has_value());
        if (!announced || !announced->has_value()) {
            return;
        }
        expect((*announced)->descriptor.required == true);
        expect((*announced)->descriptor.prompt.has_value());
        // An explicit description replaces the default instead of appending to
        // it.
        const auto manifest{delivered_text(delivery.path(), "pack.mcmeta")};
        expect(manifest.find("operator text") != std::string_view::npos);
        expect(manifest.find(default_resource_pack_description) ==
               std::string_view::npos);
        // The packet must carry the same identity the descriptor advertises, so
        // a client that verifies the digest matches the bytes it downloaded.
        const std::span<const std::byte> push{(*announced)->push.play};
        const auto &advertised{(*announced)->descriptor.hash};
        const std::span<const std::byte> hash{std::as_bytes(
            std::span<const char>{advertised.data(), advertised.size()})};
        expect(std::search(push.begin(), push.end(), hash.begin(),
                           hash.end()) != push.end());
    };

    "the built-in image delivers the first-party message table"_test = [] {
        const scratch_directory scratch{};
        resource_pack_delivery delivery{usable_settings(scratch)};
        const std::span<const std::byte> image{refrain::builtin::image_data(),
                                               refrain::builtin::image_size()};
        const auto attached{delivery.set_builtin_image(image)};
        expect(attached.has_value());
        if (!attached) {
            return;
        }
        const auto announced{delivery.republish(nullptr)};
        expect(announced.has_value() && announced->has_value())
            << std::string{delivery.last_error()};
        if (!announced || !announced->has_value()) {
            return;
        }
        const fs::path archive{delivery.path()};
        expect(delivered_entry_count(archive, root_table) == 1U);
        const auto text{delivered_text(archive, root_table)};
        const auto parsed{
            refrain::data::parse_language_table(text, root_table, "builtin")};
        expect(parsed.has_value())
            << (parsed ? std::string{} : parsed.error().message);
        if (!parsed) {
            return;
        }
        std::size_t expected{};
        for (const auto &entry : refrain::net::all_messages) {
            if (!entry.key.starts_with("refrain.")) {
                continue;
            }
            ++expected;
            const auto *translated{parsed->find(entry.key)};
            expect(translated != nullptr) << entry.key;
            if (translated != nullptr) {
                expect(std::string_view{translated->text} == entry.fallback)
                    << entry.key;
            }
        }
        expect(expected == 42U);
        expect(parsed->size() == expected);
        for (const auto &entry : parsed->entries()) {
            expect(entry.key.starts_with("refrain.")) << entry.key;
        }
        // The vanilla namespace belongs to the client and must never ride in
        // a server resource pack.
        auto opened{open_zip_pack(archive.string(), "published")};
        expect(opened.has_value());
        if (opened) {
            for (const auto &file : (*opened)->entries()) {
                expect(!file.path.starts_with(
                    refrain::data::vanilla_language_prefix))
                    << file.path;
            }
        }
        expect(delivery.report().has_value());
        if (delivery.report()) {
            expect(delivery.report()->languages.size() == 1U);
            if (!delivery.report()->languages.empty()) {
                expect(delivery.report()->languages.front().namespace_part ==
                       "refrain");
                expect(delivery.report()->languages.front().locale == "en_us");
            }
        }
    };

    "a mounted mod bundle promotes its language table"_test = [] {
        const scratch_directory scratch{};
        const auto layer{directory_layer(scratch.path(), "mounted")};
        constexpr std::string_view bundle_table_path{
            "mods/refrain.demo/assets/demo/lang/en_us.json"};
        const bool written{
            write_file(scratch.path(), bundle_table_path,
                       table("refrain.demo.hello", "Hello from the mod"))};
        expect(written);
        auto mounted{view_of({layer})};
        expect(mounted.has_value());
        if (!mounted) {
            return;
        }
        const auto content{
            resource_pack_delivery::layers_for(&*mounted, nullptr)};
        expect(!content.options.layers.empty());
        resource_pack_delivery delivery{usable_settings(scratch)};
        const auto announced{delivery.republish(&*mounted)};
        expect(announced.has_value() && announced->has_value())
            << std::string{delivery.last_error()};
        if (!announced || !announced->has_value()) {
            return;
        }
        constexpr std::string_view promoted{"assets/demo/lang/en_us.json"};
        expect(delivered_entry_count(delivery.path(), promoted) == 1U);
        expect(delivered_entry_count(delivery.path(), bundle_table_path) == 0U);
        const auto text{delivered_text(delivery.path(), promoted)};
        expect(text.find("refrain.demo.hello") != std::string::npos);
        expect(text.find("Hello from the mod") != std::string::npos);
        expect(delivery.report().has_value());
        if (delivery.report()) {
            expect(delivery.report()->languages.size() == 1U);
            if (!delivery.report()->languages.empty()) {
                expect(delivery.report()->languages.front().namespace_part ==
                       "demo");
                expect(delivery.report()->languages.front().locale == "en_us");
            }
        }
    };

    "language table failures keep the announced pack"_test = [] {
        const scratch_directory scratch{};
        const auto good_layer{directory_layer(scratch.path() / "good", "good")};
        const bool good{write_file(scratch.path() / "good", root_table,
                                   table("refrain.a", "first"))};
        expect(good);
        auto good_view{view_of({good_layer})};
        expect(good_view.has_value());
        if (!good_view) {
            return;
        }
        resource_pack_delivery delivery{usable_settings(scratch)};
        const auto announced{delivery.republish(&*good_view)};
        expect(announced.has_value() && announced->has_value());
        if (!announced || !announced->has_value()) {
            return;
        }
        const std::string working_hash{delivery.hash()};
        const fs::path working_archive{delivery.path()};
        expect(file_exists(working_archive));

        struct bad_case {
            std::string_view directory;
            std::string_view path;
            std::string_view reported;
            std::string content;
            std::string_view reason;
        };
        const std::vector<bad_case> cases{
            {"malformed", "mods/demo/assets/demo/lang/en_us.json",
             "assets/demo/lang/en_us.json", R"({"refrain.a": )",
             "language table"},
            {"duplicate", "mods/demo/assets/demo/lang/en_us.json",
             "assets/demo/lang/en_us.json",
             R"({"refrain.a":"one","refrain.a":"two"})", "repeats"},
            {"locale", "mods/demo/assets/demo/lang/en-us.json",
             "assets/demo/lang/en-us.json", table("refrain.a", "wrong locale"),
             "locale"},
            {"oversized", "mods/demo/assets/demo/lang/en_us.json",
             "assets/demo/lang/en_us.json",
             table("refrain.a",
                   std::string(refrain::data::max_language_bytes + 1U, 'x')),
             "language limit"},
            {"vanilla", "mods/demo/assets/minecraft/lang/en_us.json",
             "assets/minecraft/lang/en_us.json",
             table("menu.singleplayer", "taken over"), "vanilla"},
        };
        for (const auto &bad : cases) {
            const auto root{scratch.path() / bad.directory};
            const auto layer{directory_layer(root, "bad")};
            const bool written{write_file(root, bad.path, bad.content)};
            expect(written) << bad.directory;
            auto view{view_of({layer})};
            expect(view.has_value()) << bad.directory;
            if (!view) {
                continue;
            }
            const auto rejected{delivery.republish(&*view)};
            expect(not rejected.has_value()) << bad.directory;
            if (!rejected) {
                const auto &message{delivery.last_error()};
                expect(message.find("bad") != std::string_view::npos)
                    << bad.directory << ": " << message;
                expect(message.find(bad.reported) != std::string_view::npos)
                    << bad.directory << ": " << message;
                expect(message.find(bad.reason) != std::string_view::npos)
                    << bad.directory << ": " << message;
                expect(message.find("resource pack: resource pack:") ==
                       std::string_view::npos)
                    << bad.directory << ": " << message;
            }
            expect(delivery.hash() == working_hash) << bad.directory;
            expect(delivery.announcement().has_value()) << bad.directory;
            expect(not delivery.changed()) << bad.directory;
            expect(file_exists(working_archive)) << bad.directory;
        }
        const auto reloaded{delivery.republish(&*good_view)};
        expect(reloaded.has_value() && reloaded->has_value());
        expect(delivery.hash() == working_hash);
    };
};
