// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <montage/task_group.hpp>

#include "task_group_internal.hpp"

#include <asio/error_code.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <memory>
#include <mutex>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace montage {
namespace detail {
namespace {

/// Identifies the group whose completion callback is executing on this
/// thread, so a callback may re-enter cancel/retire/stop without waiting on
/// itself.
thread_local const void *tls_callback_state{nullptr};
/// Identifies a stop() already in progress on this thread, preventing a
/// destructor run during synchronous timeout cleanup from deadlocking on a
/// repeated stop of the same group.
thread_local const void *tls_stop_owner{nullptr};
/// Identifies the task group whose coroutine is executing on this thread.
thread_local const void *tls_task_state{nullptr};

struct task_execution_scope {
    explicit task_execution_scope(const void *owner) noexcept
        : previous{std::exchange(tls_task_state, owner)} {}
    ~task_execution_scope() noexcept { tls_task_state = previous; }

    task_execution_scope(const task_execution_scope &) = delete;
    auto operator=(const task_execution_scope &)
        -> task_execution_scope & = delete;

  private:
    const void *previous;
};

/// Tracks synchronous cross-group waits made by executing tasks and completion
/// callbacks so two groups that signal each other cannot enter a wait cycle.
/// Edges stay acyclic; adding an edge that would close a cycle leaves the
/// caller to publish without waiting.
struct execution_wait_graph {
    struct edge {
        const void *from;
        const void *to;
        std::uint64_t token;
    };

    [[nodiscard]] auto reaches_locked(const void *start, const void *goal) const
        -> bool {
        if (start == nullptr) {
            return false;
        }
        if (start == goal) {
            return true;
        }
        for (const auto &entry : edges) {
            if (entry.from == start && reaches_locked(entry.to, goal)) {
                return true;
            }
        }
        return false;
    }

