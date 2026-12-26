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

void finish_task_accounting(const std::shared_ptr<task_record> &record,
                            refrain::status result,
                            std::function<void(refrain::status)> completion,
                            bool discard) noexcept {
    if (!record || !record->state) {
        return;
    }
    auto state = record->state;
    try {
        // Serialize acceptance and callback invocation with cancellation and
        // generation retirement publication, so no callback starts after a
        // cancel/retire/stop and stop waits for any callback in flight.
        const std::unique_lock<std::recursive_mutex> launch{
            state->callback_mutex};
        bool accepted{false};
        {
            const std::lock_guard lock{state->mutex};
            state->active_tasks.erase(record->id);
            if (state->outstanding > 0) {
                state->outstanding -= 1;
            }
            state->drain_cv.notify_all();
            accepted = !discard && static_cast<bool>(completion) &&
                       !state->cancelled.load(std::memory_order_acquire) &&
                       !state->retired.load(std::memory_order_acquire) &&
                       record->generation ==
                           state->generation.load(std::memory_order_acquire);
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
        return std::unexpected{
            refrain::make_error(refrain::error_code::stale,
                                "montage: async task generation is stale")};
    }
    if (cancelled.load(std::memory_order_acquire)) {
        return std::unexpected{
            refrain::make_error(refrain::error_code::cancelled,
                                "montage: async task was cancelled")};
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

void resume_task_record(const std::shared_ptr<task_record> &record) noexcept {
    if (!record || !record->state) {
        return;
    }
    auto state = record->state;
    std::coroutine_handle<task::promise_type> handle{};
    try {
        const std::lock_guard lock{state->frame_mutex};
        if (record->finalized || record->abandoned || record->executing ||
            !record->handle) {
            return;
        }
        if (state->abandon_through.load(std::memory_order_acquire) >=
            record->generation) {
            return;
        }
        record->executing = true;
        handle = record->handle;
    } catch (...) {
        // cleanup-only: a lock failure leaves the task suspended for teardown.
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
    std::vector<std::shared_ptr<task_record>> records{};
    try {
        const std::lock_guard lock{state->mutex};
        records.reserve(state->active_tasks.size());
        for (auto &[id, record] : state->active_tasks) {
            if (record) {
                records.push_back(record);
            }
        }
    } catch (...) {
        // cleanup-only: an allocation failure while gathering records stops
        // the sweep; executing records are finalized when they yield.
        return;
    }
    for (const auto &record : records) {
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
    handle = {};
    if (timer != nullptr) {
        try {
            (void)timer->cancel();
        } catch (...) {
            // cleanup-only: timer cancellation cannot fail a detached
            // coroutine frame.
        }
        timer.reset();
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
        if (timer != nullptr) {
            try {
                (void)timer->cancel();
            } catch (...) {
                // cleanup-only: timer cancellation cannot fail a resuming
                // coroutine frame.
            }
            timer.reset();
        }
        if (record_snapshot->finalized || record_snapshot->abandoned ||
            record_snapshot->executing || !record_snapshot->handle) {
            return;
        }
        if (state->abandon_through.load(std::memory_order_acquire) >=
            record_snapshot->generation) {
            return;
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

task_operation::task_operation(task_operation &&other) noexcept
    : state_{std::move(other.state_)} {}

auto task_operation::operator=(task_operation &&other) noexcept
    -> task_operation & {
    if (this != &other) {
        if (state_) {
            state_->detach();
        }
        state_ = std::move(other.state_);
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

void task_operation::await_suspend(std::coroutine_handle<> handle) {
    if (!state_) {
        return;
    }
    auto operation = state_;
    operation->handle = handle;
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
                operation->timer = std::make_unique<asio::steady_timer>(
                    runtime->context, operation->duration);
                auto self = operation;
                operation->timer->async_wait(asio::bind_executor(
                    *strand,
                    [self](const asio::error_code &) { self->trigger(); }));
                return;
            }
        } catch (...) {
            // cleanup-only: a timer setup failure falls back to an immediate
            // resume.
            operation->timer.reset();
        }
    }
    operation->trigger();
}

auto task_operation::await_resume() -> refrain::status {
    if (!state_) {
        return std::unexpected{
            refrain::make_error(refrain::error_code::invalid_argument,
                                "montage: empty async task operation")};
    }
    const auto state = state_;
    if (!state->group) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::stale,
            "montage: async task operation has no task group")};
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
        return std::unexpected{
            refrain::make_error(refrain::error_code::stale,
                                "montage: async task has no task group")};
    }
    return state_->validate(generation_);
}

auto task_context::checkpoint() -> task_operation {
    if (!state_) {
        return task_operation{};
    }
    auto operation = std::make_shared<detail::task_operation_state>();
    operation->group = state_;
    operation->record = record_;
    operation->generation = generation_;
    operation->wait_kind = detail::task_operation_state::kind::checkpoint;
    return task_operation{std::move(operation)};
}

auto task_context::yield() -> task_operation { return checkpoint(); }

auto task_context::sleep_for(std::chrono::milliseconds duration)
    -> task_operation {
    if (!state_) {
        return task_operation{};
    }
    auto operation = std::make_shared<detail::task_operation_state>();
    operation->group = state_;
    operation->record = record_;
    operation->generation = generation_;
    operation->wait_kind = detail::task_operation_state::kind::sleep;
    operation->duration = duration > std::chrono::milliseconds::zero()
                              ? duration
                              : std::chrono::steady_clock::duration::zero();
    return task_operation{std::move(operation)};
}

auto task_context::buffered_bytes() const noexcept -> std::size_t {
    return bytes_;
}

auto task_context::reserve_bytes(std::size_t bytes) -> refrain::status {
    if (bytes == 0) {
        return refrain::status_ok();
    }
    if (!state_) {
        return std::unexpected{
            refrain::make_error(refrain::error_code::not_initialized,
                                "montage: async task has no task group")};
    }
    try {
        const std::lock_guard lock{state_->mutex};
        const auto limit = state_->config.max_buffered_bytes;
        if (bytes > limit || state_->buffered_bytes > limit - bytes) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::limit_exceeded,
                "montage: buffered byte reservation exceeds the group limit")};
        }
        state_->buffered_bytes += bytes;
        bytes_ += bytes;
        return refrain::status_ok();
    } catch (...) {
        // boundary: a lock failure becomes a typed error value instead of
        // propagating out of reserve_bytes.
        return std::unexpected{
            refrain::make_error(refrain::error_code::unknown,
                                "montage: could not reserve buffered bytes")};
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
    if (!state_) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::out_of_memory,
            "montage: async task group is not initialized")};
    }
    if (!work) {
        return std::unexpected{
            refrain::make_error(refrain::error_code::invalid_argument,
                                "montage: async task work function is empty")};
    }
    auto state = state_;
    try {
        auto strand = state->ensure_executor();
        if (!strand) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::out_of_memory,
                "montage: async task executor is unavailable")};
        }
        auto context =
            std::shared_ptr<task_context>(new task_context(state, 0));
        auto record = std::make_shared<detail::task_record>();
        std::uint64_t id{0};
        {
            const std::lock_guard lock{state->mutex};
            if (state->cancelled.load(std::memory_order_acquire) ||
                state->retired.load(std::memory_order_acquire)) {
                return std::unexpected{refrain::make_error(
                    refrain::error_code::cancelled,
                    "montage: async task group no longer accepts work")};
            }
            const auto max_tasks = state->config.max_outstanding_tasks;
            if (state->outstanding >= max_tasks) {
                return std::unexpected{
                    refrain::make_error(refrain::error_code::limit_exceeded,
                                        "montage: outstanding async tasks "
                                        "reached the group limit")};
            }
            const auto max_bytes = state->config.max_buffered_bytes;
            if (buffered_bytes > max_bytes ||
                state->buffered_bytes > max_bytes - buffered_bytes) {
                return std::unexpected{refrain::make_error(
                    refrain::error_code::limit_exceeded,
                    "montage: buffered bytes exceed the group limit")};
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
        return std::unexpected{refrain::make_error(
            refrain::error_code::out_of_memory,
            "montage: could not allocate async task state")};
    } catch (const std::exception &) {
        return std::unexpected{
            refrain::make_error(refrain::error_code::unknown,
                                "montage: could not start async task")};
    } catch (...) {
        return std::unexpected{
            refrain::make_error(refrain::error_code::unknown,
                                "montage: could not start async task")};
    }
}

