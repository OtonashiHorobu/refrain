// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <montage/effect.hpp>
#include <montage/task_group.hpp>
#include <refrain/contracts/abi.hpp>
#include <refrain/core/error.hpp>
#include <refrain/core/event.hpp>
#include <refrain/core/semver.hpp>
#include <refrain/kernel/service_registry.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace refrain::core::jobs {
class executor;
} // namespace refrain::core::jobs

namespace refrain::app {
class scoped_composition;
class composition_scope;
} // namespace refrain::app

namespace montage {

class activation;
class activation_manager;
class scope;

namespace detail {

/// Synchronized link from a child scope to its parent. The mutex is held for
/// the full duration of a parent traversal, so destruction or detachment waits
/// for readers before the parent scope is torn down.
struct parent_link {
    explicit parent_link(const scope *owner) noexcept : target{owner} {}

    void detach() noexcept {
        const std::lock_guard lock{mutex};
        target = nullptr;
    }

    // Recursive so nested traversals while a guard is held do not self-lock.
    std::recursive_mutex mutex{};
    const scope *target{nullptr};
};

} // namespace detail

/// RAII handle that pins a parent scope while it is inspected. A guard created
/// after detachment returns null instead of a stale pointer.
class parent_guard {
  public:
    parent_guard() = default;
    parent_guard(const parent_guard &) = delete;
    auto operator=(const parent_guard &) -> parent_guard & = delete;
    parent_guard(parent_guard &&other) noexcept
        : link_{std::move(other.link_)}, lock_{std::move(other.lock_)},
          parent_{other.parent_} {
        other.parent_ = nullptr;
    }
    auto operator=(parent_guard &&other) noexcept -> parent_guard & {
        if (this != &other) {
            // Unlock before dropping the link: the old lock belongs to the
            // mutex owned by the old link.
            lock_ = std::unique_lock<std::recursive_mutex>{};
            link_ = std::move(other.link_);
            lock_ = std::move(other.lock_);
            parent_ = other.parent_;
            other.parent_ = nullptr;
        }
        return *this;
    }
    ~parent_guard() = default;

    [[nodiscard]] auto get() const noexcept -> const scope * { return parent_; }
    [[nodiscard]] explicit operator bool() const noexcept {
        return parent_ != nullptr;
    }

  private:
    friend class scope;

    explicit parent_guard(std::shared_ptr<detail::parent_link> link)
        : link_{std::move(link)} {
        if (link_ != nullptr) {
            lock_ = std::unique_lock<std::recursive_mutex>{link_->mutex};
            parent_ = link_->target;
        }
    }

    std::shared_ptr<detail::parent_link> link_{};
    std::unique_lock<std::recursive_mutex> lock_{};
    const scope *parent_{nullptr};
};

/// Where a contract's bindings may be installed. `global` and `instanced`
/// bindings are resolved on the server scope or inherited by any child scope;
/// `per_world` bindings live only in a world scope and `per_session` bindings
/// only in a session scope. A scope inherits its parent's domain, so an
/// isolated or otherwise derived child of a world scope is still a world
/// scope, while server-scope siblings never see a world's bindings.
enum class contract_scope : std::uint8_t {
    global,
    instanced,
    per_world,
    per_session,
};

[[nodiscard]] auto to_string(contract_scope value) noexcept -> std::string_view;
[[nodiscard]] auto parse_contract_scope(std::string_view text)
    -> refrain::result<contract_scope>;

/// Resolved contract metadata used by the scope resolver.
struct contract_policy {
    contract_scope kind{contract_scope::global};
    bool isolatable{true};
};

/// One contract metadata row: service id plus its binding policy.
struct contract_rule {
    std::string service{};
    contract_scope kind{contract_scope::global};
    bool isolatable{true};
};

/// Deterministic lookup table from service id to binding policy. A scope
/// given no catalog treats every service as `global` and isolatable, which
/// keeps the kernel usable without generated contract metadata.
class contract_catalog {
  public:
    contract_catalog() = default;
    explicit contract_catalog(std::span<const contract_rule> rules);