    std::mutex mutex{};
    std::vector<edge> edges{};
    std::uint64_t next_token{1};
};

[[nodiscard]] auto execution_wait_graph_state() -> execution_wait_graph & {
    static auto *instance = new execution_wait_graph();
    return *instance;
}

[[nodiscard]] auto execution_wait_enter(const void *from,
                                        const void *to) noexcept
    -> std::uint64_t {
    if (from == nullptr || to == nullptr || from == to) {
        return 0;
    }
    try {
        auto &graph = execution_wait_graph_state();
        const std::lock_guard lock{graph.mutex};
        if (graph.reaches_locked(to, from)) {
            return 0;
        }
        const auto token = graph.next_token++;
        graph.edges.push_back(execution_wait_graph::edge{from, to, token});
        return token;
    } catch (...) {
        // cleanup-only: a graph allocation failure skips the tracked wait so
        // execution cannot deadlock on an untracked wait cycle.
        return 0;
    }
}

void execution_wait_leave(std::uint64_t token) noexcept {
    if (token == 0) {
        return;
    }
    try {
        auto &graph = execution_wait_graph_state();
        const std::lock_guard lock{graph.mutex};
        const auto found{
            std::find_if(graph.edges.begin(), graph.edges.end(),
                         [token](const execution_wait_graph::edge &entry) {
                             return entry.token == token;
                         })};
        if (found != graph.edges.end()) {
            graph.edges.erase(found);
        }
    } catch (...) {
        // cleanup-only: a failed wait-graph cleanup cannot propagate from task
        // finalization.
    }
}

/// Group whose task body or completion callback is executing on this thread.
/// Completion callbacks take precedence when a callback runs from a task.
[[nodiscard]] auto active_wait_group() noexcept -> const void * {
    if (tls_callback_state != nullptr) {
        return tls_callback_state;
    }
    return tls_task_state;
}

enum class graph_wait_result : std::uint8_t {
    ready,
    waited,
    skipped,
};

template <typename Predicate>
[[nodiscard]] auto wait_for_with_graph(std::condition_variable &condition,
                                       std::unique_lock<std::mutex> &lock,
                                       Predicate ready, const void *target)
    -> graph_wait_result {
    if (ready()) {
        return graph_wait_result::ready;
    }
    const auto waiter = active_wait_group();
    if (waiter == nullptr) {
        condition.wait(lock, [&] { return ready(); });
        return graph_wait_result::waited;
    }
    const auto token = execution_wait_enter(waiter, target);
    if (token == 0) {
        return graph_wait_result::skipped;
    }
    try {
        condition.wait(lock, [&] { return ready(); });
    } catch (...) {
        execution_wait_leave(token);
        throw;
    }
    execution_wait_leave(token);
    return graph_wait_result::waited;
}

template <typename Predicate>
[[nodiscard]] auto
wait_until_with_graph(std::condition_variable &condition,
                      std::unique_lock<std::mutex> &lock,
                      const std::chrono::steady_clock::time_point &deadline,
                      Predicate ready, const void *target)
    -> graph_wait_result {
    if (ready()) {
        return graph_wait_result::ready;
    }
    const auto waiter = active_wait_group();
    if (waiter == nullptr) {
        condition.wait_until(lock, deadline, [&] { return ready(); });
        return graph_wait_result::waited;
    }
    const auto token = execution_wait_enter(waiter, target);
    if (token == 0) {
        return graph_wait_result::skipped;
    }
    try {
        condition.wait_until(lock, deadline, [&] { return ready(); });
    } catch (...) {
        execution_wait_leave(token);
        throw;
    }
    execution_wait_leave(token);
    return graph_wait_result::waited;
}

[[nodiscard]] auto status_error(refrain::error_code code,
                                std::string_view message) noexcept
    -> refrain::status {
    try {
        return std::unexpected{refrain::make_error(code, message)};
    } catch (...) {
        // boundary: keep a typed error value even if message allocation fails.
        return std::unexpected{refrain::error{code, {}}};
    }
}

void finish_task_accounting(const std::shared_ptr<task_record> &record,
                            refrain::status result,
                            std::function<void(refrain::status)> completion,
                            bool discard) noexcept {
    if (!record || !record->state) {
        return;
    }
    auto state = record->state;
    bool accepted{false};
    try {
        {
            const std::lock_guard lock{state->mutex};
            state->active_tasks.erase(record->id);
            if (state->outstanding > 0) {
                state->outstanding -= 1;
            }
            state->drain_cv.notify_all();
            accepted = !discard && static_cast<bool>(completion) &&
                       !state->callbacks_closing &&
                       !state->cancelled.load(std::memory_order_acquire) &&
                       !state->retired.load(std::memory_order_acquire) &&
                       record->generation ==
                           state->generation.load(std::memory_order_acquire);
            if (accepted) {
                state->callbacks_in_flight += 1;
            }
        }
        if (accepted) {
            const auto *previous = tls_callback_state;
            tls_callback_state = state.get();
            try {
                completion(std::move(result));
            } catch (...) {
                // boundary: a completion callback exception is contained at
                // the async boundary.
            }
            tls_callback_state = previous;
        }
    } catch (...) {
        // cleanup-only: accounting cleanup cannot propagate from a noexcept
        // task finalizer; the task already left active_tasks when possible.
    }
    if (accepted) {
        try {
            const std::lock_guard lock{state->mutex};
            if (state->callbacks_in_flight > 0) {
                state->callbacks_in_flight -= 1;
            }
            state->callback_cv.notify_all();
        } catch (...) {
            // cleanup-only: callback accounting cannot propagate from a
            // noexcept task finalizer.
        }
    }
}

/// Destroy a suspended or completed frame and finalize its accounting. When
/// `discard` is true the completion callback is skipped and its captures are
/// destroyed before return.
void destroy_and_finalize(const std::shared_ptr<task_record> &record,
                          std::coroutine_handle<task::promise_type> handle,
                          bool discard) noexcept {
    refrain::status result{refrain::status_ok()};
    std::function<void(refrain::status)> completion{};
    if (handle) {
        auto &promise = handle.promise();
        if (!discard) {
            try {
                result = std::move(promise.result);
            } catch (...) {
                // cleanup-only: a move failure keeps the default task result.
            }
            completion = std::move(record->completion);
        }
        promise.record.reset();
        promise.state.reset();
        promise.context_owner.reset();
        promise.completion = {};
        try {
            handle.destroy();
        } catch (...) {
            // cleanup-only: frame destruction cannot propagate out of task
            // finalization.
        }
    } else if (!discard) {
        completion = std::move(record->completion);
    }
    record->completion = {};
    record->context.reset();
    record->work = {};
    finish_task_accounting(record, std::move(result), std::move(completion),
                           discard);
}

void finish_task_without_frame(const std::shared_ptr<task_record> &record,
                               refrain::status result, bool discard) noexcept {
    if (!record) {
        return;
    }
    std::function<void(refrain::status)> completion{};
    if (!discard) {
        completion = std::move(record->completion);
    }
    record->completion = {};
    record->context.reset();
    record->work = {};
    finish_task_accounting(record, std::move(result), std::move(completion),
                           discard);
}

} // namespace

struct publication_outcome {
    std::vector<std::shared_ptr<task_operation_state>> waiting{};
    bool callbacks_skipped{false};
};

/// Publish cancellation and/or generation retirement after closing the
/// completion callback gate. Non-reentrant callers wait for accepted callbacks
/// without holding any mutex across callback execution.
[[nodiscard]] auto
publish_signal_flags(const std::shared_ptr<task_group_state> &state,
                     bool cancel, bool retire, bool wait_callbacks,
                     bool self_reentrant) noexcept -> publication_outcome {
    publication_outcome outcome{};
    if (!state) {
        return outcome;
    }
    bool owns_publication{false};
    bool publication_skipped{false};
    try {
        std::unique_lock lock{state->mutex};
        if (!self_reentrant) {
            const auto waited = wait_for_with_graph(
                state->publication_cv, lock,
                [&] { return !state->publication_in_progress; }, state.get());
            publication_skipped = waited == graph_wait_result::skipped;
        }
        owns_publication = !state->publication_in_progress;
        if (owns_publication) {
            state->publication_in_progress = true;
        }
        state->callbacks_closing = true;
        bool callbacks_skipped{self_reentrant};
        if (wait_callbacks && owns_publication && !self_reentrant &&
            state->callbacks_in_flight != 0) {
            const auto waited = wait_for_with_graph(
                state->callback_cv, lock,
                [&] { return state->callbacks_in_flight == 0; }, state.get());
            if (waited == graph_wait_result::skipped) {
                callbacks_skipped = true;
            }
        } else if (wait_callbacks && self_reentrant) {
            callbacks_skipped = true;
        }
        if (cancel) {
            state->cancelled.store(true, std::memory_order_release);
        }
        if (retire) {
            const auto current =
                state->generation.load(std::memory_order_relaxed);
            state->retired.store(true, std::memory_order_release);
            state->generation.store(current + 1, std::memory_order_release);
        }
        outcome.callbacks_skipped = publication_skipped || callbacks_skipped ||
                                    state->callbacks_in_flight != 0;
        try {
            outcome.waiting.reserve(state->waiters.size());
            for (auto &weak : state->waiters) {
                if (auto operation = weak.lock()) {
                    outcome.waiting.push_back(std::move(operation));
                }
            }
        } catch (...) {
            // cleanup-only: a waiter snapshot failure wakes none this pass;
            // callers still observe cancellation at their next checkpoint.
        }
        state->waiters.clear();
        if (owns_publication) {
            state->publication_in_progress = false;
            state->publication_cv.notify_all();
            owns_publication = false;
        }
        return outcome;
    } catch (...) {
        // cleanup-only: release publication ownership so later waiters do not
        // hang after a lock or condition-variable failure.
        if (owns_publication) {
            try {
                const std::lock_guard lock{state->mutex};
                state->publication_in_progress = false;
                state->publication_cv.notify_all();
            } catch (...) {
                // cleanup-only: an unrecoverable mutex failure cannot be
                // repaired from this noexcept notification path.
            }
        }
        return outcome;
    }
}

task_runtime::task_runtime() {
    constexpr std::size_t worker_count{2};
    try {
        threads.reserve(worker_count);
        for (std::size_t index{0}; index < worker_count; ++index) {
            threads.emplace_back([this] {
                for (;;) {
                    try {
                        (void)context.run();
                        break;
                    } catch (...) {
                        // boundary: one handler exception must not stop the
                        // shared runtime loop.
                    }
                }
            });
        }
    } catch (...) {
        // Thread creation or allocation failed: stop and join every thread
        // already started so no joinable std::thread reaches its destructor.
        work.reset();
        context.stop();
        for (auto &thread : threads) {
            if (thread.joinable()) {
                try {
                    thread.join();
                } catch (...) {
                    // cleanup-only: a failed join cannot leave a joinable
                    // thread object behind during startup rollback.
                    std::terminate();
                }
            }
        }
        threads.clear();
        throw;
    }
}

task_runtime::~task_runtime() {
    work.reset();
    context.stop();
    for (auto &thread : threads) {
        if (thread.joinable()) {
            try {
                thread.join();
            } catch (...) {
                // cleanup-only: teardown cannot leave a worker referencing
                // destroyed runtime state.
                std::terminate();
            }
        }
    }
}

auto shared_task_runtime() -> std::shared_ptr<task_runtime> {
    try {
        // Process-lifetime service: never destroyed from a worker thread,
        // which would otherwise try to join itself during teardown.
        static auto *init_mutex = new std::mutex();
        static auto *holder = new std::shared_ptr<task_runtime>();
        const std::lock_guard lock{*init_mutex};
        if (!*holder) {
            *holder = std::make_shared<task_runtime>();
        }
        return *holder;
    } catch (...) {
        // boundary: worker startup failure reports an unavailable runtime so
        // spawn returns a typed error value instead of terminating.
        return {};
    }
}

task_group_state::task_group_state(task_group_config initial) noexcept
    : config{initial}, created{std::chrono::steady_clock::now()} {}

task_group_state::~task_group_state() = default;

auto task_group_state::ensure_executor() -> std::shared_ptr<task_strand_type> {
    auto runtime_snapshot = shared_task_runtime();
    if (!runtime_snapshot) {
        return {};
    }
    const std::lock_guard lock{executor_mutex};
    if (runtime == nullptr) {
        runtime = std::move(runtime_snapshot);
    }
    if (strand == nullptr) {
        strand =
            std::make_shared<task_strand_type>(runtime->context.get_executor());
    }
    return strand;
}

auto task_group_state::lock_strand() const
    -> std::shared_ptr<task_strand_type> {
    try {
        const std::lock_guard lock{executor_mutex};
        return strand;
    } catch (...) {
        // cleanup-only: an unavailable executor reports an empty strand handle.
        return {};
    }
}

auto task_group_state::lock_runtime() const -> std::shared_ptr<task_runtime> {
    try {
        const std::lock_guard lock{executor_mutex};
        return runtime;
    } catch (...) {
        // cleanup-only: an unavailable executor reports an empty runtime
        // handle.
        return {};
    }
}

auto task_group_state::validate(std::uint64_t captured) const
    -> refrain::status {
    if (captured != generation.load(std::memory_order_acquire) ||
        retired.load(std::memory_order_acquire)) {
        return status_error(refrain::error_code::stale,
                            "montage: async task generation is stale");
    }
    if (cancelled.load(std::memory_order_acquire)) {
        return status_error(refrain::error_code::cancelled,
                            "montage: async task was cancelled");
    }
    return refrain::status_ok();
}

void task_group_state::wake_waiters(
    const std::vector<std::shared_ptr<task_operation_state>>
        &waiting) noexcept {
    for (const auto &operation : waiting) {
        if (operation) {
            operation->trigger();
        }
    }
}

void task_group_state::compact_waiters_locked() {
    waiters.erase(
        std::remove_if(waiters.begin(), waiters.end(),
                       [](const std::weak_ptr<task_operation_state> &weak) {
                           return weak.expired();
                       }),
        waiters.end());
}

void after_task_resume(const std::shared_ptr<task_record> &record) noexcept {
    if (!record || !record->state) {
        return;
    }
    auto state = record->state;
    bool finalize{false};
    bool discard{false};
    std::coroutine_handle<task::promise_type> handle{};
    try {
        const std::lock_guard lock{state->frame_mutex};
        record->executing = false;
        if (record->finalized) {
            return;
        }
        if (record->abandoned ||
            state->abandon_through.load(std::memory_order_acquire) >=
                record->generation) {
            record->finalized = true;
            record->abandoned = true;
            handle = record->handle;
            record->handle = {};
            finalize = true;
            discard = true;
        } else if (record->handle && record->handle.done()) {
            record->finalized = true;
            handle = record->handle;
            record->handle = {};
            finalize = true;
        } else {
            return;
        }
    } catch (...) {
        // cleanup-only: a lock failure cannot lose the task frame silently;
        // the record remains executing until teardown.
        return;
    }
    if (finalize) {
        // The frame is suspended or completed and no longer executing, so its
        // destruction (including remaining frame-local destructors) is safe
        // here. A stop that abandoned this generation waits for the resulting
        // accounting decrement before releasing scope state.
        destroy_and_finalize(record, handle, discard);
    }
}

void spawn_task_record(const std::shared_ptr<task_record> &record,
                       std::function<task(task_context &)> work) noexcept {
    if (!record || !record->state) {
        return;
    }
    auto state = record->state;
    bool no_frame{false};
    bool abandoned{false};
    bool invocation_failed{false};
    std::coroutine_handle<task::promise_type> handle{};
    try {
        const std::lock_guard lock{state->frame_mutex};
        if (record->finalized || record->abandoned) {
            return;
        }
        if (state->abandon_through.load(std::memory_order_acquire) >=
            record->generation) {
            record->finalized = true;
            record->abandoned = true;
            abandoned = true;
            no_frame = true;
        } else {
            record->work = std::move(work);
            try {
                task created = record->work(*record->context);
                auto released = task_finish_access::release(created);
                if (!released) {
                    record->finalized = true;
                    record->abandoned = true;
                    no_frame = true;
                } else {
                    record->handle = released;
                    auto &promise = released.promise();
                    promise.record = record;
                    promise.state = state;
                    promise.generation = record->generation;
                    promise.context_owner = record->context;
                    record->executing = true;
                    handle = released;
                }
            } catch (...) {
                // boundary: a coroutine allocation or work-call failure is
                // reported as a typed task result without propagating.
                record->finalized = true;
                record->abandoned = true;
                no_frame = true;
                invocation_failed = true;
            }
        }
    } catch (...) {
        // cleanup-only: a lock failure cannot start the task; teardown accounts
        // it from the active table.
        return;
    }
    if (no_frame) {
        refrain::status result{refrain::status_ok()};
        if (invocation_failed) {
            try {
                result = std::unexpected{refrain::make_error(
                    refrain::error_code::unknown,
                    "montage: async task invocation threw an exception")};
            } catch (...) {
                // cleanup-only: a message allocation failure keeps the default
                // status on the discarded task.
            }
        }
        finish_task_without_frame(record, std::move(result), abandoned);
        return;
    }
    if (!handle) {
        return;
    }
    {
        task_execution_scope execution{state.get()};
        try {
            handle.resume();
        } catch (...) {
            // boundary: coroutine exceptions are converted in the promise
            // boundary; this fallback only prevents propagation from the
            // strand handler.
        }
        after_task_resume(record);
    }
}

void abandon_tasks_synchronously(
    const std::shared_ptr<task_group_state> &state) noexcept {
    if (!state) {
        return;
    }
    std::unordered_map<std::uint64_t, std::shared_ptr<task_record>> records{};
    try {
        const std::lock_guard lock{state->mutex};
        // Swap the active table without allocating so a failure cannot strand
        // suspended frames and leave a later stop wait hanging. No new task
        // can register after cancellation/retirement is published.
        records.swap(state->active_tasks);
    } catch (...) {
        // cleanup-only: a lock failure skips the sweep; the stop wait still
        // observes outstanding tasks rather than releasing them early.
        return;
    }
    for (const auto &[id, record] : records) {
        static_cast<void>(id);
        if (!record) {
            continue;
        }
        std::coroutine_handle<task::promise_type> handle{};
        bool destroy_now{false};
        bool no_frame{false};
        try {
            const std::lock_guard lock{state->frame_mutex};
            if (record->finalized) {
                continue;
            }
            if (record->executing) {
                // Actively running: the frame and its local destructors cannot
                // be destroyed concurrently. The resume wrapper destroys the
                // frame once the body yields or returns, while stop keeps the
                // owning scope state alive.
                record->abandoned = true;
                continue;
            }
            record->finalized = true;
            record->abandoned = true;
            if (record->handle) {
                handle = record->handle;
                record->handle = {};
                destroy_now = true;
            } else {
                no_frame = true;
            }
        } catch (...) {
            // cleanup-only: a lock failure skips this record for later
            // abandoned-frame accounting.
            continue;
        }
        if (destroy_now) {
            // Runs every frame-local destructor on the stopping thread before
            // stop() returns and before scope effects are released.
            destroy_and_finalize(record, handle, true);
        } else if (no_frame) {
            finish_task_without_frame(record, refrain::status_ok(), true);
        }
    }
}

void task_operation_state::trigger() noexcept {
    bool expected{false};
    if (!triggered.compare_exchange_strong(expected, true,
                                           std::memory_order_acq_rel)) {
        return;
    }
    auto state = group;
    if (!state) {
        return;
    }
    auto strand = state->lock_strand();
    if (!strand) {
        return;
    }
    try {
        auto self = shared_from_this();
        asio::post(*strand, [self] { self->resume_on_strand(); });
    } catch (...) {
        // cleanup-only: a failed resume post leaves the drain timeout as the
        // bound.
    }
}

void task_operation_state::detach() noexcept {
    try {
        const std::lock_guard lock{timer_mutex};
        if (timer != nullptr) {
            try {
                (void)timer->cancel();
            } catch (...) {
                // cleanup-only: timer cancellation cannot fail a detached
                // coroutine frame.
            }
            timer.reset();
        }
    } catch (...) {
        // cleanup-only: timer teardown cannot propagate from a coroutine
        // frame destructor.
    }
}

void task_operation_state::resume_on_strand() noexcept {
    auto record_snapshot = record.lock();
    if (!record_snapshot || !record_snapshot->state) {
        return;
    }
    auto state = record_snapshot->state;
    std::coroutine_handle<task::promise_type> suspended_handle{};
    try {
        const std::lock_guard lock{state->frame_mutex};
        if (record_snapshot->finalized || record_snapshot->abandoned ||
            record_snapshot->executing || !record_snapshot->handle) {
            return;
        }
        if (state->abandon_through.load(std::memory_order_acquire) >=
            record_snapshot->generation) {
            return;
        }
        // Only inspect or reset the timer after the record is known to be
        // live. A finalized frame may already have destroyed its operation and
        // detached the timer on the stopping thread.
        try {
            const std::lock_guard timer_lock{timer_mutex};
            if (timer != nullptr) {
                try {
                    (void)timer->cancel();
                } catch (...) {
                    // cleanup-only: timer cancellation cannot fail a resuming
                    // coroutine frame.
                }
                timer.reset();
            }
        } catch (...) {
            // cleanup-only: timer cleanup failure cannot block resuming a live
            // coroutine frame.
        }
        record_snapshot->executing = true;
        suspended_handle = record_snapshot->handle;
    } catch (...) {
        // cleanup-only: a lock failure leaves the task suspended for teardown.
        return;
    }
    {
        task_execution_scope execution{state.get()};
        try {
            suspended_handle.resume();
        } catch (...) {
            // boundary: coroutine exceptions are converted in the promise
            // boundary; this fallback only prevents propagation from the
            // strand handler.
        }
        after_task_resume(record_snapshot);
    }
}

} // namespace detail

