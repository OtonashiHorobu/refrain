// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/kernel/activation.hpp>
#include <refrain/kernel/scope.hpp>
#include <refrain/mod/host.hpp>

#include <span>
#include <string_view>

namespace refrain::app {

/// Composition-root adapter that mounts built-in subsystems and external mod
/// activations on one kernel scope. The kernel layer stays independent of game
/// types; this adapter translates `mod::loaded_mod` records into submod
/// descriptors.
class composition_scope {
  public:
    explicit composition_scope(
        const kernel::service_registry &registry,
        kernel::affinity aff = kernel::affinity::current());

    composition_scope(const composition_scope &) = delete;
    auto operator=(const composition_scope &) -> composition_scope & = delete;
    composition_scope(composition_scope &&) = delete;
    auto operator=(composition_scope &&) -> composition_scope & = delete;

    /// Mount a built-in subsystem as one activation. Its apply callback owns
    /// the reversible registrations it creates on the scope.
    [[nodiscard]] auto mount_builtin(std::string_view id,
                                     std::string_view mod_id,
                                     kernel::submod_descriptor::apply_fn apply)
        -> status;

    /// Mount every external loaded mod as one default submod activation with
    /// the mod's own id as the submod id. No package, signature or version
    /// identity is attached to the submod.
    [[nodiscard]] auto
    mount_external_mods(std::span<const mod::loaded_mod> mods) -> status;

    /// Mount parsed submod descriptors directly (for example those read from
    /// an external mod's `[submods]` manifest table).
    [[nodiscard]] auto
    mount_submods(std::span<const kernel::submod_descriptor> descriptors)
        -> status;

    [[nodiscard]] auto activate() -> status;
    [[nodiscard]] auto commit_epoch(std::uint64_t epoch)
        -> kernel::epoch_report;
    [[nodiscard]] auto retry_quarantined() -> status;
    [[nodiscard]] auto snapshot() const -> std::string;

    [[nodiscard]] auto root() noexcept -> kernel::scope & { return root_; }
    [[nodiscard]] auto activations() noexcept -> kernel::activation_manager & {
        return activations_;
    }

  private:
    kernel::scope root_;
    kernel::activation_manager activations_;
};

} // namespace refrain::app
