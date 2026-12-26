// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <montage/scope.hpp>
#include <montage/submod.hpp>
#include <refrain/core/error.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace refrain::app {
class scoped_composition;
} // namespace refrain::app

namespace montage {

/// Lifecycle state of one activation. Pending waits for required services;
/// rebuilding and stopping are transient states during an epoch commit;
/// stopped and quarantined are terminal until an explicit retry or re-apply.
enum class activation_state : std::uint8_t {
    pending,
    active,
    rebuilding,
    stopping,
    stopped,
    quarantined,
};

[[nodiscard]] auto to_string(activation_state state) noexcept
    -> std::string_view;

struct activation_event {
    std::string submod_id{};
    activation_state state{activation_state::pending};
    std::string detail{};
};

/// One committed epoch's rebuild trace, in deterministic order.
struct epoch_report {
    std::uint64_t epoch{0};
    std::vector<std::string> stopped{};
    std::vector<std::string> reapplied{};
    std::vector<std::string> quarantined{};
    std::vector<refrain::error> errors{};
    /// True only when every affected activation applied and a new generation
    /// was published. A failed apply leaves the previous generation intact.
    bool published{false};
};

/// Runtime instance of one submod descriptor inside a scope.
///
/// Resolved requirements are cached at activation time in `bindings_`; an
/// `apply(scope, config)` implementation reads them with `scope::binding(i)`
/// rather than looking up service keys on a hot path.
class activation {
  public:
    activation(submod_descriptor descriptor, scope &owner,
               std::size_t declaration_index);
    activation(const activation &) = delete;
    auto operator=(const activation &) -> activation & = delete;
    activation(activation &&) = delete;
    auto operator=(activation &&) -> activation & = delete;

    [[nodiscard]] auto id() const noexcept -> std::string_view {
        return descriptor_.id;
    }
    [[nodiscard]] auto mod_id() const noexcept -> std::string_view {
        return descriptor_.mod_id;
    }
    [[nodiscard]] auto declaration_index() const noexcept -> std::size_t {
        return declaration_index_;
    }
    [[nodiscard]] auto descriptor() const noexcept
        -> const submod_descriptor & {
        return descriptor_;
    }
    [[nodiscard]] auto state() const noexcept -> activation_state {
        return state_;
    }
    [[nodiscard]] auto generation() const noexcept -> std::uint64_t {
        return generation_;
    }
    [[nodiscard]] auto config() const noexcept -> std::string_view {
        return config_;
    }
    void set_config(std::string_view config) { config_ = std::string{config}; }
    [[nodiscard]] auto bindings() const noexcept
        -> std::span<const service_binding> {
        return bindings_;
    }
    [[nodiscard]] auto last_error() const noexcept
        -> const std::optional<refrain::error> & {
        return last_error_;
    }
    [[nodiscard]] auto effect_ids() const noexcept
        -> std::span<const std::uint64_t> {
        return effect_ids_;
    }
    /// Async task group owned by this activation. Stopping the activation
    /// cancels and drains it before releasing effects; a grace timeout
    /// quarantines the activation. Suspended task frames are destroyed before
    /// effect disposal; an actively executing task is waited for until it
    /// yields or returns, so a blocking body extends teardown past grace.
    [[nodiscard]] auto tasks() noexcept -> task_group & { return tasks_; }
    [[nodiscard]] auto tasks() const noexcept -> const task_group & {
        return tasks_;
    }

    /// Resolve every required service and cache the handles. Missing required
    /// services return `not_found` and leave the activation pending; an
    /// incompatible provider version returns `version_mismatch`.
    [[nodiscard]] auto prepare() -> refrain::status;

    /// Call the descriptor's synchronous apply with the cached bindings
    /// visible on `owner_`. On failure any effects created by apply are
    /// unwound LIFO and no new generation is published.
    [[nodiscard]] auto apply_impl(std::string_view config) -> refrain::status;

    /// Stop this activation's task group and unwind its effects LIFO, then
    /// transition to stopped. A timeout quarantines the activation and records
    /// the timeout error before disposers run. A failing disposer still
    /// unwinds the remaining effects and leaves the activation quarantined.
    /// A quarantined activation that still holds live effects is unwound as
    /// well; an already stopped activation still drains its task group and
    /// returns an empty report when no failure or new timeout occurs.
    [[nodiscard]] auto stop() -> disposal_report;

    void set_state(activation_state state) noexcept;
    void quarantine(std::string_view reason);

  private:
    friend class activation_manager;
    [[nodiscard]] auto stop(bool require_affinity) -> disposal_report;