namespace {

auto take_waiters_locked(detail::task_group_state &state)
    -> std::vector<std::shared_ptr<detail::task_operation_state>> {
    std::vector<std::shared_ptr<detail::task_operation_state>> out{};
    for (auto &weak : state.waiters) {
        if (auto operation = weak.lock()) {
            out.push_back(std::move(operation));
        }
    }
    state.waiters.clear();
    return out;
}

[[nodiscard]] auto non_final_stop_report(std::size_t outstanding) noexcept
    -> task_group_report {
    task_group_report report{};
    report.drained = false;
    report.timed_out = true;
    report.outstanding = outstanding;
    try {
        report.failure = refrain::make_error(
            refrain::error_code::timeout,
            "montage: async stop returned before work finished");
    } catch (...) {
        // cleanup-only: a message allocation failure keeps the terse report.
        report.failure.reset();
    }
    return report;
}

} // namespace

task::task(const std::coroutine_handle<promise_type> handle) noexcept
    : handle_{handle} {}

task::task(task &&other) noexcept : handle_{std::exchange(other.handle_, {})} {}

auto task::operator=(task &&other) noexcept -> task & {
    if (this != &other) {
        if (handle_) {
            try {
                handle_.destroy();
            } catch (...) {
                // cleanup-only: task assignment cannot propagate frame
                // destruction failure.
            }
        }
        handle_ = std::exchange(other.handle_, {});
    }
    return *this;
}

