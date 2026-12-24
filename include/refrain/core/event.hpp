// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/contracts/event.hpp>
#include <refrain/core/hash.hpp>

#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace refrain::core::jobs {
class executor;
} // namespace refrain::core::jobs

namespace refrain::core::events {

/// Process-wide type tag without RTTI (`-fno-rtti` builds included).
///
/// The tag is a 64-bit FNV-1a hash of the compiler-canonical name of `Event`,
/// *not* the address of a per-type static. An address tag is only unique
/// within one link image: a `dlopen`ed mod that instantiates
/// `type_of<Event>()` itself can end up with a different address than the host
/// (especially with `-fvisibility=hidden`), silently breaking subscriber
/// matching across the dynamic-library boundary. Hashing the canonical type
/// name (the name the compiler prints in the function signature) yields the
/// same tag in every translation unit and every loaded image built with the
/// same compiler and ABI. Aliases of the same type share the tag because the
/// compiler prints the canonical type; a type that is *declared differently*
/// in two images (an ODR violation) is a different tag, which is the safe
/// failure mode.
///
/// 64 bits make an accidental collision negligible for the number of event
/// types a process carries; the tag is a dispatch key, not a security
/// boundary.
using event_type = std::uint64_t;

using subscription_id = std::uint64_t;

/// Alias for the contract-level dispatch mode. The Montage composition scope
/// uses the same enum so the two dispatch transports share one vocabulary.
using dispatch_mode = refrain::contracts::event_dispatch_mode;

/// Default upper bound on listeners one dispatch may invoke. Keeps a
/// misbehaving or runaway registration set from turning one event into an
/// unbounded loop; tests lower it to observe the guard.
inline constexpr std::size_t default_max_listeners_per_dispatch{1024};

/// Default upper bound on `around` middleware nesting.
inline constexpr std::size_t default_max_around_depth{16};

/// Dispatch order: higher priority first; equal priorities keep registration
/// order (stable). Default subscriptions use `normal`.
enum class event_priority : std::int32_t {
    low = 0,
    normal = 100,
    high = 200,
    monitor = 1000,
};

/// Merge two dispatch results in listener order: the first failure keeps its
/// error code, and every later failure appends its message with `; ` so no
/// listener's failure is lost.
[[nodiscard]] auto aggregate_status(status aggregate, status next) -> status;

/// Run `count` independent dispatch tasks on `executor` (or the shared
/// fallback pool when `executor` is null), blocking until all finish. The
/// caller indexes the result slots so completion order never decides merge
/// order.
void dispatch_parallel_tasks(std::size_t count,
                             refrain::core::jobs::executor *executor,
                             const std::function<void(std::size_t)> &task);

/// Stable compile-time tag for an event type. `consteval` guarantees the hash
/// is baked into every image at build time (there is no runtime registry to
/// initialize and no address identity involved).
template <typename Event>
[[nodiscard]] consteval auto type_of() noexcept -> event_type {
#if defined(_MSC_VER) && !defined(__clang__)
    return hash::fnv1a_64(__FUNCSIG__);
#else
    return hash::fnv1a_64(__PRETTY_FUNCTION__);
#endif
}

/// Deterministic, ordered, single-threaded event bus used between kernel,
/// providers and mods.
///
/// Dispatch contract:
///  - listeners are invoked synchronously in subscription order,
///  - `post` queues an event for a `dispatch()` call,
///  - the bus itself is not thread-safe: publish/post/dispatch from the owner
///    thread only; workers hand messages back through queues.
///
/// Mutation during a publish (`subscribe`/`unsubscribe`/`clear` from inside a
/// listener) is supported:
///  - a listener removed by an earlier callback in the same publish is not
///    invoked (removal is deferred so the iteration cannot skip the listener
///    that follows it).
///  - a listener subscribed during a publish does not receive the event that
///    is currently being published,
///  - `post()` from a listener is queued and dispatched by the *same*
///    `dispatch()` call (in post order), bounded by the per-dispatch event
///    budget below.
///
/// The bus owns callbacks that capture `this` (deferred tasks); copying or
/// moving it would duplicate listeners and leave closures pointing at the
/// source object, so both operations are deleted.
class bus {
  public:
    using listener = std::function<void(const void *event)>;