    submod_descriptor descriptor_;
    scope &owner_;
    std::size_t declaration_index_{0};
    std::string config_{};
    std::vector<service_binding> bindings_{};
    activation_state state_{activation_state::pending};
    std::uint64_t generation_{0};
    std::vector<std::uint64_t> effect_ids_{};
    task_group tasks_{};
    std::optional<refrain::error> last_error_{};
};

/// Owns the activation graph for one scope and commits epoch-driven rebuilds at
/// the tick boundary. Ordering is always topological with the deterministic
/// tie-break `(submod_id, declaration index)`; no hash-map or completion order
/// ever decides an activation, stop or disposal order.
class activation_manager {
  public:
    explicit activation_manager(scope &root) : root_{root} {}
    ~activation_manager();
    activation_manager(const activation_manager &) = delete;
    auto operator=(const activation_manager &) -> activation_manager & = delete;
    activation_manager(activation_manager &&) = delete;
    auto operator=(activation_manager &&) -> activation_manager & = delete;

    [[nodiscard]] auto root() noexcept -> scope & { return root_; }

    /// Declare one submod activation. Duplicate ids (or duplicate
    /// `(id, declaration index)`) are rejected.
    [[nodiscard]] auto register_submod(submod_descriptor descriptor,
                                       std::string_view config = {})
        -> refrain::result<activation *>;

    /// Initial activation in deterministic topological order. Required
    /// services that are not active yet leave their activation `pending` and
    /// are reported with `not_found` (or `version_mismatch`). Already-active
    /// activations are untouched.
    [[nodiscard]] auto activate() -> refrain::status;

    /// Retry only pending activations after their providers appear.
    [[nodiscard]] auto activate_pending() -> refrain::status;

    /// Commit one epoch: detect injected provider slot changes, stop every
    /// transitively dependent activation in reverse topological order, unwind
    /// its effects LIFO, then re-apply with the new cached handles in
    /// topological order. Failed re-applies quarantine the activation and
    /// leave the previous generation unpublished.
    [[nodiscard]] auto commit_epoch(std::uint64_t epoch) -> epoch_report;

    /// Retry quarantined activations. A failed re-apply keeps the activation
    /// quarantined and does not publish a generation.
    [[nodiscard]] auto retry_quarantined() -> refrain::status;

    /// Stop one activation by id, unwinding its effects LIFO. A failed
    /// disposer quarantines only that activation; other activations stay
    /// untouched. Stopping a stopped activation succeeds, stopping a
    /// quarantined activation still unwinds any live effects, and an unknown
    /// id returns a `not_found` report.
    [[nodiscard]] auto stop(std::string_view id) -> disposal_report;

    /// Stop every registered activation in reverse topological order on the
    /// owner thread. Returns the aggregated disposal report.
    [[nodiscard]] auto stop_all() -> disposal_report;
    /// Mark one registered activation quarantined with a reason and record the
    /// transition without unwinding its effects. Used when an explicit effect
    /// release reports a cleanup failure while the activation is still active.
    [[nodiscard]] auto quarantine_submod(std::string_view id,
                                         std::string_view reason)
        -> refrain::status;

    /// Abandon every activation without stopping tasks or invoking disposers.
    /// Effects on the owner scope are marked inactive so later scope
    /// destruction does not invoke them either. Used when a quarantined native
    /// instance may still be executing and must never be called again.
    void abandon() noexcept;

    /// Deterministic topological order of all registered activations.
    [[nodiscard]] auto order() const -> std::vector<std::string>;

    [[nodiscard]] auto activations() const noexcept
        -> std::span<const std::unique_ptr<activation>> {
        return activations_;
    }

    [[nodiscard]] auto find(std::string_view id) const noexcept
        -> const activation *;

    [[nodiscard]] auto events() const noexcept
        -> std::span<const activation_event> {
        return events_;
    }

    [[nodiscard]] auto last_report() const noexcept -> const epoch_report & {
        return last_report_;
    }

    /// One deterministic text snapshot of activation order and disposal order,
    /// suitable for golden/snapshot tests.
    [[nodiscard]] auto order_snapshot() const -> std::string;

  private:
    friend class refrain::app::scoped_composition;
    /// Destruction-only stop that clears the affinity gate; the caller owns
    /// the scope exclusively.
    [[nodiscard]] auto stop_all(bool require_affinity) -> disposal_report;

    [[nodiscard]] auto topological_order() const
        -> refrain::result<std::vector<std::size_t>>;
    [[nodiscard]] auto affected_by_epoch() const
        -> refrain::result<std::vector<std::size_t>>;
    void record(activation &item, activation_state state,
                std::string_view detail);
    [[nodiscard]] auto run_apply(activation &item, bool quarantine_on_failure)
        -> refrain::status;

    scope &root_;
    std::vector<std::unique_ptr<activation>> activations_{};
    std::vector<activation_event> events_{};
    epoch_report last_report_{};
};

} // namespace montage