task::~task() {
    if (handle_) {
        try {
            handle_.destroy();
        } catch (...) {
            // cleanup-only: destructor cannot propagate frame destruction
            // failure.
        }
    }
}

auto task::promise() noexcept -> promise_type & { return handle_.promise(); }

auto task::release() noexcept -> std::coroutine_handle<promise_type> {
    return std::exchange(handle_, {});
}

task::promise_type::~promise_type() = default;

auto task::promise_type::get_return_object() noexcept -> task {
    return task{std::coroutine_handle<promise_type>::from_promise(*this)};
}

void task::promise_type::return_value(refrain::status value) noexcept {
    try {
        result = std::move(value);
    } catch (...) {
        // boundary: a result move failure keeps the default error-free task
        // result.
    }
}

void task::promise_type::unhandled_exception() noexcept {
    try {
        result = std::unexpected{
            refrain::make_error(refrain::error_code::unknown,
                                "montage: async task threw an exception")};
    } catch (...) {
        // boundary: allocation failure while recording the exception keeps the
        // default result without propagating.
    }
}

task_operation::task_operation() noexcept = default;

task_operation::task_operation(
    std::shared_ptr<detail::task_operation_state> state) noexcept
    : state_{std::move(state)} {}

task_operation::task_operation(refrain::error_code failure) noexcept
    : failure_{failure} {}

task_operation::task_operation(task_operation &&other) noexcept
    : state_{std::move(other.state_)},
      failure_{std::exchange(other.failure_, refrain::error_code::success)} {}

