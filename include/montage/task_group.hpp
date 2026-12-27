// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/error.hpp>

#include <chrono>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace montage {

class task_context;
class task_group;
class task_operation;

namespace detail {
struct task_group_state;
struct task_record;
struct task_finish_access;
struct task_operation_state;
} // namespace detail

/// Default grace window for draining a task group before it is retired.
inline constexpr std::chrono::milliseconds default_task_drain_grace{5000};

/// Limits and drain window of one task group. The limits are enforced per
/// group, so a scope, an activation, or a connection can each carry its own
/// budget.
struct task_group_config {
    std::size_t max_outstanding_tasks{64};
    std::size_t max_buffered_bytes{1U << 20U};
    std::chrono::milliseconds drain_grace{default_task_drain_grace};
};

/// Outcome of stopping a task group. `timed_out` is true when outstanding
/// work did not finish inside the grace window; the group is retired in that
/// case and late completions are discarded.
struct task_group_report {
    bool drained{true};
    bool timed_out{false};
    /// Tasks still outstanding when the grace window expired; zero for a
    /// drained stop.
    std::size_t outstanding{0};
    std::optional<refrain::error> failure{};

    [[nodiscard]] auto ok() const noexcept -> bool { return drained; }
};

/// Awaitable returned by task-context operations. It is a single await point:
/// cancellation and generation retirement are observed when the operation
/// resumes.
class task_operation {
  public:
    task_operation() noexcept;
    task_operation(const task_operation &) = delete;
    auto operator=(const task_operation &) -> task_operation & = delete;
    task_operation(task_operation &&other) noexcept;
    auto operator=(task_operation &&other) noexcept -> task_operation &;
    ~task_operation();

    [[nodiscard]] auto await_ready() const noexcept -> bool;
    void await_suspend(std::coroutine_handle<> handle);
    [[nodiscard]] auto await_resume() -> refrain::status;

  private:
    friend class task_context;

    explicit task_operation(
        std::shared_ptr<detail::task_operation_state> state) noexcept;
    explicit task_operation(refrain::error_code failure) noexcept;

    std::shared_ptr<detail::task_operation_state> state_{};
    refrain::error_code failure_{refrain::error_code::success};
};

/// Execution context handed to one coroutine task. Every await point observes
/// both the cancellation source and the generation captured at spawn time.
class task_context {
  public:
    ~task_context();
    task_context(const task_context &) = delete;
    auto operator=(const task_context &) -> task_context & = delete;
    task_context(task_context &&) = delete;
    auto operator=(task_context &&) -> task_context & = delete;

    /// True once cancellation was requested for the current group generation.
    [[nodiscard]] auto cancelled() const noexcept -> bool;
    /// True when the generation captured at spawn is no longer current.
    [[nodiscard]] auto stale() const noexcept -> bool;
    /// Generation captured when the task was spawned.
    [[nodiscard]] auto generation() const noexcept -> std::uint64_t;
    /// Returns `stale` after generation retirement, `cancelled` after
    /// cancellation, otherwise success. Call this after crossing a call
    /// boundary that may outlive its provider generation.
    [[nodiscard]] auto validate() const -> refrain::status;

    /// Cooperative cancellation check and scheduling yield. A checkpoint
    /// resumes through the group executor so cancellation can be observed at
    /// every await point in a task.
    [[nodiscard]] auto checkpoint() -> task_operation;
    /// Suspends once and resumes on the group executor.
    [[nodiscard]] auto yield() -> task_operation;
    /// Suspends until the duration expires or the group is cancelled/retired.
    [[nodiscard]] auto sleep_for(std::chrono::milliseconds duration)
        -> task_operation;

    /// Buffered bytes currently charged to this task.
    [[nodiscard]] auto buffered_bytes() const noexcept -> std::size_t;
    /// Reserve buffered bytes against the group budget. Returns
    /// `limit_exceeded` without changing the budget when the reservation would
    /// exceed the limit.
    [[nodiscard]] auto reserve_bytes(std::size_t bytes) -> refrain::status;
    /// Release bytes previously reserved by this task.
    void release_bytes(std::size_t bytes) noexcept;

  private:
    friend class task_group;
    friend struct detail::task_finish_access;

    task_context(std::shared_ptr<detail::task_group_state> state,
                 std::uint64_t generation) noexcept;

    std::shared_ptr<detail::task_group_state> state_{};
    std::weak_ptr<detail::task_record> record_{};
    std::uint64_t generation_{0};
    std::size_t bytes_{0};
};

/// Coroutine result type spawned by a `task_group`. A task reports completion
/// through a `refrain::status` value; exceptions raised in the coroutine body
/// are converted into an `unknown` error value at the coroutine boundary.
class task {
  public:
    struct promise_type {
        promise_type() = default;
        promise_type(const promise_type &) = delete;
        auto operator=(const promise_type &) -> promise_type & = delete;
        ~promise_type();

        [[nodiscard]] auto get_return_object() noexcept -> task;
        [[nodiscard]] auto initial_suspend() noexcept -> std::suspend_always {
            return {};
        }
        [[nodiscard]] auto final_suspend() noexcept -> std::suspend_always {
            return {};
        }
        void return_value(refrain::status result) noexcept;
        void unhandled_exception() noexcept;