    /// Insert or replace one rule. Rules stay sorted by service id.
    void add(contract_rule rule);

    [[nodiscard]] auto policy(std::string_view service) const noexcept
        -> contract_policy;
    [[nodiscard]] auto size() const noexcept -> std::size_t {
        return rules_.size();
    }

  private:
    std::vector<contract_rule> rules_{};
};

/// Domain of a scope in the composition tree. The root is the server scope;
/// world and session scopes are its direct children.
enum class scope_domain : std::uint8_t {
    server,
    world,
    session,
};

[[nodiscard]] auto to_string(scope_domain value) noexcept -> std::string_view;

/// Thread and determinism domain a scope is bound to. Registration, activation,
/// epoch commit and dispatch happen on the owner thread; the affinity thread is
/// checked at runtime with `permission_denied`, while the determinism domain is
/// inherited by children and checked when a child is created. Cross-thread work
/// crosses only through the host task queues.
struct affinity {
    std::thread::id thread{};
    std::uint64_t determinism_domain{0};

    [[nodiscard]] static auto current(std::uint64_t domain = 0) noexcept
        -> montage::affinity {
        return affinity{.thread = std::this_thread::get_id(),
                        .determinism_domain = domain};
    }

    [[nodiscard]] auto matches(const affinity &other) const noexcept -> bool {
        return thread == other.thread &&
               determinism_domain == other.determinism_domain;
    }
};

[[nodiscard]] auto parse_composition_mode(std::string_view text)
    -> refrain::result<refrain::contracts::composition_kind>;
[[nodiscard]] auto to_string(refrain::contracts::composition_kind mode) noexcept
    -> std::string_view;

/// One cached service resolution. A binding is produced at activation time
/// from the service registry and stored in the scope's binding table;
/// activations keep a contiguous copy of their requirements so hot paths index
/// a vector instead of resolving strings or hashes.
struct service_binding {
    std::string service{};
    std::string instance{};
    refrain::kernel::provider_handle handle{};
    refrain::core::semver version{};
    refrain::contracts::composition_kind mode{
        refrain::contracts::composition_kind::exclusive};

    [[nodiscard]] auto generation() const noexcept -> std::uint64_t {
        return handle.generation;
    }

    [[nodiscard]] auto key() const -> std::string;
};

/// Value threaded through a typed dispatch in listener order. The RIDL code
/// generator emits concrete payload types on top of this kernel transport; the
/// kernel itself stays free of game types.
struct dispatch_payload {
    std::string text{};
    std::int64_t number{0};
    bool cancelled{false};
    /// Secondary scalar for events that carry two numbers. The dispatcher
    /// treats it as opaque data.
    std::int64_t detail{0};
    /// Borrowed pointer to the caller's event context, valid only for the
    /// duration of the dispatch. The scope never copies or interprets it;
    /// a handler casts it to the event type its subsystem documents.
    const void *context{nullptr};
};

using dispatch_handler =
    std::function<auto(dispatch_payload &,
                       std::function<refrain::status()> next)
                      ->refrain::status>;
using command_handler = std::function<auto(std::string_view)->refrain::status>;

/// One reversible registration recorded by a scope, in insertion order.
struct effect_entry {
    std::uint64_t id{0};
    std::size_t declaration_index{0};
    registration_kind kind{registration_kind::listener};
    dispatch_mode mode{dispatch_mode::emit};
    int priority{0};
    std::string owner{};
    std::string key{};
    std::string secondary{};
    std::string payload{};
    std::uint64_t generation{0};
    bool active{true};
    disposer_fn disposer{};
    dispatch_handler handler{};
    command_handler command{};
};

/// Maximum nesting depth of an `around` dispatch before the call is refused.
inline constexpr std::size_t max_around_depth{16};

/// RAII effect frame: unwinds every effect registered since construction in
/// LIFO order, recording disposer failures without skipping the rest.
class effect_frame {
  public:
    explicit effect_frame(scope &owner) noexcept;
    effect_frame(const effect_frame &) = delete;
    auto operator=(const effect_frame &) -> effect_frame & = delete;
    effect_frame(effect_frame &&) = delete;
    auto operator=(effect_frame &&) -> effect_frame & = delete;
    ~effect_frame() noexcept;