auto task_operation::operator=(task_operation &&other) noexcept
    -> task_operation & {
    if (this != &other) {
        if (state_) {
            state_->detach();
        }
        state_ = std::move(other.state_);
        failure_ = std::exchange(other.failure_, refrain::error_code::success);
    }
    return *this;
}

task_operation::~task_operation() {
    if (state_) {
        state_->detach();
    }
}

auto task_operation::await_ready() const noexcept -> bool {
    return state_ == nullptr;
}

void task_operation::await_suspend(std::coroutine_handle<>) {
    if (!state_) {
        return;
    }
    auto operation = state_;
    auto state = operation->group;
    if (!state) {
        operation->trigger();
        return;
    }
    bool immediate{false};
    {
        const std::lock_guard lock{state->mutex};
        state->waiters.push_back(operation);
        if (state->waiters.size() > 128) {
            state->compact_waiters_locked();
        }
        immediate = state->cancelled.load(std::memory_order_acquire) ||
                    state->retired.load(std::memory_order_acquire) ||
                    state->generation.load(std::memory_order_acquire) !=
                        operation->generation ||
                    state->abandon_through.load(std::memory_order_acquire) >=
                        operation->generation;
    }
    if (operation->wait_kind == detail::task_operation_state::kind::sleep &&
        !immediate && operation->duration.count() > 0) {
        try {
            auto runtime = state->lock_runtime();
            auto strand = state->lock_strand();
            if (runtime && strand) {
                auto timer = std::make_unique<asio::steady_timer>(
                    runtime->context, operation->duration);
                auto self = operation;
                timer->async_wait(asio::bind_executor(
                    *strand,
                    [self](const asio::error_code &) { self->trigger(); }));
                const std::lock_guard lock{operation->timer_mutex};
                operation->timer = std::move(timer);
                return;
            }
        } catch (...) {
            // cleanup-only: a timer setup failure falls back to an immediate
            // resume.
            try {
                const std::lock_guard lock{operation->timer_mutex};
                operation->timer.reset();
            } catch (...) {
                // cleanup-only: timer reset failure cannot escape
                // await_suspend.
            }
        }
    }
    operation->trigger();
}

auto task_operation::await_resume() -> refrain::status {
    if (failure_ != refrain::error_code::success) {
        return detail::status_error(
            failure_, failure_ == refrain::error_code::out_of_memory
                          ? "montage: could not allocate async task operation"
                          : "montage: async task operation failed");
    }
    if (!state_) {
        return detail::status_error(refrain::error_code::invalid_argument,
                                    "montage: empty async task operation");
    }
    const auto state = state_;
    if (!state->group) {
        return detail::status_error(
            refrain::error_code::stale,
            "montage: async task operation has no task group");
    }
    return state->group->validate(state->generation);
}

task_context::task_context(std::shared_ptr<detail::task_group_state> state,
                           std::uint64_t generation) noexcept
    : state_{std::move(state)}, generation_{generation} {}

task_context::~task_context() {
    if (state_ && bytes_ > 0) {
        try {
            const std::lock_guard lock{state_->mutex};
            if (state_->buffered_bytes >= bytes_) {
                state_->buffered_bytes -= bytes_;
            } else {
                state_->buffered_bytes = 0;
            }
        } catch (...) {
            // cleanup-only: byte release cannot propagate from a noexcept
            // destructor.
        }
        bytes_ = 0;
    }
}

auto task_context::cancelled() const noexcept -> bool {
    if (!state_) {
        return true;
    }
    return state_->cancelled.load(std::memory_order_acquire) ||
           state_->retired.load(std::memory_order_acquire) ||
           generation_ != state_->generation.load(std::memory_order_acquire);
}

auto task_context::stale() const noexcept -> bool {
    if (!state_) {
        return true;
    }
    return state_->retired.load(std::memory_order_acquire) ||
           generation_ != state_->generation.load(std::memory_order_acquire);
}

auto task_context::generation() const noexcept -> std::uint64_t {
    return generation_;
}

auto task_context::validate() const -> refrain::status {
    if (!state_) {
        return detail::status_error(refrain::error_code::stale,
                                    "montage: async task has no task group");
    }
    return state_->validate(generation_);
}

auto task_context::checkpoint() -> task_operation {
    if (!state_) {
        return task_operation{};
    }
    try {
        auto operation = std::make_shared<detail::task_operation_state>();
        operation->group = state_;
        operation->record = record_;
        operation->generation = generation_;
        operation->wait_kind = detail::task_operation_state::kind::checkpoint;
        return task_operation{std::move(operation)};
    } catch (...) {
        // boundary: allocation failure is carried without further allocation
        // so await_resume reports a typed out_of_memory value.
        return task_operation{refrain::error_code::out_of_memory};
    }
}

auto task_context::yield() -> task_operation { return checkpoint(); }

auto task_context::sleep_for(std::chrono::milliseconds duration)
    -> task_operation {
    if (!state_) {
        return task_operation{};
    }
    try {
        auto operation = std::make_shared<detail::task_operation_state>();
        operation->group = state_;
        operation->record = record_;
        operation->generation = generation_;
        operation->wait_kind = detail::task_operation_state::kind::sleep;
        operation->duration = duration > std::chrono::milliseconds::zero()
                                  ? duration
                                  : std::chrono::steady_clock::duration::zero();
        return task_operation{std::move(operation)};
    } catch (...) {
        // boundary: allocation failure is carried without further allocation
        // so await_resume reports a typed out_of_memory value.
        return task_operation{refrain::error_code::out_of_memory};
    }
}

auto task_context::buffered_bytes() const noexcept -> std::size_t {
    return bytes_;
}

auto task_context::reserve_bytes(std::size_t bytes) -> refrain::status {
    if (bytes == 0) {
        return refrain::status_ok();
    }
    if (!state_) {
        return detail::status_error(refrain::error_code::not_initialized,
                                    "montage: async task has no task group");
    }
    try {
        const std::lock_guard lock{state_->mutex};
        const auto limit = state_->config.max_buffered_bytes;
        if (bytes > limit || state_->buffered_bytes > limit - bytes) {
            return detail::status_error(
                refrain::error_code::limit_exceeded,
                "montage: buffered byte reservation exceeds the group limit");
        }
        state_->buffered_bytes += bytes;
        bytes_ += bytes;
        return refrain::status_ok();
    } catch (...) {
        // boundary: a lock failure becomes a typed error value instead of
        // propagating out of reserve_bytes.
        return detail::status_error(
            refrain::error_code::unknown,
            "montage: could not reserve buffered bytes");
    }
}

