// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <montage/activation.hpp>
#include <montage/scope.hpp>
#include <refrain/core/config.hpp>
#include <refrain/mod/config_overlay.hpp>
#include <refrain/mod/host.hpp>

#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace refrain::app {

/// One child composition (world or session) with its own activation manager,
/// bindings and epoch commits. The scope is a direct child of the server scope
/// and owns the threading contract of `montage::scope`: activation and commit
/// run on the scope's affinity thread, so a per-world tick thread can own its
/// composition without changing the composition runtime's threading model.
class scoped_composition {
  public:
    scoped_composition(const scoped_composition &) = delete;
    auto operator=(const scoped_composition &) -> scoped_composition & = delete;
    scoped_composition(scoped_composition &&) = delete;
    auto operator=(scoped_composition &&) -> scoped_composition & = delete;
    ~scoped_composition();

    [[nodiscard]] auto domain() const noexcept -> montage::scope_domain;
    [[nodiscard]] auto scope() noexcept -> montage::scope & { return *scope_; }
    [[nodiscard]] auto root() noexcept -> montage::scope & { return *scope_; }
    [[nodiscard]] auto activations() noexcept -> montage::activation_manager & {
        return activations_;
    }

    /// Apply an effective configuration overlay to submods mounted here.
    /// Mount it before calling `mount_submod`.
    void set_config_overlay(const mod::config_overlay &overlay) {
        overlay_ = overlay;
    }

    /// Mount one submod, skipping it when the effective overlay disables it
    /// and passing the effective overlay configuration to `apply`.
    [[nodiscard]] auto mount_submod(montage::submod_descriptor descriptor,
                                    std::string_view config = {}) -> status;
    [[nodiscard]] auto activate() -> status;
    [[nodiscard]] auto activate_pending() -> status;
    [[nodiscard]] auto commit_epoch(std::uint64_t epoch)
        -> montage::epoch_report;
    [[nodiscard]] auto retry_quarantined() -> status;
    [[nodiscard]] auto snapshot() const -> std::string;

    /// Stop every activation and unwind every effect on the scope's affinity
    /// thread. Off-owner calls fail with `permission_denied` without clearing
    /// the pending effects, so the owner thread can still dispose them.
    [[nodiscard]] auto teardown() -> status;

  private:
    friend class composition_scope;
    explicit scoped_composition(std::shared_ptr<montage::scope> scope);
    [[nodiscard]] auto teardown_once(bool require_affinity) -> status;
    [[nodiscard]] auto teardown_for_destruction() -> status;

    std::shared_ptr<montage::scope> scope_;
    montage::activation_manager activations_;
    std::optional<mod::config_overlay> overlay_{};
    /// Serializes teardown without holding the mutex across disposers: a
    /// disposer may re-enter teardown on the same thread.
    mutable std::mutex lifecycle_mutex_{};
    std::condition_variable teardown_cv_{};
    bool teardown_active_{false};
    bool teardown_done_{false};
    std::thread::id teardown_thread_{};
};

/// Composition-root adapter that mounts built-in subsystems and external mod
/// activations on one kernel scope. The kernel layer stays independent of game
/// types; this adapter translates `mod::loaded_mod` records into submod
/// descriptors.
class composition_scope {
  public:
    explicit composition_scope(
        const refrain::kernel::service_registry &registry,
        montage::affinity aff = montage::affinity::current(),
        const montage::contract_catalog *contracts = nullptr,
        refrain::core::config::store *config_store = nullptr);

    composition_scope(const composition_scope &) = delete;
    auto operator=(const composition_scope &) -> composition_scope & = delete;
    composition_scope(composition_scope &&) = delete;
    auto operator=(composition_scope &&) -> composition_scope & = delete;
    /// Destroys remaining world and session scopes and unwinds their effects
    /// on the destructor thread. A disposer of a worker-affine scope therefore
    /// runs on this thread, not its affinity thread: stop worker threads before
    /// destroying the composition scope, or call destroy_world()/
    /// destroy_session() on each scope's affinity thread first.
    ~composition_scope();