    [[nodiscard]] auto watermark() const noexcept -> std::size_t {
        return watermark_;
    }

    [[nodiscard]] auto ids() const noexcept -> std::span<const std::uint64_t> {
        return ids_;
    }

    [[nodiscard]] auto unwind() -> disposal_report;

    /// Record the ids of effects registered since the frame was opened without
    /// disposing them, so a composite registration can own them instead.
    void capture_ids();

    void dismiss() noexcept { dismissed_ = true; }

  private:
    scope &owner_;
    std::size_t watermark_{0};
    std::vector<std::uint64_t> ids_{};
    bool dismissed_{false};
};

/// Composition scope: root or child with an inherited service-binding table,
/// isolated resolution slots, reversible effects and thread affinity.
///
/// The scope never looks up the service registry on a hot path. Resolution
/// happens at activation time via `resolve()`/`bind_current()`; activations
/// then read their cached bindings by index through `binding()`.
class scope {
  public:
    /// Construct a root scope over `registry`. `registry` must outlive the
    /// scope; it is the existing binary boundary and is never modified here.
    /// `contracts`, when present, supplies the per-service binding scope and
    /// isolatable flag; it must outlive the scope and all of its children.
    explicit scope(const refrain::kernel::service_registry &registry,
                   affinity aff = affinity::current(),
                   const contract_catalog *contracts = nullptr);
    /// Construct a root scope that shares ownership of `contracts` with its
    /// children, so a retained child handle keeps the catalog alive.
    scope(const refrain::kernel::service_registry &registry, affinity aff,
          std::shared_ptr<const contract_catalog> contracts);
    /// Cancel and drain this scope's task group before releasing its children
    /// and effects. Suspended task frames are destroyed before the destructor
    /// returns; a task body still executing is waited for until it reaches an
    /// await point or returns, so a blocking body extends destruction past the
    /// configured grace window.
    ~scope();

    scope(const scope &) = delete;
    auto operator=(const scope &) -> scope & = delete;
    scope(scope &&) = delete;
    auto operator=(scope &&) -> scope & = delete;

    [[nodiscard]] auto name() const noexcept -> std::string_view {
        return name_;
    }
    [[nodiscard]] auto parent() const -> parent_guard;
    /// Pin the root of this scope's tree while it is inspected. Returns an
    /// empty guard if the tree has already been detached.
    [[nodiscard]] auto root() const -> parent_guard;
    [[nodiscard]] auto children() const noexcept
        -> std::span<const std::shared_ptr<scope>> {
        return children_;
    }
    [[nodiscard]] auto affinity() const noexcept -> montage::affinity {
        return affinity_;
    }
    [[nodiscard]] auto registry() const noexcept
        -> const refrain::kernel::service_registry & {
        return registry_;
    }
    /// Async task group owned by this scope. Tasks are spawned only through
    /// this group; the tick dispatch path never spawns one implicitly.
    [[nodiscard]] auto tasks() noexcept -> task_group & { return tasks_; }
    [[nodiscard]] auto tasks() const noexcept -> const task_group & {
        return tasks_;
    }
    /// Cancel and drain this scope's task group, recording a timeout in the
    /// disposal report when the grace window expires with work outstanding.
    /// Suspended frames are destroyed synchronously inside the grace window;
    /// an actively executing task is waited for until it yields or returns,
    /// which extends this call past grace for a blocking body.
    [[nodiscard]] auto stop_tasks() noexcept -> task_group_report;
    [[nodiscard]] auto stop_tasks(std::chrono::milliseconds grace) noexcept
        -> task_group_report;
    [[nodiscard]] auto domain() const noexcept -> scope_domain {
        return domain_;
    }
    [[nodiscard]] auto contracts() const noexcept -> const contract_catalog * {
        return contracts_;
    }
    [[nodiscard]] auto
    contract_policy_for(std::string_view service) const noexcept
        -> contract_policy {
        return contracts_ != nullptr ? contracts_->policy(service)
                                     : contract_policy{};
    }