void task_context::release_bytes(std::size_t bytes) noexcept {
    if (bytes > bytes_) {
        bytes = bytes_;
    }
    if (bytes == 0) {
        return;
    }
    bytes_ -= bytes;
    if (!state_) {
        return;
    }
    try {
        const std::lock_guard lock{state_->mutex};
        if (state_->buffered_bytes >= bytes) {
            state_->buffered_bytes -= bytes;
        } else {
            state_->buffered_bytes = 0;
        }
    } catch (...) {
        // cleanup-only: byte release cannot propagate from a noexcept method.
    }
}

task_group::task_group() noexcept : task_group(task_group_config{}) {}

task_group::task_group(task_group_config config) noexcept {
    try {
        state_ = std::make_shared<detail::task_group_state>(config);
    } catch (...) {
        // boundary: allocation failure leaves the group uninitialized for spawn
        // to report.
        state_.reset();
    }
}

task_group::~task_group() {
    if (state_) {
        try {
            (void)stop();
        } catch (...) {
            // cleanup-only: destructor stop cannot propagate to the caller.
        }
    }
}

void task_group::abandon() noexcept { state_.reset(); }

void task_group::configure(task_group_config config) noexcept {
    if (!state_) {
        return;
    }
    try {
        const std::lock_guard lock{state_->mutex};
        state_->config = config;
    } catch (...) {
        // cleanup-only: configure cannot propagate a lock failure from a
        // noexcept setter.
    }
}

auto task_group::config() const noexcept -> task_group_config {
    if (!state_) {
        return task_group_config{};
    }
    try {
        const std::lock_guard lock{state_->mutex};
        return state_->config;
    } catch (...) {
        // cleanup-only: a config snapshot lock failure reports the default
        // configuration.
        return task_group_config{};
    }
}

auto task_group::spawn(std::function<task(task_context &)> work,
                       std::function<void(refrain::status)> completion,
                       std::size_t buffered_bytes) -> refrain::status {
    const auto failure =
        [](refrain::error_code code,
           std::string_view message) noexcept -> refrain::status {
        try {
            return std::unexpected{refrain::make_error(code, message)};
        } catch (...) {
            // boundary: keep a typed error value even if message allocation
            // fails.
            return std::unexpected{refrain::error{code, {}}};
        }
    };
    try {
        if (!state_) {
            return failure(refrain::error_code::out_of_memory,
                           "montage: async task group is not initialized");
        }
        if (!work) {
            return failure(refrain::error_code::invalid_argument,
                           "montage: async task work function is empty");
        }
        auto state = state_;
        auto strand = state->ensure_executor();
        if (!strand) {
            return failure(refrain::error_code::out_of_memory,
                           "montage: async task executor is unavailable");
        }
        auto context =
            std::shared_ptr<task_context>(new task_context(state, 0));
        auto record = std::make_shared<detail::task_record>();
        std::uint64_t id{0};
        {
            const std::lock_guard lock{state->mutex};
            if (state->cancelled.load(std::memory_order_acquire) ||
                state->retired.load(std::memory_order_acquire)) {
                return failure(refrain::error_code::cancelled,
                               "montage: async task group no longer accepts "
                               "work");
            }
            const auto max_tasks = state->config.max_outstanding_tasks;
            if (state->outstanding >= max_tasks) {
                return failure(refrain::error_code::limit_exceeded,
                               "montage: outstanding async tasks reached the "
                               "group limit");
            }
            const auto max_bytes = state->config.max_buffered_bytes;
            if (buffered_bytes > max_bytes ||
                state->buffered_bytes > max_bytes - buffered_bytes) {
                return failure(refrain::error_code::limit_exceeded,
                               "montage: buffered bytes exceed the group "
                               "limit");
            }
            const auto generation =
                state->generation.load(std::memory_order_acquire);
            context->generation_ = generation;
            context->bytes_ = buffered_bytes;
            context->record_ = record;
            state->outstanding += 1;
            state->buffered_bytes += buffered_bytes;
            id = state->next_task_id++;
            record->id = id;
            record->state = state;
            record->context = context;
            record->completion = std::move(completion);
            record->generation = generation;
            try {
                state->active_tasks.emplace(id, record);
            } catch (...) {
                if (state->outstanding > 0) {
                    state->outstanding -= 1;
                }
                if (state->buffered_bytes >= buffered_bytes) {
                    state->buffered_bytes -= buffered_bytes;
                }
                context->bytes_ = 0;
                context->record_.reset();
                throw;
            }
        }
        try {
            auto handler = [record, call = std::move(work)]() mutable {
                detail::spawn_task_record(record, std::move(call));
            };
            asio::post(*strand, std::move(handler));
        } catch (...) {
            {
                const std::lock_guard lock{state->mutex};
                state->active_tasks.erase(id);
                if (state->outstanding > 0) {
                    state->outstanding -= 1;
                }
                if (state->buffered_bytes >= buffered_bytes) {
                    state->buffered_bytes -= buffered_bytes;
                }
                state->drain_cv.notify_all();
            }
            context->bytes_ = 0;
            context->record_.reset();
            record->context.reset();
            throw;
        }
        return refrain::status_ok();
    } catch (const std::bad_alloc &) {
        return failure(refrain::error_code::out_of_memory,
                       "montage: could not allocate async task state");
    } catch (const std::exception &) {
        return failure(refrain::error_code::unknown,
                       "montage: could not start async task");
    } catch (...) {
        // boundary: unknown startup failures become a typed status value.
        return failure(refrain::error_code::unknown,
                       "montage: could not start async task");
    }
}

void task_group::cancel() noexcept {
    if (!state_) {
        return;
    }
    auto state = state_;
    try {
        const bool self_reentrant = detail::tls_callback_state == state.get() ||
                                    detail::tls_task_state == state.get();
        auto outcome = detail::publish_signal_flags(state, true, false, true,
                                                    self_reentrant);
        state->wake_waiters(outcome.waiting);
    } catch (...) {
        // cleanup-only: cancel cannot propagate a lock failure from a noexcept
        // signal.
    }
}

auto task_group::stop() noexcept -> task_group_report {
    return stop(config().drain_grace);
}