    bus() = default;
    bus(const bus &) = delete;
    auto operator=(const bus &) -> bus & = delete;
    bus(bus &&) = delete;
    auto operator=(bus &&) -> bus & = delete;
    ~bus() = default;

    [[nodiscard]] auto
    subscribe(event_type type, listener fn,
              event_priority priority = event_priority::normal)
        -> subscription_id;

    template <typename Event, typename Fn>
    [[nodiscard]] auto subscribe(Fn &&fn) -> subscription_id {
        return subscribe<Event>(event_priority::normal, std::forward<Fn>(fn));
    }

    template <typename Event, typename Fn>
    [[nodiscard]] auto subscribe(event_priority priority, Fn &&fn)
        -> subscription_id {
        return subscribe(
            type_of<Event>(),
            [callback = std::forward<Fn>(fn)](const void *payload) {
                callback(*static_cast<const Event *>(payload));
            },
            priority);
    }

    void unsubscribe(subscription_id id);

    template <typename Event> void publish(const Event &event) {
        publish_raw(type_of<Event>(), &event);
    }

    /// Queue an event for dispatch: the next `dispatch()` call publishes it,
    /// or the current one when called from a listener.
    template <typename Event> void post(Event event) {
        post_raw([this, stored = std::move(event)]() mutable {
            publish_raw(type_of<Event>(), &stored);
        });
    }

    /// Publish up to `max_events_per_dispatch` queued events, in post order.
    /// Events posted from a listener are appended and also dispatched in this
    /// call, so the budget bounds a listener that keeps re-posting the same
    /// event; whatever is left stays queued for the next `dispatch()`.
    /// Returns the number of events published.
    auto dispatch() -> std::size_t;

    /// Upper bound on the events one `dispatch()` call publishes. Defaults to
    /// 1'000'000 (far above a real tick's volume, small enough that a
    /// self-posting listener cannot wedge the owner thread forever); 0 means
    /// "no limit". Tests set small values to observe the budget.
    void set_max_events_per_dispatch(std::size_t max) noexcept;

    [[nodiscard]] auto pending() const noexcept -> std::size_t;

    [[nodiscard]] auto listener_count(event_type type) const noexcept
        -> std::size_t;

    [[nodiscard]] auto subscribers() const noexcept -> std::size_t;

    void clear() noexcept;

  private:
    struct entry {
        subscription_id id{0};
        event_type type{0};
        listener callback{};
        event_priority priority{event_priority::normal};
        bool alive{true};
    };

    void publish_raw(event_type type, const void *event);

    void post_raw(std::function<void()> fn);

    /// Drop tombstones left by removals during a publish and reset the publish
    /// depth. Called at the end of every publish (including the throwing path).
    void finish_publish() noexcept;

    std::vector<entry> listeners_{};
    std::vector<std::function<void()>> deferred_{};
    subscription_id next_id_{1};
    std::size_t publish_depth_{0};
    std::size_t max_events_per_dispatch_{1'000'000};
};

/// Typed, mode-aware event bus for RIDL events.
///
/// Dispatch contract:
///  - listeners are invoked in priority descending order, then by registration
///    key `(submod_id, declaration_index)` ascending,
///  - listeners registered during a dispatch receive the next dispatch; a
///    listener removed during a dispatch is skipped immediately,
///  - listeners never throw across the dispatch boundary: a thrown exception
///    becomes an error value and the remaining listeners still run,
///  - `emit` runs every listener and aggregates failures in listener order,
///  - `decide` stops on the first non-empty decision,
///  - `around` wraps a terminal continuation; not calling `next`
///    short-circuits and nesting is capped,
///  - `pipeline` threads each listener's returned value into the next and
///    returns the final value,
///  - `parallel` runs read-only listeners on the job pool and merges their
///    results in listener order.
///
/// Registration and dispatch are synchronized, so I/O threads and the
/// simulation thread may dispatch events concurrently and a listener may
/// subscribe or unsubscribe while another thread dispatches. No bus lock is
/// held while a listener runs. Listener callbacks themselves must be safe for
/// concurrent invocation when their event can be dispatched from several
/// threads, and `parallel` handlers must only read their argument and captured
/// immutable state.
class typed_bus {
  public:
    using next_fn = std::function<status()>;

    typed_bus() = default;
    typed_bus(const typed_bus &) = delete;
    auto operator=(const typed_bus &) -> typed_bus & = delete;
    typed_bus(typed_bus &&) = delete;
    auto operator=(typed_bus &&) -> typed_bus & = delete;
    ~typed_bus() = default;