    /// Check that the caller is on the scope's affinity thread and in its
    /// determinism domain.
    [[nodiscard]] auto check_affinity() const -> refrain::status;

    /// Derive a child scope. By default the child inherits bindings and
    /// affinity; `override_affinity` must match the determinism domain.
    [[nodiscard]] auto
    child(std::string_view name,
          std::optional<montage::affinity> override_affinity = std::nullopt)
        -> refrain::result<std::shared_ptr<scope>>;

    /// Derive a world scope (a direct child of the server scope). The new
    /// scope inherits the parent's bindings and determinism domain; its
    /// affinity thread defaults to its parent's and may name another thread
    /// in the same domain, so a per-world tick thread can own the scope
    /// without changing the composition threading model.
    [[nodiscard]] auto
    world(std::string_view name,
          std::optional<montage::affinity> override_affinity = std::nullopt)
        -> refrain::result<std::shared_ptr<scope>>;

    /// Derive a session scope (a direct child of the server scope), with the
    /// same inheritance and affinity rules as `world()`.
    [[nodiscard]] auto
    session(std::string_view name,
            std::optional<montage::affinity> override_affinity = std::nullopt)
        -> refrain::result<std::shared_ptr<scope>>;

    /// Find a direct child by name; returns the first declaration with that
    /// name, or null when none exists.
    [[nodiscard]] auto find_child(std::string_view name) const
        -> std::shared_ptr<scope>;

    /// Detach one exact child without unwinding it and clear its parent link.
    /// Returns the exclusively owned handle; the caller is responsible for its
    /// lifetime and must not keep using it through the parent afterwards.
    [[nodiscard]] auto detach_child(const scope *target)
        -> refrain::result<std::shared_ptr<scope>>;

    /// Derive a child scope that never falls back to the parent for `service`.
    /// The child can bind its own slot for that key; while unbound, resolution
    /// fails with `not_found` (no parent lookup).
    [[nodiscard]] auto
    isolate(std::string_view service,
            std::optional<montage::affinity> override_affinity = std::nullopt)
        -> refrain::result<std::shared_ptr<scope>>;

    [[nodiscard]] auto is_isolated(std::string_view service) const -> bool;

    /// Record one cached binding locally. The caller is responsible for
    /// validating the handle against the service registry; `bind` rejects
    /// handles that are already stale.
    [[nodiscard]] auto bind(service_binding binding) -> refrain::status;

    /// Resolve `service`/`instance` against the registry, verify `range` and
    /// `mode`, and cache the resulting binding in this scope.
    /// Re-read every locally cached binding from the service registry after an
    /// epoch commit, updating the cached handles and versions. A slot that is
    /// no longer active keeps its generation zero so dependent activations
    /// detect the loss.
    [[nodiscard]] auto refresh_bindings() -> refrain::status;

    [[nodiscard]] auto
    bind_current(std::string_view service,
                 refrain::contracts::composition_kind mode =
                     refrain::contracts::composition_kind::exclusive,
                 std::string_view instance = {}, std::string_view range = {})
        -> refrain::result<service_binding>;