auto task_group::stop(std::chrono::milliseconds grace) noexcept
    -> task_group_report {
    task_group_report report{};
    if (!state_) {
        return report;
    }
    auto state = state_;
    try {
        if (detail::tls_stop_owner == state.get()) {
            // Re-entered from a destructor during synchronous timeout cleanup.
            // The outer stop owns the outcome; report the current state without
            // waiting on itself.
            try {
                const std::lock_guard lock{state->mutex};
                if (state->stop_report.has_value()) {
                    return *state->stop_report;
                }
                const auto outstanding = state->outstanding;
                if (outstanding == 0 && state->callbacks_in_flight == 0) {
                    return report;
                }
                return non_final_stop_report(outstanding);
            } catch (...) {
                // cleanup-only: reentrant stop cannot propagate a lock failure.
                return non_final_stop_report(0);
            }
        }

        const auto stop_without_waiting = [&]() -> task_group_report {
            std::vector<std::shared_ptr<detail::task_operation_state>>
                waiting{};
            bool timed_out{false};
            std::size_t remaining{0};
            {
                std::unique_lock lock{state->mutex};
                if (state->stop_report.has_value()) {
                    return *state->stop_report;
                }
                state->cancelled.store(true, std::memory_order_release);
                state->callbacks_closing = true;
                if (state->stop_in_progress || state->publication_in_progress) {
                    remaining = state->outstanding;
                    timed_out =
                        remaining != 0 || state->callbacks_in_flight != 0;
                    try {
                        waiting = take_waiters_locked(*state);
                    } catch (...) {
                        // cleanup-only: a waiter snapshot failure wakes none
                        // this pass.
                    }
                } else {
                    state->publication_in_progress = true;
                    const auto old_generation =
                        state->generation.load(std::memory_order_relaxed);
                    state->retired.store(true, std::memory_order_release);
                    state->generation.store(old_generation + 1,
                                            std::memory_order_release);
                    remaining = state->outstanding;
                    timed_out =
                        remaining != 0 || state->callbacks_in_flight != 0;
                    if (timed_out) {
                        const auto abandoned = state->abandon_through.load(
                            std::memory_order_relaxed);
                        if (abandoned < old_generation) {
                            state->abandon_through.store(
                                old_generation, std::memory_order_release);
                        }
                    }
                    try {
                        waiting = take_waiters_locked(*state);
                    } catch (...) {
                        // cleanup-only: a waiter snapshot failure wakes none
                        // this pass.
                    }
                    state->publication_in_progress = false;
                    state->publication_cv.notify_all();
                }
            }
            state->wake_waiters(waiting);
            if (timed_out) {
                detail::abandon_tasks_synchronously(state);
            }
            if (!timed_out) {
                return report;
            }
            return non_final_stop_report(remaining);
        };

        const bool own_callback = detail::tls_callback_state == state.get();
        const bool own_task = detail::tls_task_state == state.get();
        if (own_callback || own_task) {
            // A task body or completion callback cannot wait for itself. Signal
            // cancellation and retirement immediately, destroy suspended
            // frames synchronously, and return a non-final report without
            // caching it: a later non-reentrant stop still has to drain.
            return stop_without_waiting();
        }

        const auto *waiting_group = detail::active_wait_group();
        const bool cross_group =
            waiting_group != nullptr && waiting_group != state.get();

        // Non-reentrant stop: elect one owner and wait for an earlier owner's
        // final report. A cross-group callback or task must not block behind an
        // owner or publication that may itself be waiting on that callback.
        bool owner{false};
        bool nonblocking{false};
        {
            std::unique_lock lock{state->mutex};
            for (;;) {
                if (state->stop_report.has_value()) {
                    return *state->stop_report;
                }
                if (!state->stop_in_progress) {
                    if (cross_group && state->publication_in_progress) {
                        nonblocking = true;
                    } else {
                        state->stop_in_progress = true;
                        owner = true;
                    }
                    break;
                }
                if (cross_group) {
                    nonblocking = true;
                    break;
                }
                state->drain_cv.wait(lock, [&] {
                    return state->stop_report.has_value() ||
                           !state->stop_in_progress;
                });
            }
        }
        if (nonblocking) {
            return stop_without_waiting();
        }
        if (!owner) {
            return report;
        }

        detail::tls_stop_owner = state.get();

        auto publication =
            detail::publish_signal_flags(state, true, false, true, false);
        state->wake_waiters(publication.waiting);
        if (publication.callbacks_skipped) {
            // A wait cycle or allocation failure in the wait graph makes
            // waiting impossible without deadlock. Publish retirement without
            // caching a final report so a later caller can finish teardown.
            auto retirement =
                detail::publish_signal_flags(state, false, true, false, false);
            state->wake_waiters(retirement.waiting);
            std::size_t remaining{0};
            {
                const std::lock_guard lock{state->mutex};
                remaining = state->outstanding;
            }
            detail::abandon_tasks_synchronously(state);
            {
                const std::lock_guard lock{state->mutex};
                state->stop_in_progress = false;
                state->drain_cv.notify_all();
                state->publication_cv.notify_all();
            }
            detail::tls_stop_owner = nullptr;
            return non_final_stop_report(remaining);
        }

        bool timed_out{false};
        bool drain_wait_skipped{false};
        std::size_t remaining_at_timeout{0};
        {
            std::unique_lock lock{state->mutex};
            if (state->outstanding != 0) {
                if (grace.count() <= 0) {
                    timed_out = true;
                    remaining_at_timeout = state->outstanding;
                } else {
                    const auto deadline =
                        std::chrono::steady_clock::now() + grace;
                    const auto waited = detail::wait_until_with_graph(
                        state->drain_cv, lock, deadline,
                        [&] { return state->outstanding == 0; }, state.get());
                    if (waited == detail::graph_wait_result::skipped) {
                        drain_wait_skipped = true;
                    } else if (state->outstanding != 0) {
                        timed_out = true;
                        remaining_at_timeout = state->outstanding;
                    }
                }
            }
        }
        auto retirement =
            detail::publish_signal_flags(state, false, true, false, false);
        state->wake_waiters(retirement.waiting);
        if (drain_wait_skipped) {
            detail::abandon_tasks_synchronously(state);
            std::size_t remaining{0};
            {
                const std::lock_guard lock{state->mutex};
                remaining = state->outstanding;
                state->stop_in_progress = false;
                state->drain_cv.notify_all();
                state->publication_cv.notify_all();
            }
            detail::tls_stop_owner = nullptr;
            return non_final_stop_report(remaining);
        }
        if (timed_out) {
            detail::abandon_tasks_synchronously(state);
            // Suspended frames are destroyed. An actively executing frame
            // cannot be destroyed concurrently; wait until its current resume
            // returns and its wrapper finalizes the frame while the owning
            // scope state is still alive.
            bool active_wait_skipped{false};
            std::size_t remaining{0};
            {
                std::unique_lock lock{state->mutex};
                if (state->outstanding != 0) {
                    const auto waited = detail::wait_for_with_graph(
                        state->drain_cv, lock,
                        [&] { return state->outstanding == 0; }, state.get());
                    if (waited == detail::graph_wait_result::skipped) {
                        active_wait_skipped = true;
                        remaining = state->outstanding;
                    }
                }
                if (active_wait_skipped) {
                    state->stop_in_progress = false;
                    state->drain_cv.notify_all();
                    state->publication_cv.notify_all();
                }
            }
            if (active_wait_skipped) {
                detail::tls_stop_owner = nullptr;
                return non_final_stop_report(remaining);
            }
        }
        {
            const std::lock_guard lock{state->mutex};
            report.drained = !timed_out;
            report.timed_out = timed_out;
            report.outstanding = timed_out ? remaining_at_timeout : 0;
            if (timed_out) {
                try {
                    report.failure = refrain::make_error(
                        refrain::error_code::timeout,
                        fmt::format("montage: {} async {} did not drain "
                                    "within {}ms",
                                    remaining_at_timeout,
                                    remaining_at_timeout == 1 ? "task"
                                                              : "tasks",
                                    grace.count()));
                } catch (...) {
                    // cleanup-only: a message allocation failure omits the
                    // optional timeout detail.
                    report.failure.reset();
                }
            }
            try {
                state->stop_report = report;
            } catch (...) {
                // cleanup-only: a report copy failure stores a terse outcome
                // so concurrent stop waiters still wake.
                report.failure.reset();
                try {
                    state->stop_report = report;
                } catch (...) {
                    // cleanup-only: keep a terse stopped report available to
                    // concurrent stop waiters even if the copy fails.
                    state->stop_report.emplace();
                    state->stop_report->drained = false;
                    state->stop_report->timed_out = true;
                }
            }
            state->stopped.store(true, std::memory_order_release);
            state->stop_in_progress = false;
            state->drain_cv.notify_all();
            state->publication_cv.notify_all();
        }
        detail::tls_stop_owner = nullptr;
        return report;
    } catch (...) {
        // boundary: a wait failure retires the group as timed out instead of
        // throwing.
        detail::tls_stop_owner = nullptr;
        try {
            const std::lock_guard lock{state->mutex};
            state->stopped.store(true, std::memory_order_release);
            state->stop_in_progress = false;
            if (!state->stop_report.has_value()) {
                task_group_report fallback{};
                fallback.drained = false;
                fallback.timed_out = true;
                try {
                    fallback.failure = refrain::make_error(
                        refrain::error_code::unknown,
                        "montage: async stop could not wait for work");
                } catch (...) {
                    // cleanup-only: a message allocation failure keeps the
                    // terse fallback report.
                }
                try {
                    state->stop_report = fallback;
                } catch (...) {
                    try {
                        state->stop_report.emplace();
                        state->stop_report->drained = false;
                        state->stop_report->timed_out = true;
                    } catch (...) {
                        // cleanup-only: no allocation remains to store a
                        // fallback report.
                    }
                }
            }
            state->drain_cv.notify_all();
            state->publication_cv.notify_all();
        } catch (...) {
            // cleanup-only: a final notification failure cannot propagate from
            // noexcept stop.
        }
        return report;
    }
}