    /// Register one listener. The handler signature is chosen by the event's
    /// declared dispatch mode:
    ///  - emit/parallel: `status(const Event &)`
    ///  - decide: `result<event_decision>(const Event &)`
    ///  - around: `status(Event &, next_fn)` or an equivalent const-ref/rvalue
    ///    overload of the continuation
    ///  - pipeline: `result<Event>(const Event &)`
    template <contracts::contract_event Event, typename Fn>
    [[nodiscard]] auto
    subscribe(Fn &&fn, event_priority priority = event_priority::normal,
              std::string_view submod_id = {},
              std::size_t declaration_index = 0) -> subscription_id
        requires(
            ((contracts::event_traits<Event>::dispatch == dispatch_mode::emit ||
              contracts::event_traits<Event>::dispatch ==
                  dispatch_mode::parallel) &&
             std::invocable<Fn &, const Event &> &&
             std::convertible_to<std::invoke_result_t<Fn &, const Event &>,
                                 status>) ||
            (contracts::event_traits<Event>::dispatch ==
                 dispatch_mode::decide &&
             std::invocable<Fn &, const Event &> &&
             std::convertible_to<std::invoke_result_t<Fn &, const Event &>,
                                 result<contracts::event_decision>>) ||
            (contracts::event_traits<Event>::dispatch ==
                 dispatch_mode::around &&
             std::invocable<Fn &, Event &, next_fn> &&
             std::convertible_to<std::invoke_result_t<Fn &, Event &, next_fn>,
                                 status>) ||
            (contracts::event_traits<Event>::dispatch ==
                 dispatch_mode::pipeline &&
             std::invocable<Fn &, const Event &> &&
             std::convertible_to<std::invoke_result_t<Fn &, const Event &>,
                                 result<Event>>))
    {
        auto current{std::make_shared<entry>()};
        current->type = type_of<Event>();
        current->mode = contracts::event_traits<Event>::dispatch;
        current->priority = priority;
        current->submod_id = std::string{submod_id};
        current->declaration_index = declaration_index;
        constexpr auto mode{contracts::event_traits<Event>::dispatch};
        if constexpr (mode == dispatch_mode::emit ||
                      mode == dispatch_mode::parallel) {
            current->status_fn = [callback = std::forward<Fn>(fn)](
                                     const void *payload) mutable -> status {
                return callback(*static_cast<const Event *>(payload));
            };
        } else if constexpr (mode == dispatch_mode::decide) {
            current->decide_fn =
                [callback = std::forward<Fn>(fn)](const void *payload) mutable
                -> result<contracts::event_decision> {
                result<contracts::event_decision> decision =
                    callback(*static_cast<const Event *>(payload));
                return decision;
            };
        } else if constexpr (mode == dispatch_mode::around) {
            current->around_fn = [callback = std::forward<Fn>(fn)](
                                     void *request,
                                     const next_fn &next) mutable -> status {
                next_fn forwarded{next};
                return callback(*static_cast<Event *>(request),
                                std::move(forwarded));
            };
        } else {
            current->pipeline_fn = [callback = std::forward<Fn>(fn)](
                                       const void *input,
                                       void *output) mutable -> status {
                result<Event> next =
                    callback(*static_cast<const Event *>(input));
                if (!next) {
                    return std::unexpected{std::move(next.error())};
                }
                *static_cast<Event *>(output) = std::move(*next);
                return status_ok();
            };
        }
        subscription_id id{0};
        {
            const std::lock_guard lock{mutex_};
            id = next_id_++;
            current->id = id;
            listeners_.push_back(std::move(current));
        }
        return id;
    }

    /// Remove one listener. An unknown id is a no-op; during a dispatch the
    /// listener is tombstoned immediately so later steps skip it.
    void unsubscribe(subscription_id id);

    /// Dispatch an `emit` event: every listener runs in order, failures
    /// aggregate in listener order and no exception escapes.
    template <contracts::contract_event Event>
    [[nodiscard]] auto dispatch_emit(const Event &event) -> status
        requires(contracts::event_traits<Event>::dispatch ==
                 dispatch_mode::emit)
    {
        return dispatch_status_erased(type_of<Event>(), dispatch_mode::emit,
                                      &event, false);
    }