        std::shared_ptr<task_context> context_owner{};
        std::shared_ptr<detail::task_record> record{};
        std::shared_ptr<detail::task_group_state> state{};
        std::uint64_t generation{0};
        refrain::status result{refrain::status_ok()};
        std::function<void(refrain::status)> completion{};
    };

    task() noexcept = default;
    task(const task &) = delete;
    auto operator=(const task &) -> task & = delete;
    task(task &&other) noexcept;
    auto operator=(task &&other) noexcept -> task &;
    ~task();

  private:
    friend class task_group;
    friend struct detail::task_finish_access;

    explicit task(const std::coroutine_handle<promise_type> handle) noexcept;
    [[nodiscard]] auto promise() noexcept -> promise_type &;
    [[nodiscard]] auto release() noexcept
        -> std::coroutine_handle<promise_type>;

    std::coroutine_handle<promise_type> handle_{};
};

/// Owner of the cancellation source, executor/strand pair and accounting for
/// asynchronous work started on behalf of a scope, an activation or a
/// connection. Coroutine tasks are spawned only through `spawn()`; the tick
/// and packet dispatch paths never create a task implicitly. A task body must
/// suspend through task_context operations rather than block a strand worker.
/// Stopping retires the generation and destroys suspended frames
/// synchronously before returning, so late work cannot resume against
/// released scope state. A task that is still executing when the grace window
/// expires cannot be preempted: stop waits until it reaches an await point or
/// returns and its frame is finalized, while callers keep the owning scope
/// state alive. A blocking body therefore extends teardown past the grace
/// window; the grace bound covers suspended work. Non-reentrant stop also
/// waits for accepted completion callbacks to return, including when a
/// callback signals another group. A wait cycle between executing tasks or
/// callbacks signals without waiting and returns a non-final report so a later
/// non-reentrant caller can finish teardown. An accepted completion callback
/// that blocks permanently prevents non-reentrant cancel, retire or stop from
/// returning, just as a permanently blocking task body extends teardown.
class task_group {
  public:
    task_group() noexcept;
    explicit task_group(task_group_config config) noexcept;
    ~task_group();

    task_group(const task_group &) = delete;
    auto operator=(const task_group &) -> task_group & = delete;
    task_group(task_group &&) = delete;
    auto operator=(task_group &&) -> task_group & = delete;

    /// Replace the configured limits and drain grace. Existing tasks observe
    /// the new limits for later reservations; outstanding work is unchanged.
    void configure(task_group_config config) noexcept;
    [[nodiscard]] auto config() const noexcept -> task_group_config;

    /// Spawn one coroutine on the group's strand. `buffered_bytes` reserves
    /// buffered-byte capacity before the task starts. Rejected work returns
    /// `limit_exceeded`, `cancelled` or `invalid_argument` and never starts.
    [[nodiscard]] auto
    spawn(std::function<task(task_context &)> work,
          std::function<void(refrain::status)> completion = {},
          std::size_t buffered_bytes = 0) -> refrain::status;

    /// Signal cancellation to every task in this group without waiting for
    /// tasks. A non-reentrant caller waits for accepted completion callbacks
    /// to return before cancellation is published; no callback starts
    /// afterwards. A task body or callback signalling its own group publishes
    /// immediately without waiting for itself.
    void cancel() noexcept;
    /// Signal cancellation, wait at most the configured grace window for all
    /// tasks to finish, then retire the generation. A group that does not
    /// drain is reported as timed out and late completions are discarded.
    /// Suspended abandoned frames are destroyed synchronously before this
    /// returns. If a task is actively executing at the deadline, stop waits
    /// for it to reach an await point or return before its frame is finalized
    /// and before returning, so a blocking body extends teardown past grace.
    /// Calling stop from one of the group's own task bodies or completion
    /// callbacks retires immediately without waiting for the caller and does
    /// not cache a final report; a later non-reentrant stop still drains
    /// outstanding tasks and in-flight callbacks.
    [[nodiscard]] auto stop() noexcept -> task_group_report;
    /// Like `stop()` with an explicit grace window.
    [[nodiscard]] auto stop(std::chrono::milliseconds grace) noexcept
        -> task_group_report;

    /// Retire the current generation without waiting for tasks. A
    /// non-reentrant caller waits for an accepted completion callback in
    /// flight to return before retirement is published; a task body or
    /// callback signalling its own group does not wait for itself. In-flight
    /// tasks fail with `stale` at their next await point and their completions
    /// are discarded.
    void retire() noexcept;
    /// Open a fresh generation after a stop or retirement. Old tasks keep
    /// their captured generation and cannot mutate the new one.
    void reopen() noexcept;

    /// Drop the group's runtime state without cancelling, waiting or invoking
    /// callbacks. Used when an untrusted implementation is quarantined; any
    /// operation already holding the detached state finishes without touching
    /// the new group state.
    void abandon() noexcept;

    [[nodiscard]] auto cancelled() const noexcept -> bool;
    [[nodiscard]] auto active() const noexcept -> bool;
    [[nodiscard]] auto generation() const noexcept -> std::uint64_t;
    [[nodiscard]] auto outstanding_tasks() const noexcept -> std::size_t;
    [[nodiscard]] auto buffered_bytes() const noexcept -> std::size_t;

  private:
    std::shared_ptr<detail::task_group_state> state_{};
};

} // namespace montage