void task_group::retire() noexcept {
    if (!state_) {
        return;
    }
    auto state = state_;
    try {
        const bool self_reentrant = detail::tls_callback_state == state.get() ||
                                    detail::tls_task_state == state.get();
        auto outcome = detail::publish_signal_flags(state, false, true, true,
                                                    self_reentrant);
        state->wake_waiters(outcome.waiting);
    } catch (...) {
        // cleanup-only: retire cannot propagate a lock failure from a noexcept
        // signal.
    }
}

void task_group::reopen() noexcept {
    if (!state_) {
        return;
    }
    auto state = state_;
    bool owns_publication{false};
    try {
        const bool self_reentrant = detail::tls_callback_state == state.get() ||
                                    detail::tls_task_state == state.get();
        std::unique_lock lock{state->mutex};
        if (!self_reentrant) {
            const auto publication_wait = detail::wait_for_with_graph(
                state->publication_cv, lock,
                [&] { return !state->publication_in_progress; }, state.get());
            if (publication_wait == detail::graph_wait_result::skipped) {
                // Another publication owns the group and waiting for it would
                // close a wait cycle. Leave the group unchanged so the owner
                // can finish publishing.
                return;
            }
            state->publication_in_progress = true;
            owns_publication = true;
            state->callbacks_closing = true;
            const auto callback_wait = detail::wait_for_with_graph(
                state->callback_cv, lock,
                [&] { return state->callbacks_in_flight == 0; }, state.get());
            if (callback_wait == detail::graph_wait_result::skipped) {
                // The callbacks cannot drain until this callback returns.
                // Release publication ownership without resetting the group.
                state->publication_in_progress = false;
                owns_publication = false;
                state->publication_cv.notify_all();
                return;
            }
        }
        const auto current = state->generation.load(std::memory_order_relaxed);
        state->generation.store(current + 1, std::memory_order_release);
        state->cancelled.store(false, std::memory_order_release);
        state->retired.store(false, std::memory_order_release);
        state->stopped.store(false, std::memory_order_release);
        state->stop_in_progress = false;
        state->stop_report.reset();
        state->callbacks_closing = false;
        if (owns_publication) {
            state->publication_in_progress = false;
            owns_publication = false;
            state->publication_cv.notify_all();
        }
        state->drain_cv.notify_all();
        state->callback_cv.notify_all();
    } catch (...) {
        // cleanup-only: release publication ownership so a failed reopen does
        // not strand later cancellations.
        if (owns_publication) {
            try {
                const std::lock_guard lock{state->mutex};
                state->publication_in_progress = false;
                state->publication_cv.notify_all();
            } catch (...) {
                // cleanup-only: an unrecoverable mutex failure cannot be
                // repaired from this noexcept reset path.
            }
        }
    }
}

auto task_group::cancelled() const noexcept -> bool {
    if (!state_) {
        return true;
    }
    return state_->cancelled.load(std::memory_order_acquire) ||
           state_->retired.load(std::memory_order_acquire);
}

auto task_group::active() const noexcept -> bool {
    if (!state_) {
        return false;
    }
    return !state_->cancelled.load(std::memory_order_acquire) &&
           !state_->retired.load(std::memory_order_acquire);
}

auto task_group::generation() const noexcept -> std::uint64_t {
    if (!state_) {
        return 0;
    }
    return state_->generation.load(std::memory_order_acquire);
}

auto task_group::outstanding_tasks() const noexcept -> std::size_t {
    if (!state_) {
        return 0;
    }
    try {
        const std::lock_guard lock{state_->mutex};
        return state_->outstanding;
    } catch (...) {
        // cleanup-only: a lock failure reports zero outstanding tasks.
        return 0;
    }
}

auto task_group::buffered_bytes() const noexcept -> std::size_t {
    if (!state_) {
        return 0;
    }
    try {
        const std::lock_guard lock{state_->mutex};
        return state_->buffered_bytes;
    } catch (...) {
        // cleanup-only: a lock failure reports zero buffered bytes.
        return 0;
    }
}

} // namespace montage
