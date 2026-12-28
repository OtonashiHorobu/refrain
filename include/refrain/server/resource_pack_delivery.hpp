// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/config.hpp>
#include <refrain/data/resource_pack.hpp>
#include <refrain/net/resource_pack.hpp>

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace refrain::data {
class content_view;
class pack;
} // namespace refrain::data

namespace refrain::server {

// Built-in plus mod resource-pack delivery.
//
// The delivery unit turns the live content layers into one Minecraft-compatible
// archive and announces it through `resource_pack_push`. Composition, hashing
// and publication are the data and net layers' jobs; this unit owns the policy:
// which content contributes, how a mod bundle's nested trees are promoted, what
// the operator configures, and when the announcement is refreshed.
//
// The archive is written to an operator-named directory and announced by URL,
// so the server never becomes a file server. That directory has to be reachable
// at the configured base URL (or at the derived `https://<host>/...` address),
// which is the same arrangement the reference server uses when it is told to
// host a pack itself: the bytes are served over HTTP while the protocol carries
// only the address and digest.

/// Operator settings that govern one delivery instance.
struct resource_pack_delivery_settings {
    /// Directory the archive is written to, under its content-hash name. Empty
    /// means nothing is published to disk and only the announcement is derived,
    /// for a host that places the archive itself.
    std::filesystem::path directory{};
    /// Base URL the directory is reachable at, scheme included (for example
    /// `https://cdn.example.com/packs`). Empty derives
    /// `https://<server_host>/<hash>.zip` from the listening host.
    std::string base_url{};
    /// Host name used only to derive a URL when `base_url` is empty, typically
    /// the address clients connect to.
    std::string server_host{};
    /// Whether a client must load the pack to join. A declined required pack
    /// ends the session; an optional pack can be skipped.
    bool required{false};
    /// Text shown with the download request. Empty omits the prompt.
    std::string prompt{};
    /// Pack description written into `pack.mcmeta` and shown in the client's
    /// pack list. Empty uses the built-in default.
    std::string description{};
    /// Pack protocol format reported to the client. Zero uses the format this
    /// build's data version implies.
    int pack_format{0};
    /// Lower and upper bound of the format range the pack declares usable. Both
    /// must be non-zero and ordered for the range to be emitted at all, since a
    /// client that cannot match the declared range refuses the pack.
    int min_format{0};
    int max_format{0};
    /// Hard ceilings on one composition, so a hostile or mistaken content layer
    /// cannot make the server build an archive nobody can download. Zero
    /// applies the data layer's own defaults.
    std::size_t max_archive_bytes{0};
    std::size_t max_content_bytes{0};
};

/// Reads delivery settings from a configuration view.
///
/// Keys live in the `network` module: `resource_pack_directory`,
/// `resource_pack_base_url`, `resource_pack_host`, `resource_pack_required`,
/// `resource_pack_prompt`, `resource_pack_description`, `resource_pack_format`,
/// `resource_pack_min_format`, `resource_pack_max_format`,
/// `resource_pack_max_archive_bytes` and `resource_pack_max_content_bytes`. An
/// unset directory and unset base URL together disable delivery, because a pack
/// no client can fetch is worse than no pack.
[[nodiscard]] auto
resource_pack_settings_from_config(const core::config::view &network)
    -> resource_pack_delivery_settings;

/// Text shown in the client's pack list when the operator configured none.
inline constexpr std::string_view default_resource_pack_description{
    "Refrain server resources"};

/// One composed layer set: the options handed to composition plus the storage
/// its `string_view` fields point into.
///
/// `data::resource_pack_layer` names its prefix and label by view, so the
/// strings must outlive the options; keeping them here means a caller cannot
/// announce a pack whose layer names have already gone away. The pool is filled
/// before any view is taken into it and never grows afterwards, so moving the
/// struct (which transfers the pool's storage) keeps every view valid.
struct resource_pack_layers {
    std::vector<std::string> pool{};
    data::resource_pack_options options{};
};

/// Composes, publishes and announces the built-in plus mod resource pack.
///
/// One instance is the whole delivery state for a server run: it remembers the
/// archive it wrote and the identifier it announced, so a refresh that produced
/// identical bytes changes nothing on the wire. A failure leaves the previous
/// publication in place rather than silently withdrawing a working pack.
class [[gnu::visibility("default")]] resource_pack_delivery final {
  public:
    /// Delivery for the default settings: disabled, with the reason recorded.
    resource_pack_delivery();
    /// Construct with settings, equivalent to default construction followed by
    /// `configure()`.
    explicit resource_pack_delivery(resource_pack_delivery_settings settings);
    resource_pack_delivery(const resource_pack_delivery &) = delete;
    auto operator=(const resource_pack_delivery &)
        -> resource_pack_delivery & = delete;
    resource_pack_delivery(resource_pack_delivery &&) noexcept = default;
    auto operator=(resource_pack_delivery &&) noexcept
        -> resource_pack_delivery & = default;
    /// Out-of-line because the built-in content image is held through the
    /// incomplete `data::pack` type.
    ~resource_pack_delivery();

    /// Configure the instance. A settings change does not itself republish;
    /// call `republish()` to apply new settings to the current content.
    void configure(resource_pack_delivery_settings settings);

    /// True when a composed archive can both be written and be reached at a
    /// URL. Delivery that is not enabled is reported as an unavailable state
    /// with a reason, because announcing a pack no client can download fails
    /// every join when the pack is required.
    [[nodiscard]] auto enabled() const noexcept -> bool;
    /// Why delivery is not enabled, empty when it is.
    [[nodiscard]] auto unavailable_reason() const noexcept -> std::string_view;