    /// Resolve through the scope chain, stopping at an isolated key without
    /// falling back to the parent. Checks the cached handle for staleness and
    /// validates the SemVer range and composition mode.
    [[nodiscard]] auto
    resolve(std::string_view service, std::string_view range = {},
            refrain::contracts::composition_kind mode =
                refrain::contracts::composition_kind::exclusive,
            std::string_view instance = {}) const
        -> refrain::result<service_binding>;

    /// Expose an activation's cached requirement vector to `apply(scope, cfg)`.
    /// `binding(index)` is an O(1) lookup with no string or hash traversal.
    void
    set_cached_bindings(std::span<const service_binding> bindings) noexcept;
    void clear_cached_bindings() noexcept;
    [[nodiscard]] auto binding(std::size_t index) const
        -> refrain::result<service_binding>;

    // --- reversible registration APIs ---------------------------------------

    /// Execute `disposer` registration under an effect frame and return one
    /// move-only handle. The effect executes on success; on failure its own
    /// frames are unwound and the returned handle carries the error value.
    [[nodiscard]] auto
    effect(disposer_fn disposer,
           registration_kind kind = registration_kind::listener,
           std::string_view key = {}, std::string_view owner = {})
        -> registration;

    /// Run `setup(*this)` inside an effect frame and collect everything it
    /// registers into a single composite effect. Releasing the returned
    /// registration unwinds the whole frame LIFO.
    [[nodiscard]] auto
    effect(std::function<auto(scope &)->refrain::status> setup,
           registration_kind kind = registration_kind::listener,
           std::string_view key = {}, std::string_view owner = {})
        -> registration;

    [[nodiscard]] auto register_command(std::string_view key,
                                        command_handler handler,
                                        std::string_view owner = {})
        -> registration;
    [[nodiscard]] auto
    register_listener(std::string_view event, dispatch_mode mode, int priority,
                      dispatch_handler handler, std::string_view owner = {})
        -> registration;
    [[nodiscard]] auto register_tick_hook(std::string_view phase, int priority,
                                          dispatch_handler handler,
                                          std::string_view owner = {})
        -> registration;
    [[nodiscard]] auto
    register_schedule(std::string_view key, std::chrono::milliseconds period,
                      dispatch_handler handler, std::string_view owner = {})
        -> registration;
    [[nodiscard]] auto
    register_provider_slot(std::string_view service, std::string_view instance,
                           service_binding binding, std::string_view owner = {})
        -> registration;
    [[nodiscard]] auto register_registry_entry(std::string_view registry_key,
                                               std::string_view entry_key,
                                               std::string_view payload,
                                               std::string_view owner = {})
        -> registration;
    [[nodiscard]] auto register_session_observer(std::string_view key,
                                                 int priority,
                                                 dispatch_handler handler,
                                                 std::string_view owner = {})
        -> registration;
    [[nodiscard]] auto register_script_export(std::string_view key,
                                              std::string_view payload,
                                              std::string_view owner = {})
        -> registration;

    /// Dispatch a registered console command by key.
    [[nodiscard]] auto dispatch_command(std::string_view key,
                                        std::string_view line)
        -> refrain::status;

    /// Dispatch listeners on `event` in deterministic order: priority
    /// descending, then registration key `(submod_id, declaration index)`
    /// ascending (`owner` carries the submod id). `emit` runs all observers and
    /// aggregates failures in order; `decide` stops on the first non-empty
    /// decision; `around` chains `next` with a bounded depth and skips the
    /// remaining chain when a listener does not call `next`; `pipeline` threads
    /// the payload through every handler; `parallel` runs read-only handlers on
    /// the job pool and merges their results in listener order.
    [[nodiscard]] auto dispatch(std::string_view event, dispatch_mode mode,
                                dispatch_payload payload = {})
        -> refrain::status;

    /// Dispatch a `pipeline` event and return the final payload. The plain
    /// `dispatch` form keeps the status-only signature for existing callers.
    [[nodiscard]] auto dispatch_pipeline(std::string_view event,
                                         dispatch_payload payload = {})
        -> refrain::result<dispatch_payload>;