    /// Mount a built-in subsystem as one activation. Its apply callback owns
    /// the reversible registrations it creates on the scope.
    [[nodiscard]] auto mount_builtin(std::string_view id,
                                     std::string_view mod_id,
                                     montage::submod_descriptor::apply_fn apply)
        -> status;

    /// Mount a built-in subsystem from a full descriptor when it declares
    /// required or provided services in addition to its apply callback.
    [[nodiscard]] auto mount_builtin(montage::submod_descriptor descriptor)
        -> status;

    /// Mount every external loaded mod. A mod with manifest submods mounts
    /// those submods; otherwise it mounts one default activation under its own
    /// id. Overlay configuration for a manifest submod is applied to the host
    /// config store namespace `mod/<mod_id>/submod/<local>` when a store is
    /// attached; an overlay config with no store fails closed.
    [[nodiscard]] auto
    mount_external_mods(std::span<const mod::loaded_mod> mods) -> status;

    /// Mount parsed submod descriptors directly (for example those read from
    /// an external mod's `[submods]` manifest table).
    [[nodiscard]] auto
    mount_submods(std::span<const montage::submod_descriptor> descriptors)
        -> status;

    /// Derive a world scope (a direct child of the server scope) with its own
    /// activation manager. The optional affinity override may select another
    /// thread in the same determinism domain, so a world tick thread can own
    /// the scope; the composition runtime threading model is unchanged.
    [[nodiscard]] auto world_scope(
        std::string_view name,
        std::optional<montage::affinity> override_affinity = std::nullopt)
        -> result<std::shared_ptr<scoped_composition>>;
    [[nodiscard]] auto session_scope(
        std::string_view name,
        std::optional<montage::affinity> override_affinity = std::nullopt)
        -> result<std::shared_ptr<scoped_composition>>;
    [[nodiscard]] auto find_world(std::string_view name) const
        -> std::shared_ptr<scoped_composition>;
    [[nodiscard]] auto find_session(std::string_view name) const
        -> std::shared_ptr<scoped_composition>;

    /// Tear down and remove a world or session scope. Must run on that
    /// scope's affinity thread; off-owner calls return `permission_denied`
    /// and leave the scope mounted.
    [[nodiscard]] auto destroy_world(std::string_view name) -> status;
    [[nodiscard]] auto destroy_session(std::string_view name) -> status;

    /// Install the effective configuration overlay used by subsequent mounts.
    /// It participates in `mod::host::composition_digest()` when installed on
    /// the host as well.
    void set_config_overlay(const mod::config_overlay &overlay) {
        overlay_ = overlay;
    }
    [[nodiscard]] auto config_overlay() const noexcept
        -> const mod::config_overlay * {
        return overlay_.has_value() ? &*overlay_ : nullptr;
    }

    [[nodiscard]] auto activate() -> status;
    [[nodiscard]] auto commit_epoch(std::uint64_t epoch)
        -> montage::epoch_report;
    [[nodiscard]] auto retry_quarantined() -> status;
    [[nodiscard]] auto snapshot() const -> std::string;

    [[nodiscard]] auto root() noexcept -> montage::scope & { return root_; }
    [[nodiscard]] auto activations() noexcept -> montage::activation_manager & {
        return activations_;
    }

  private:
    [[nodiscard]] auto mount_one(const montage::submod_descriptor &descriptor)
        -> status;
    [[nodiscard]] static auto generated_contract_catalog()
        -> montage::contract_catalog;

    /// Shared with the root scope and its children so retained child handles
    /// keep the contract catalog alive after this composition is destroyed.
    std::shared_ptr<const montage::contract_catalog> contracts_;
    montage::scope root_;
    montage::activation_manager activations_;
    std::optional<mod::config_overlay> overlay_{};
    refrain::core::config::store *config_store_{nullptr};
    /// Guards `worlds_` and `sessions_`: the root thread creates and looks up
    /// scopes while an owner thread may destroy its own scope.
    mutable std::mutex scopes_mutex_{};
    std::vector<std::shared_ptr<scoped_composition>> worlds_{};
    std::vector<std::shared_ptr<scoped_composition>> sessions_{};
};

} // namespace refrain::app