    /// Dispatch a `decide` event. The first listener returning a non-empty
    /// decision wins; a listener returning an error result fails the call and
    /// stops the chain (fail-closed).
    template <contracts::contract_event Event>
    [[nodiscard]] auto dispatch_decide(const Event &event)
        -> result<contracts::event_decision>
        requires(contracts::event_traits<Event>::dispatch ==
                 dispatch_mode::decide)
    {
        return dispatch_decide_erased(type_of<Event>(), &event);
    }

    /// Dispatch an `around` event. `terminal` runs after the innermost
    /// listener that calls `next`; a listener that returns without calling
    /// `next` short-circuits the chain.
    template <contracts::contract_event Event>
    [[nodiscard]] auto
    dispatch_around(Event &event, const std::function<status()> &terminal = {})
        -> status
        requires(contracts::event_traits<Event>::dispatch ==
                 dispatch_mode::around)
    {
        return dispatch_around_erased(type_of<Event>(), &event, terminal);
    }

    /// Dispatch a `pipeline` event: each listener receives the previous
    /// listener's value and returns the next value; the final value is
    /// returned. A listener error stops the pipeline.
    template <contracts::contract_event Event>
    [[nodiscard]] auto dispatch_pipeline(const Event &event) -> result<Event>
        requires(contracts::event_traits<Event>::dispatch ==
                 dispatch_mode::pipeline)
    {
        Event output{event};
        auto called{dispatch_pipeline_erased(
            type_of<Event>(), &event, &output, sizeof(Event),
            [](void *destination, const void *source) {
                *static_cast<Event *>(destination) =
                    *static_cast<const Event *>(source);
            })};
        if (!called) {
            return std::unexpected{std::move(called.error())};
        }
        return output;
    }

    /// Dispatch a `parallel` event: read-only listeners run on the job pool
    /// and their results merge in listener order.
    template <contracts::contract_event Event>
    [[nodiscard]] auto dispatch_parallel(const Event &event) -> status
        requires(contracts::event_traits<Event>::dispatch ==
                 dispatch_mode::parallel)
    {
        return dispatch_status_erased(type_of<Event>(), dispatch_mode::parallel,
                                      &event, true);
    }

    void set_max_listeners_per_dispatch(std::size_t max) noexcept;
    void set_max_around_depth(std::size_t max) noexcept;
    void set_job_executor(refrain::core::jobs::executor *executor) noexcept;

    [[nodiscard]] auto listener_count(event_type type) const -> std::size_t;
    [[nodiscard]] auto subscribers() const -> std::size_t;

    void clear() noexcept;

  private:
    struct entry {
        subscription_id id{0};
        event_type type{0};
        dispatch_mode mode{dispatch_mode::emit};
        event_priority priority{event_priority::normal};
        std::string submod_id{};
        std::size_t declaration_index{0};
        std::atomic<bool> alive{true};
        std::function<status(const void *)> status_fn{};
        std::function<result<contracts::event_decision>(const void *)>
            decide_fn{};
        std::function<status(void *, const next_fn &)> around_fn{};
        std::function<status(const void *, void *)> pipeline_fn{};
    };

    [[nodiscard]] auto dispatch_status_erased(event_type type,
                                              dispatch_mode expected,
                                              const void *event, bool parallel)
        -> status;
    [[nodiscard]] auto dispatch_decide_erased(event_type type,
                                              const void *event)
        -> result<contracts::event_decision>;
    [[nodiscard]] auto
    dispatch_around_erased(event_type type, void *request,
                           const std::function<status()> &terminal) -> status;
    [[nodiscard]] auto
    dispatch_pipeline_erased(event_type type, const void *input, void *output,
                             std::size_t size,
                             void (*copy)(void *, const void *)) -> status;

    [[nodiscard]] auto snapshot(event_type type, dispatch_mode mode)
        -> std::vector<std::shared_ptr<entry>>;

    mutable std::mutex mutex_{};
    std::vector<std::shared_ptr<entry>> listeners_{};
    subscription_id next_id_{1};
    std::atomic<std::size_t> max_listeners_per_dispatch_{
        default_max_listeners_per_dispatch};
    std::atomic<std::size_t> max_around_depth_{default_max_around_depth};
    std::atomic<refrain::core::jobs::executor *> job_executor_{nullptr};
};

} // namespace refrain::core::events