    /// Build the layers that represent `view`'s resource contribution and hand
    /// them to a composition. A null view contributes only `builtin_image`,
    /// which is how a server started without any external content layer still
    /// delivers the built-in pack.
    ///
    /// Every content pack contributes its own `assets/**` tree at archive root,
    /// and each mod bundle subtree `mods/<id>/assets/**` is promoted to the
    /// same root form, because a bundle nests every mod it carries and the
    /// client reads language tables at `assets/<namespace>/lang/<locale>.json`.
    /// Layer order is content-view mount order, lowest priority first, which is
    /// already a sorted, content-derived order rather than an enumeration
    /// accident. Vanilla language tables, `data/**` trees and per-layer
    /// `pack.mcmeta` files are excluded: vanilla language is the client's own
    /// asset, datapack content is not read from a resource pack, and the
    /// composed archive owns its single manifest.
    ///
    /// The returned layers borrow the view's packs, so they must be consumed
    /// before the content view they were built from is replaced.
    [[nodiscard]] static auto layers_for(const data::content_view *view,
                                         const data::pack *builtin_image)
        -> resource_pack_layers;

    /// Hand the built-in content image to the delivery unit.
    ///
    /// The image is a `mods/<id>/assets/**` bundle rather than a mounted
    /// content layer, so it cannot be discovered from the content view and the
    /// host that owns it supplies the bytes. The memory is not copied and must
    /// outlive the last announcement derived from it; an empty span clears the
    /// image, and a repeated span of the same buffer is ignored because the
    /// image is immutable for the process.
    [[nodiscard]] auto set_builtin_image(std::span<const std::byte> bytes)
        -> status;

    /// Compose and publish the content reachable from `view` and the built-in
    /// image, making the result the current announcement.
    ///
    /// `builtin_image` overrides the image given to `set_builtin_image` for
    /// this call only, which is how a host that owns its own image supplies one
    /// without a second storage path here; a null argument uses the stored
    /// image.
    ///
    /// An empty value means nothing is delivered: either the composition found
    /// no deliverable asset (in which case the previous pack is withdrawn and
    /// `changed()` reports the transition) or delivery is disabled. A failed
    /// composition, write or encoding returns the error and keeps the previous
    /// publication, because a content mistake must not tear down a working
    /// pack. Bytes identical to the last publication produce the same
    /// announcement and leave `changed()` false, so an identical rebuild emits
    /// no traffic.
    [[nodiscard]] auto republish(const data::content_view *view,
                                 const data::pack *builtin_image = nullptr)
        -> result<std::optional<net::resource_pack_announcement>>;

    /// Withdraw the published archive and encode the removal. Safe when nothing
    /// is published. Returns the pop packets so the caller can send them before
    /// the delivery object goes away.
    [[nodiscard]] auto withdraw()
        -> result<std::optional<net::resource_pack_pop_packets>>;

    /// The announcement currently delivered, empty when none is.
    [[nodiscard]] auto announcement() const noexcept
        -> const std::optional<net::resource_pack_announcement> &;
    /// The withdrawal that removes the currently announced pack, when one
    /// exists.
    [[nodiscard]] auto pop_packets() const noexcept
        -> const std::optional<net::resource_pack_pop_packets> &;
    /// Composition report of the last successful build, for logging and for the
    /// operator to see which locales merged and what was excluded.
    [[nodiscard]] auto report() const noexcept
        -> const std::optional<data::resource_pack_report> &;
    /// Most recent delivery failure, empty when the last operation succeeded.
    /// The message names the layer and path that caused it.
    [[nodiscard]] auto last_error() const noexcept -> std::string_view;
    /// Whether the last `republish()` or `withdraw()` changed what a client has
    /// to be told. A host calls the network server's pack setter only when this
    /// is true, which is what keeps an unchanged rebuild free of protocol
    /// traffic.
    [[nodiscard]] auto changed() const noexcept -> bool;
    /// Content hash currently published, empty when nothing is.
    [[nodiscard]] auto hash() const noexcept -> std::string_view;
    /// Path of the archive file currently published, empty when none.
    [[nodiscard]] auto path() const -> std::filesystem::path;

  private:
    resource_pack_delivery_settings settings_{};
    std::unique_ptr<net::resource_pack_publisher> publisher_{};
    std::unique_ptr<data::pack> builtin_image_{};
    std::span<const std::byte> builtin_image_bytes_{};
    std::optional<net::resource_pack_announcement> announcement_{};
    std::optional<net::resource_pack_pop_packets> pop_{};
    std::optional<data::resource_pack_report> report_{};
    std::string error_{};
    std::string unavailable_{};
    std::string hash_{};
    bool changed_{false};

    void rebuild_publisher();
};

/// Names of the configuration keys this unit reads, exported so the default
/// configuration writer and the documentation cannot drift from the reader.
inline constexpr std::string_view resource_pack_config_keys[]{
    "resource_pack_directory",
    "resource_pack_base_url",
    "resource_pack_host",
    "resource_pack_required",
    "resource_pack_prompt",
    "resource_pack_description",
    "resource_pack_format",
    "resource_pack_min_format",
    "resource_pack_max_format",
    "resource_pack_max_archive_bytes",
    "resource_pack_max_content_bytes",
};

} // namespace refrain::server