void task_group::cancel() noexcept {
    if (!state_) {
        return;
    }
    try {
        std::vector<std::shared_ptr<detail::task_operation_state>> waiting{};
        {
            // Wait for any accepted completion callback to return before
            // publishing cancellation, so no callback starts afterwards.
            const std::unique_lock<std::recursive_mutex> launch{
                state_->callback_mutex};
            const std::lock_guard lock{state_->mutex};
            state_->cancelled.store(true, std::memory_order_release);
            waiting = take_waiters_locked(*state_);
        }
        state_->wake_waiters(waiting);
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
            // The outer stop owns the outcome; report the current state
            // without waiting on itself.
            try {
                const std::lock_guard lock{state->mutex};
                report.drained = state->outstanding == 0;
                report.timed_out = !report.drained;
                report.outstanding = state->outstanding;
                if (!report.drained) {
                    report.failure = refrain::make_error(
                        refrain::error_code::timeout,
                        "montage: async tasks remain after the grace window");
                }
            } catch (...) {
                // cleanup-only: reentrant stop cannot propagate a lock failure.
            }
            return report;
        }
        const bool reentrant_callback =
            detail::tls_callback_state == state.get();
        const bool self_task = detail::tls_task_state == state.get();
        const bool reentrant = reentrant_callback || self_task;
        bool owner{false};
        {
            std::unique_lock lock{state->mutex};
            if (state->stop_report.has_value()) {
                return *state->stop_report;
            }
            if (state->stop_in_progress) {
                if (reentrant) {
                    report.drained = state->outstanding == 0;
                    report.timed_out = !report.drained;
                    report.outstanding = state->outstanding;
                    return report;
                }
                state->drain_cv.wait(
                    lock, [&] { return state->stop_report.has_value(); });
                if (state->stop_report.has_value()) {
                    return *state->stop_report;
                }
                return report;
            }
            state->stop_in_progress = true;
            owner = true;
        }
        if (!owner) {
            return report;
        }
        detail::tls_stop_owner = state.get();
        std::vector<std::shared_ptr<detail::task_operation_state>> waiting{};
        {
            // Quiesce any running completion callback before publishing
            // cancellation; acceptance checks use the same gate.
            const std::unique_lock<std::recursive_mutex> launch{
                state->callback_mutex};
            const std::lock_guard lock{state->mutex};
            state->cancelled.store(true, std::memory_order_release);
            waiting = take_waiters_locked(*state);
        }
        state->wake_waiters(waiting);
        bool timed_out{false};
        std::size_t remaining_at_timeout{0};
        if (!reentrant) {
            std::unique_lock lock{state->mutex};
            if (state->outstanding != 0) {
                if (grace.count() <= 0) {
                    timed_out = true;
                    remaining_at_timeout = state->outstanding;
                } else {
                    const auto deadline =
                        std::chrono::steady_clock::now() + grace;
                    const bool drained =
                        state->drain_cv.wait_until(lock, deadline, [&] {
                            return state->outstanding == 0;
                        });
                    if (!drained) {
                        timed_out = true;
                        remaining_at_timeout = state->outstanding;
                    }
                }
            }
            const auto old_generation =
                state->generation.load(std::memory_order_relaxed);
            state->retired.store(true, std::memory_order_release);
            state->generation.store(old_generation + 1,
                                    std::memory_order_release);
            if (timed_out) {
                const auto abandoned =
                    state->abandon_through.load(std::memory_order_relaxed);
                if (abandoned < old_generation) {
                    state->abandon_through.store(old_generation,
                                                 std::memory_order_release);
                }
            }
        } else {
            // Called from this group's own completion callback or task body:
            // waiting cannot drain the caller itself, so retire immediately
            // and account what remains without blocking on the strand.
            const std::lock_guard lock{state->mutex};
            remaining_at_timeout = state->outstanding;
            timed_out = remaining_at_timeout != 0;
            const auto old_generation =
                state->generation.load(std::memory_order_relaxed);
            state->retired.store(true, std::memory_order_release);
            state->generation.store(old_generation + 1,
                                    std::memory_order_release);
            if (timed_out) {
                const auto abandoned =
                    state->abandon_through.load(std::memory_order_relaxed);
                if (abandoned < old_generation) {
                    state->abandon_through.store(old_generation,
                                                 std::memory_order_release);
                }
            }
        }
        if (timed_out) {
            detail::abandon_tasks_synchronously(state);
            if (!reentrant) {
                // Suspended frames are already destroyed. An actively
                // executing frame cannot be destroyed concurrently; wait until
                // its current resume returns and its wrapper finalizes the
                // frame (running remaining local destructors) while the owning
                // scope state is still alive.
                std::unique_lock lock{state->mutex};
                state->drain_cv.wait(lock,
                                     [&] { return state->outstanding == 0; });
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
                        fmt::format("montage: {} async tasks did not drain "
                                    "within {}ms",
                                    remaining_at_timeout, grace.count()));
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
            state->drain_cv.notify_all();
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
            if (!state->stop_report.has_value()) {
                state->stop_report = report;
            }
            state->drain_cv.notify_all();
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
    try {
        std::vector<std::shared_ptr<detail::task_operation_state>> waiting{};
        {
            // Wait for an accepted completion callback to return before
            // publishing retirement.
            const std::unique_lock<std::recursive_mutex> launch{
                state_->callback_mutex};
            const std::lock_guard lock{state_->mutex};
            const auto current =
                state_->generation.load(std::memory_order_relaxed);
            state_->retired.store(true, std::memory_order_release);
            state_->generation.store(current + 1, std::memory_order_release);
            waiting = take_waiters_locked(*state_);
        }
        state_->wake_waiters(waiting);
    } catch (...) {
        // cleanup-only: retire cannot propagate a lock failure from a noexcept
        // signal.
    }
}

void task_group::reopen() noexcept {
    if (!state_) {
        return;
    }
    try {
        const std::unique_lock<std::recursive_mutex> launch{
            state_->callback_mutex};
        const std::lock_guard lock{state_->mutex};
        const auto current = state_->generation.load(std::memory_order_relaxed);
        state_->generation.store(current + 1, std::memory_order_release);
        state_->cancelled.store(false, std::memory_order_release);
        state_->retired.store(false, std::memory_order_release);
        state_->stopped.store(false, std::memory_order_release);
        state_->stop_in_progress = false;
        state_->stop_report.reset();
    } catch (...) {
        // cleanup-only: reopen cannot propagate a lock failure from a noexcept
        // reset.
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
