// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Built-in plus mod resource-pack delivery policy.
//
// The unit answers three questions the data and net layers deliberately leave
// open: which content contributes to the delivered archive, where the archive
// goes and what it is called, and when the announcement changes. Composition
// and hashing are `data::compose_resource_pack`'s job; packet encoding and
// per-connection delivery are `net::resource_pack_publisher` and the network
// server's job.
//
// Layer order is content-view mount order (lowest priority first), and each
// pack's promoted subtrees are enumerated from its own sorted entry list, so
// the layer set is a function of content identity, never of file-system
// enumeration order. That is what makes the archive hash stable across rebuilds
// and therefore what keeps an unchanged reload from producing protocol traffic.

#include <refrain/data/builtin_image.hpp>
#include <refrain/data/content_view.hpp>
#include <refrain/data/path.hpp>
#include <refrain/data/vfs.hpp>
#include <refrain/net/resource_pack.hpp>
#include <refrain/net/wire.hpp>
#include <refrain/server/resource_pack_delivery.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <utility>

namespace refrain::server {

resource_pack_delivery::resource_pack_delivery() { configure({}); }

resource_pack_delivery::resource_pack_delivery(
    resource_pack_delivery_settings settings) {
    configure(std::move(settings));
}

resource_pack_delivery::~resource_pack_delivery() = default;

namespace {

constexpr std::string_view assets_prefix{"assets/"};
constexpr std::string_view mods_prefix{"mods/"};

/// Append `text` to the pool and return a view of it. The pool never
/// reallocates while a caller is still building views into it because it is
/// reserved for the whole layer set first.
[[nodiscard]] auto intern(std::vector<std::string> &pool, std::string text)
    -> std::string_view {
    pool.push_back(std::move(text));
    return pool.back();
}

/// Collect the distinct mod identifiers whose `mods/<id>/` directory carries an
/// `assets/` tree, in path order. A mod bundle nests every mod it ships under
/// its own directory, and a client reads language tables at
/// `assets/<namespace>/lang/<locale>.json`, so each such tree has to be
/// presented at archive root instead. The returned name is the bare identifier:
/// the caller prefixes it with `mods/` to form the layer prefix, which is the
/// directory a composer strips before it re-checks that the remainder is an
/// `assets/` tree.
[[nodiscard]] auto asset_bundles(const data::pack &source)
    -> std::vector<std::string> {
    std::vector<std::string> found{};
    for (const auto &file : source.entries()) {
        std::string_view path{file.path};
        if (!path.starts_with(mods_prefix)) {
            continue;
        }
        path.remove_prefix(mods_prefix.size());
        const auto separator{path.find('/')};
        if (separator == std::string_view::npos || separator == 0U) {
            continue;
        }
        const std::string_view identifier{path.substr(0, separator)};
        if (!data::is_safe_relative_path(identifier)) {
            // An un-promotable bundle directory is left alone: the root layer
            // excludes `mods/`, so the entries are counted as excluded and the
            // composition stays sound rather than failing on one bad name.
            continue;
        }
        const std::string_view remainder{path.substr(separator + 1U)};
        if (!remainder.starts_with(assets_prefix)) {
            continue;
        }
        // Entries arrive sorted, so equal identifiers are adjacent and only a
        // new one is recorded.
        if (found.empty() || found.back() != identifier) {
            found.emplace_back(identifier);
        }
    }
    return found;
}

/// True when one entry of `source` sits at `assets/...` above the bundle
/// directory, i.e. the pack contributes a tree at archive root.
[[nodiscard]] auto has_root_assets(const data::pack &source) -> bool {
    return std::any_of(source.entries().begin(), source.entries().end(),
                       [](const data::pack_file_info &file) {
                           return file.path.starts_with(assets_prefix);
                       });
}

[[nodiscard]] auto disabled_reason() -> std::string {
    return "resource pack: no delivery directory or base url is configured, so "
           "a published archive would have no address a client could fetch";
}

/// Read a non-negative count from configuration. A negative value is an
/// operator typo or an attempt to wrap a size_t; treating it as zero selects
/// the component's default instead of a huge budget or a rejected range.
[[nodiscard]] auto configured_count(const core::config::view &network,
                                    std::string_view key,
                                    std::int64_t fallback = 0) -> std::int64_t {
    const auto value{network.get_int64(key, fallback)};
    return value > 0 ? value : 0;
}

} // namespace

auto resource_pack_settings_from_config(const core::config::view &network)
    -> resource_pack_delivery_settings {
    resource_pack_delivery_settings settings{};
    settings.directory = std::filesystem::path{
        network.get_string("resource_pack_directory", {})};
    settings.base_url =
        network.get_string("resource_pack_base_url", settings.base_url);
    settings.server_host =
        network.get_string("resource_pack_host", settings.server_host);
    settings.required = network.get_bool("resource_pack_required", false);
    settings.prompt =
        network.get_string("resource_pack_prompt", settings.prompt);
    settings.description =
        network.get_string("resource_pack_description", settings.description);
    settings.pack_format = static_cast<int>(configured_count(
        network, "resource_pack_format", settings.pack_format));
    settings.min_format = static_cast<int>(configured_count(
        network, "resource_pack_min_format", settings.min_format));
    settings.max_format = static_cast<int>(configured_count(
        network, "resource_pack_max_format", settings.max_format));
    settings.max_archive_bytes = static_cast<std::size_t>(
        configured_count(network, "resource_pack_max_archive_bytes"));
    settings.max_content_bytes = static_cast<std::size_t>(
        configured_count(network, "resource_pack_max_content_bytes"));
    return settings;
}

void resource_pack_delivery::configure(
    resource_pack_delivery_settings settings) {
    settings_ = std::move(settings);
    rebuild_publisher();
}

void resource_pack_delivery::rebuild_publisher() {
    unavailable_.clear();
    error_.clear();
    const bool has_base{!settings_.base_url.empty() ||
                        !settings_.server_host.empty()};
    if (!has_base) {
        // A URL is mandatory because the protocol carries an address, not
        // bytes: without one every download would fail, which for a required
        // pack means nobody can join.
        publisher_.reset();
        unavailable_ = disabled_reason();
        return;
    }
    std::string base{settings_.base_url};
    if (base.empty()) {
        base = fmt::format("https://{}", settings_.server_host);
    }
    std::optional<net::text_component> prompt{};
    if (!settings_.prompt.empty()) {
        prompt = net::text_component::literal(settings_.prompt);
    }
    publisher_ = std::make_unique<net::resource_pack_publisher>(
        settings_.directory, std::move(base), settings_.required,
        std::move(prompt));
}

auto resource_pack_delivery::enabled() const noexcept -> bool {
    return publisher_ != nullptr;
}

auto resource_pack_delivery::unavailable_reason() const noexcept
    -> std::string_view {
    return unavailable_;
}

auto resource_pack_delivery::layers_for(const data::content_view *view,
                                        const data::pack *builtin_image)
    -> resource_pack_layers {
    std::vector<const data::pack *> sources{};
    sources.reserve((view != nullptr ? view->packs().pack_count() : 0U) + 1U);
    // The embedded built-in image is the lowest-priority source: a datapack or
    // a store composition mounted on top of it is the operator's deliberate
    // override, and the reference pack is only ever a baseline.
    if (builtin_image != nullptr) {
        sources.push_back(builtin_image);
    }
    if (view != nullptr) {
        for (const auto *source : view->packs().packs()) {
            if (source != nullptr && std::find(sources.begin(), sources.end(),
                                               source) == sources.end()) {
                sources.push_back(source);
            }
        }
    }

    struct contribution {
        bool root{false};
        std::vector<std::string> bundles{};
    };
    std::vector<contribution> contributions{};
    contributions.reserve(sources.size());
    std::size_t interned{};
    for (const auto *source : sources) {
        contribution built{};
        built.root = has_root_assets(*source);
        built.bundles = asset_bundles(*source);
        interned += built.bundles.size() + 1U;
        contributions.push_back(std::move(built));
    }

    resource_pack_layers out{};
    // Reserving the exact number of strings that will be interned is what makes
    // the views handed to the layer set safe: a `push_back` that reallocated
    // the pool would invalidate every label or prefix already taken from it.
    out.pool.reserve(interned);
    out.options.layers.reserve(interned);
    for (std::size_t index{}; index < sources.size(); ++index) {
        const auto *source = sources[index];
        const auto &built = contributions[index];
        std::string_view label{intern(out.pool, std::string{source->label()})};
        if (built.root) {
            // The root layer excludes the bundle tree so a promoted layer can
            // read it without overlap, and it excludes vanilla language tables
            // because shipping them would redistribute game assets and would
            // also shadow the client's own localisation of vanilla content.
            out.options.layers.push_back(data::resource_pack_layer{
                .source = source,
                .label = label,
                .prefix = {},
                .exclude_prefixes = {data::vanilla_language_prefix,
                                     mods_prefix},
            });
        }
        for (const auto &bundle : built.bundles) {
            out.options.layers.push_back(data::resource_pack_layer{
                .source = source,
                .label = label,
                // Concatenation, not `"{}/{}"`: `mods_prefix` already ends with
                // a separator, and a doubled one matches no entry, which would
                // silently drop every mod's client assets. The trailing
                // separator is part of the prefix because a composer strips it
                // before it re-checks that the remainder is an `assets/` tree.
                .prefix =
                    intern(out.pool, fmt::format("{}{}/", mods_prefix, bundle)),
                .exclude_prefixes = {},
            });
        }
    }
    return out;
}

auto resource_pack_delivery::set_builtin_image(std::span<const std::byte> bytes)
    -> status {
    if (bytes.empty()) {
        builtin_image_.reset();
        builtin_image_bytes_ = {};
        return {};
    }
    if (builtin_image_ && bytes.data() == builtin_image_bytes_.data() &&
        bytes.size() == builtin_image_bytes_.size()) {
        // Same host-owned buffer: the image is immutable for the process, so a
        // reload that repeats the same bytes needs no re-open.
        return {};
    }
    auto opened{data::open_builtin_image_pack(bytes, {})};
    if (!opened) {
        error_ = fmt::format(
            "resource pack: failed to open the built-in content image: {}",
            opened.error().message);
        return std::unexpected{std::move(opened.error())};
    }
    builtin_image_bytes_ = bytes;
    builtin_image_ = std::move(*opened);
    return {};
}

auto resource_pack_delivery::republish(const data::content_view *view,
                                       const data::pack *builtin_image)
    -> result<std::optional<net::resource_pack_announcement>> {
    if (!enabled()) {
        changed_ = false;
        return std::optional<net::resource_pack_announcement>{};
    }
    if (builtin_image != nullptr && builtin_image != builtin_image_.get()) {
        // An explicit argument overrides the host-loaded image, which is how a
        // test or an embedder supplies a pack without a mod host.
        builtin_image_.reset();
        builtin_image_bytes_ = {};
    }
    const data::pack *image{builtin_image != nullptr ? builtin_image
                                                     : builtin_image_.get()};
    auto layers{layers_for(view, image)};
    if (layers.options.layers.empty()) {
        // Nothing mounted contributes client assets. Withdrawing is correct
        // rather than announcing an empty archive, and it is not an error: a
        // server with only datapack content has no pack to deliver.
        changed_ = announcement_.has_value();
        announcement_.reset();
        report_.reset();
        pop_.reset();
        // The published hash goes with the publication: leaving it set would
        // make a later reload of the same content look unchanged even though
        // nothing is delivered, so the identical pack would never be announced
        // again.
        hash_.clear();
        error_.clear();
        if (auto withdrawn{publisher_->withdraw()}; !withdrawn) {
            error_ = withdrawn.error().message;
            return std::unexpected{std::move(withdrawn.error())};
        }
        return std::optional<net::resource_pack_announcement>{};
    }
    layers.options.description = settings_.description.empty()
                                     ? default_resource_pack_description
                                     : std::string_view{settings_.description};
    if (settings_.pack_format > 0) {
        layers.options.pack_format = settings_.pack_format;
    }
    layers.options.min_format = settings_.min_format;
    layers.options.max_format = settings_.max_format;
    if (settings_.max_archive_bytes != 0) {
        layers.options.max_archive_bytes = settings_.max_archive_bytes;
    }
    if (settings_.max_content_bytes != 0) {
        layers.options.max_content_bytes = settings_.max_content_bytes;
    }

    data::resource_pack_report report{};
    auto composed{data::compose_resource_pack(layers.options, report)};
    if (!composed) {
        // Keep the previous pack delivered: a content mistake in one layer must
        // not tear down working localisation for every client. `changed_` is
        // cleared because it describes the outcome of *this* call; leaving the
        // previous call's value would make a host re-send a push for a pack it
        // already sent.
        changed_ = false;
        error_ = composed.error().message;
        return std::unexpected{std::move(composed.error())};
    }

    const std::string previous{hash_};
    auto published{publisher_->publish(*composed)};
    if (!published) {
        changed_ = false;
        error_ = published.error().message;
        return std::unexpected{std::move(published.error())};
    }
    report_ = std::move(report);
    hash_ = published->hash;
    changed_ = previous != hash_;
    error_.clear();
    if (published->replaced) {
        pop_ = std::move(published->replaced);
    } else {
        pop_.reset();
    }
    if (!published->announcement) {
        announcement_.reset();
        return std::optional<net::resource_pack_announcement>{};
    }
    announcement_ = std::move(*published->announcement);
    // A copy, not `std::move(announcement_)`: the retained announcement is what
    // the runtime delivers to each connection, so hollowing it out to return
    // the value would send empty packets.
    return announcement_;
}

auto resource_pack_delivery::withdraw()
    -> result<std::optional<net::resource_pack_pop_packets>> {
    if (!publisher_) {
        changed_ = false;
        return std::optional<net::resource_pack_pop_packets>{};
    }
    const bool had{announcement_.has_value()};
    auto popped{publisher_->withdraw()};
    if (!popped) {
        error_ = popped.error().message;
        return std::unexpected{std::move(popped.error())};
    }
    announcement_.reset();
    report_.reset();
    hash_.clear();
    pop_ = std::move(*popped);
    changed_ = had;
    error_.clear();
    return pop_;
}

auto resource_pack_delivery::announcement() const noexcept
    -> const std::optional<net::resource_pack_announcement> & {
    return announcement_;
}

auto resource_pack_delivery::pop_packets() const noexcept
    -> const std::optional<net::resource_pack_pop_packets> & {
    return pop_;
}

auto resource_pack_delivery::report() const noexcept
    -> const std::optional<data::resource_pack_report> & {
    return report_;
}

auto resource_pack_delivery::last_error() const noexcept -> std::string_view {
    return error_;
}

auto resource_pack_delivery::changed() const noexcept -> bool {
    return changed_;
}

auto resource_pack_delivery::hash() const noexcept -> std::string_view {
    return hash_;
}

auto resource_pack_delivery::path() const -> std::filesystem::path {
    return publisher_ ? publisher_->path() : std::filesystem::path{};
}

} // namespace refrain::server