    /// Dispatch one tick phase to the active tick hooks in deterministic
    /// order: priority descending, then declaration order ascending. Like
    /// `emit`, every hook runs and failures aggregate in hook order.
    [[nodiscard]] auto dispatch_tick_hook(std::string_view phase,
                                          dispatch_payload payload = {})
        -> refrain::status;

    /// Dispatch one session lifecycle key to its active observers in the same
    /// deterministic order as tick hooks.
    [[nodiscard]] auto dispatch_session_observer(std::string_view key,
                                                 dispatch_payload payload = {})
        -> refrain::status;

    /// Invoke the handler registered under a schedule key. The host owns the
    /// clock and calls this when the schedule is due; the scope guarantees
    /// the same ordering and tombstone rules as every other dispatch.
    [[nodiscard]] auto dispatch_schedule(std::string_view key,
                                         dispatch_payload payload = {})
        -> refrain::status;

    /// Accept a registration created by this scope only; refuse cross-scope
    /// transfer with `invalid_argument` and release the transferred handle.
    [[nodiscard]] auto adopt(registration &&handle) -> refrain::status;

    /// Hand ownership of one active effect to the scope's effect frame (used
    /// by activation `apply` callbacks). The returned registration is disarmed
    /// without running its disposer; the effect is unwound when the scope or
    /// activation stops.
    [[nodiscard]] auto retain(registration &&handle) -> refrain::status;

    [[nodiscard]] auto effect_watermark() const noexcept -> std::size_t {
        return effects_.size();
    }

    /// Unwind active effects from `watermark` to the top LIFO. Failures are
    /// recorded in `disposal_report` and never skip the remaining disposers.
    [[nodiscard]] auto unwind_from(std::size_t watermark) -> disposal_report;
    /// Unwind only the active effects attributed to `owner`, in LIFO order.
    [[nodiscard]] auto unwind_owned(std::string_view owner) -> disposal_report;
    /// Unwind exactly the listed effect ids in reverse registration order.
    [[nodiscard]] auto unwind_ids(std::span<const std::uint64_t> ids)
        -> disposal_report;
    /// Unwind every active effect LIFO on the affinity thread.
    [[nodiscard]] auto unwind_all() -> disposal_report;

    [[nodiscard]] auto unwind_report() const noexcept
        -> const disposal_report & {
        return disposal_report_;
    }

    /// Deterministic trace of effect disposals in execution order, formatted
    /// as `kind:owner:key`.
    [[nodiscard]] auto disposal_trace() const noexcept
        -> std::span<const std::string> {
        return disposal_trace_;
    }

    /// Deterministic snapshot of active effect entries as
    /// `kind:owner:key[:payload]` lines, ordered by declaration index.
    [[nodiscard]] auto effect_snapshot(bool include_payload = false) const
        -> std::vector<std::string>;
    /// Mark every registered effect inactive without invoking any disposer.
    /// Later unwinding and scope destruction skip these entries; used for a
    /// quarantined native activation whose code may still be executing.
    void abandon_effects() noexcept;

    /// Attach a job pool used by `parallel` dispatches. Null uses the shared
    /// fallback pool in the core event runtime.
    void set_job_executor(refrain::core::jobs::executor *executor) noexcept;

    /// Override the per-dispatch listener budget (default
    /// `core::events::default_max_listeners_per_dispatch`).
    void set_max_listeners_per_dispatch(std::size_t max) noexcept;

    /// Override the `around` nesting cap (default `max_around_depth`).
    void set_max_around_depth(std::size_t max) noexcept;

  private:
    friend class registration;
    friend class effect_frame;
    friend class activation;
    friend class activation_manager;
    friend class refrain::app::scoped_composition;
    friend class refrain::app::composition_scope;

