// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <montage/scope.hpp>
#include <refrain/contracts/abi.hpp>
#include <refrain/core/error.hpp>

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace montage {

/// One required service key of a submod descriptor. The version range is a
/// SemVer 2.0.0 range evaluated against the active provider's version; `mode`
/// is the contract composition mode. Empty `instance` addresses the reserved
/// default instance.
struct service_requirement {
    std::string service{};
    std::string version_range{};
    refrain::contracts::composition_kind mode{
        refrain::contracts::composition_kind::exclusive};
    std::string instance{};
    bool optional{false};

    [[nodiscard]] auto key() const -> std::string;
};

/// One activation unit declared by a mod manifest.
///
/// A submod is a lifecycle unit inside a mod, not a package, signature or
/// version identity: `id` is `<mod_id>[:<local-name>]`, while `mod_id` records
/// the owning package solely for diagnostics. A mod that declares no submods
/// gets one default submod whose id equals the mod id.
struct submod_descriptor {
    std::string id{};
    std::string mod_id{};
    std::vector<service_requirement> required{};
    std::vector<std::string> provides{};
    /// Optional generated config schema pointer: a generated C++ type id, an
    /// RSC/RIDL resource path that declares exactly one generated type, or
    /// `path#<type-id>` selecting one declaration of a multi-type schema file.
    std::string config_schema{};
    /// Declaration index in the manifest; fixed tie-break with `id` for
    /// deterministic topological ordering.
    std::size_t declaration_index{0};
    /// Synchronous apply registered by the mod or built-in subsystem.
    using apply_fn =
        std::function<auto(scope &, std::string_view config)->refrain::status>;
    apply_fn apply{};
};

/// Default activation descriptor for a mod: one submod with the mod's own id
/// and no submod-level version or package identity.
[[nodiscard]] auto
default_submod_descriptor(std::string_view mod_id,
                          submod_descriptor::apply_fn apply = {})
    -> submod_descriptor;

/// Validate a descriptor: non-empty id/mod_id, well-formed service keys,
/// parseable SemVer ranges, no duplicate required `(service, instance)` and no
/// duplicate provided service keys.
[[nodiscard]] auto
validate_submod_descriptor(const submod_descriptor &descriptor)
    -> refrain::status;

/// Parse a service requirement of the form
/// `<service>[@<semver-range>][#<instance>][|<composition-mode>]`, where the
/// mode is one of `exclusive`, `instanced`, `chain`, `registry` or `sealed`.
[[nodiscard]] auto parse_service_requirement(std::string_view text)
    -> refrain::result<service_requirement>;

} // namespace montage
