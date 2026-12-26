// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <montage/submod.hpp>
#include <refrain/core/config.hpp>
#include <refrain/core/error.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace refrain::mod {

/// Ordered configuration layers over the gamepack composition. Later layers
/// replace a submod's configuration table or enable state as one unit; values
/// are never deep-merged across layers.
enum class config_layer_kind : std::uint8_t {
    distribution = 0,
    server = 1,
    world = 2,
    user = 3,
};

[[nodiscard]] auto to_string(config_layer_kind kind) noexcept
    -> std::string_view;
[[nodiscard]] auto parse_config_layer_kind(std::string_view text)
    -> result<config_layer_kind>;

/// One parsed layer document. The TOML shape is:
///
///   [submods."<submod-id>"]
///   enabled = true|false
///   [submods."<submod-id>".config]
///   ...
struct config_layer {
    config_layer_kind kind{config_layer_kind::distribution};
    core::config::document document;
};

[[nodiscard]] auto parse_config_layer(config_layer_kind kind,
                                      std::string_view text,
                                      std::string_view origin = "<memory>")
    -> result<config_layer>;
[[nodiscard]] auto load_config_layer_file(config_layer_kind kind,
                                          std::string_view path)
    -> result<config_layer>;

/// Effective state of one submod after all layers are applied. `config_text`
/// is the canonical TOML dump of the winning configuration table.
struct submod_config_state {
    std::string id{};
    bool enabled{true};
    bool has_config{false};
    std::string config_text{};
};

/// Validated, effective view of the ordered configuration layers. Building an
/// overlay validates every layer as a whole against the generated schema of
/// each targeted submod before any state is applied. A field error names the
/// layer and the full field path, and leaves the effective state untouched.
class config_overlay {
  public:
    config_overlay() = default;

    /// Build the effective state for `submods` from `layers`. Layers are
    /// ordered `distribution < server < world < user`; a duplicate kind is
    /// rejected. Every config table is validated against the generated
    /// schema named by `submod_descriptor::config_schema`: a generated C++
    /// type id, a schema resource path declaring exactly one type, or
    /// `path#<type-id>` selecting one declaration of a multi-type schema file.
    /// Generated fields are required unless their type is `optional<...>` or
    /// a field type the validator cannot represent.
    [[nodiscard]] static auto
    build(std::span<const config_layer> layers,
          std::span<const montage::submod_descriptor> submods)
        -> result<config_overlay>;

    [[nodiscard]] static auto empty() -> config_overlay { return {}; }

    [[nodiscard]] auto enabled(std::string_view submod_id,
                               bool fallback = true) const noexcept -> bool;
    [[nodiscard]] auto config(std::string_view submod_id) const noexcept
        -> std::optional<std::string_view>;

    /// Effective state of every known submod, sorted by submod id.
    [[nodiscard]] auto states() const noexcept
        -> std::span<const submod_config_state> {
        return states_;
    }

    /// Fixed precedence order of the layers, for diagnostics and audit.
    [[nodiscard]] auto layer_order_text() const -> std::string;

    /// Canonical text of the effective composition contribution: the layer
    /// precedence order plus every submod whose effective state differs from
    /// the default (disabled or carrying a non-empty configuration). Shadowed
    /// layers, no-op layers and comments never appear, so this text changes
    /// only when the effective composition changes. Configuration of a
    /// disabled submod is not applied and therefore does not appear.
    [[nodiscard]] auto canonical_text() const -> std::string;

    /// Lowercase BLAKE3 hex digest of `canonical_text()`, empty when the
    /// overlay has no effective deviation. This is the identity that enters
    /// the composition digest and the world lock.
    [[nodiscard]] auto digest() const -> std::string;

  private:
    std::vector<submod_config_state> states_{};
};

/// Fail-closed comparison used by world-lock/handshake style checks: two
/// composition digests must match exactly, otherwise `version_mismatch` is
/// returned with both values.
[[nodiscard]] auto verify_composition_digest(std::string_view expected,
                                             std::string_view actual) -> status;

/// Validate one configuration schema reference: a generated C++ type id, a
/// schema resource path declaring exactly one generated type, or
/// `schema/path#<generated type id>` selecting one declaration of a
/// multi-type schema file.
[[nodiscard]] auto validate_config_schema_reference(std::string_view reference)
    -> status;

/// Host config namespace of one external mod submod:
/// `mod/<mod_id>/submod/<local>`, keeping the file-backed `mod/<mod_id>`
/// namespace untouched.
[[nodiscard]] auto external_submod_config_namespace(std::string_view mod_id,
                                                    std::string_view submod_id)
    -> result<std::string>;

/// Publish the effective overlay configuration of one external manifest
/// submod into its config namespace. A disabled submod or an absent/empty
/// configuration publishes nothing and returns an empty namespace. Fails
/// closed with `unsupported` when a non-empty configuration has no config
/// store.
[[nodiscard]] auto publish_external_submod_config(
    core::config::store *store, std::string_view mod_id,
    const montage::submod_descriptor &submod, const config_overlay &overlay)
    -> result<std::string>;

} // namespace refrain::mod