    /// Destruction-only unwinding: the caller owns the scope exclusively.
    [[nodiscard]] auto unwind_ids(std::span<const std::uint64_t> ids,
                                  bool require_affinity) -> disposal_report;
    [[nodiscard]] auto unwind_all(bool require_affinity) -> disposal_report;
    /// Remove a freshly created child without unwinding it. Used to roll back
    /// a failed scope construction; the caller must be on this scope's
    /// affinity thread and the child must have no active effects.
    [[nodiscard]] auto discard_child(std::string_view name)
        -> refrain::result<std::shared_ptr<scope>>;
    [[nodiscard]] auto release_effect(std::uint64_t id) -> refrain::status;
    [[nodiscard]] auto release_effect_if_active(std::uint64_t id)
        -> refrain::status;
    [[nodiscard]] auto unwind_matching(
        const std::function<auto(const effect_entry &)->bool> &match,
        bool require_affinity) -> disposal_report;
    [[nodiscard]] auto dispatch_matching(registration_kind kind,
                                         std::string_view key,
                                         dispatch_payload payload)
        -> refrain::status;
    void record_callback_failure(refrain::error_code code,
                                 std::string_view message) noexcept;
    [[nodiscard]] auto
    install_effect(registration_kind kind, std::string key,
                   std::string secondary, std::string payload,
                   dispatch_mode mode, int priority, std::string owner,
                   disposer_fn disposer, dispatch_handler handler = {},
                   command_handler command = {}) -> registration;
    [[nodiscard]] auto find_binding(std::string_view service,
                                    std::string_view instance) const
        -> std::optional<service_binding>;
    [[nodiscard]] auto
    create_child(std::string_view name, scope_domain domain,
                 std::optional<montage::affinity> override_affinity)
        -> refrain::result<std::shared_ptr<scope>>;
    [[nodiscard]] auto
    validate_contract_placement(std::string_view service,
                                std::string_view action) const
        -> refrain::status;
    [[nodiscard]] auto
    validate_binding(const service_binding &binding, std::string_view range,
                     refrain::contracts::composition_kind mode) const
        -> refrain::status;
    [[nodiscard]] static auto normalize_instance(std::string_view instance)
        -> std::string_view;

    std::string name_{};
    task_group tasks_{};
    montage::affinity affinity_{};
    const refrain::kernel::service_registry &registry_;
    /// Shared contract catalog when this scope owns it; children inherit the
    /// shared_ptr so they outlive a destroyed composition root safely.
    std::shared_ptr<const contract_catalog> owned_catalog_{};
    const contract_catalog *contracts_{nullptr};
    scope_domain domain_{scope_domain::server};
    std::vector<std::shared_ptr<scope>> children_{};
    /// Guards `children_` when a child scope is destroyed on its own affinity
    /// thread while its parent scope lives on another thread.
    mutable std::mutex children_mutex_{};
    std::vector<std::string> isolated_{};
    std::vector<service_binding> bindings_{};
    /// Guards `bindings_` against a child scope resolving inherited bindings
    /// on another thread while this scope rebinds or refreshes them.
    mutable std::mutex bindings_mutex_{};
    std::vector<effect_entry> effects_{};
    disposal_report disposal_report_{};
    std::vector<std::string> disposal_trace_{};
    std::span<const service_binding> cached_bindings_{};
    std::uint64_t next_effect_id_{1};
    std::size_t next_declaration_index_{0};
    refrain::core::jobs::executor *job_executor_{nullptr};
    std::size_t max_listeners_per_dispatch_{
        refrain::core::events::default_max_listeners_per_dispatch};
    std::size_t around_depth_limit_{max_around_depth};
    /// Pin shared with children; detached in the destructor before any member
    /// is destroyed.
    std::shared_ptr<detail::parent_link> self_link_{};
    mutable std::mutex parent_link_mutex_{};
    std::shared_ptr<detail::parent_link> parent_link_{};
};

} // namespace montage
