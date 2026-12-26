// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <montage/task_group.hpp>

// The kernel target enables Asio's io_uring file service; this translation
// unit only uses the socket/timer runtime shared with the network transport.
// Keep the Asio feature macros aligned with that transport so the inline
// recycling allocator and executor layouts have one definition per process.
#if defined(ASIO_HAS_IO_URING)
#undef ASIO_HAS_IO_URING
#endif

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

task_runtime::task_runtime() {
    constexpr std::size_t worker_count{2};
    threads.reserve(worker_count);
    for (std::size_t index{0}; index < worker_count; ++index) {
        threads.emplace_back([this] {
            for (;;) {
                try {
                    (void)context.run();
                    break;
                } catch (...) {
                    // cleanup-only: one handler failure must not stop the
                    // shared runtime loop. A handler exception must not stop
                    // the shared runtime.
                }
            }
        });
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
                // destroyed runtime state. cleanup-only: teardown cannot leave
                // a worker referencing destroyed runtime state.
                std::terminate();
            }
        }
    }
}

auto shared_task_runtime() -> std::shared_ptr<task_runtime> {
    // Process-lifetime service: never destroyed from a worker thread, which
    // would otherwise try to join itself during context teardown.
    static const auto holder =
        new std::shared_ptr<task_runtime>(std::make_shared<task_runtime>());
    return *holder;
}

task_group_state::task_group_state(task_group_config initial) noexcept
    : config{initial}, created{std::chrono::steady_clock::now()} {}

task_group_state::~task_group_state() = default;

auto task_group_state::ensure_executor() -> std::shared_ptr<task_strand_type> {
    auto runtime_snapshot = shared_task_runtime();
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
        // bound. A hard allocation failure while queueing the resume leaves the
        // drain timeout as the remaining bound.
    }
}

void task_operation_state::detach() noexcept {
    handle = {};
    if (timer != nullptr) {
        try {
            (void)timer->cancel();
        } catch (...) {
            // cleanup-only: timer cancellation cannot fail a detached coroutine
            // frame.
        }
        timer.reset();
    }
}

void task_operation_state::resume_on_strand() noexcept {
    if (timer != nullptr) {
        try {
            (void)timer->cancel();
        } catch (...) {
            // cleanup-only: timer cancellation cannot fail a resuming coroutine
            // frame.
        }
        timer.reset();
    }
    auto suspended = handle;
    if (!suspended) {
        return;
    }
    auto record_snapshot = record.lock();
    if (!record_snapshot || record_snapshot->finalized) {
        return;
    }
    if (!record_snapshot->handle ||
        record_snapshot->handle.address() != suspended.address()) {
        return;
    }
    auto state = group;
    if (state && state->abandon_through.load(std::memory_order_acquire) >=
                     record_snapshot->generation) {
        finalize_task_record(record_snapshot, true);
        return;
    }
    suspended.resume();
    if (record_snapshot->handle && record_snapshot->handle.done()) {
        finalize_task_record(record_snapshot, false);
    }
}

void finalize_task_record(const std::shared_ptr<task_record> &record,
                          bool discard) noexcept {
    if (!record || record->finalized) {
        return;
    }
    record->finalized = true;
    auto state = record->state;
    refrain::status result{refrain::status_ok()};
    std::function<void(refrain::status)> completion{};
    if (record->handle) {
        auto handle = record->handle;
        record->handle = {};
        auto &promise = handle.promise();
        if (!discard) {
            result = std::move(promise.result);
            completion = std::move(record->completion);
        }
        promise.record.reset();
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
    if (state) {
        try {
            const std::lock_guard lock{state->mutex};
            state->active_tasks.erase(record->id);
            if (state->outstanding > 0) {
                state->outstanding -= 1;
            }
            state->drain_cv.notify_all();
        } catch (...) {
            // cleanup-only: accounting cleanup cannot propagate from a noexcept
            // finalizer.
        }
        const bool accepted{
            !discard && completion &&
            !state->cancelled.load(std::memory_order_acquire) &&
            !state->retired.load(std::memory_order_acquire) &&
            record->generation ==
                state->generation.load(std::memory_order_acquire)};
        if (accepted) {
            try {
                completion(result);
            } catch (...) {
                // boundary: a completion callback exception is contained at the
                // async boundary. A completion callback cannot propagate
                // through the async boundary.
            }
        }
    }
}

void finish_task_without_frame(const std::shared_ptr<task_record> &record,
                               refrain::status result, bool discard) noexcept {
    if (!record || record->finalized) {
        return;
    }
    record->finalized = true;
    auto state = record->state;
    auto completion{std::move(record->completion)};
    record->completion = {};
    record->context.reset();
    record->work = {};
    record->work = {};
    if (state) {
        try {
            const std::lock_guard lock{state->mutex};
            state->active_tasks.erase(record->id);
            if (state->outstanding > 0) {
                state->outstanding -= 1;
            }
            state->drain_cv.notify_all();
        } catch (...) {
            // cleanup-only: accounting cleanup cannot propagate from a noexcept
            // finalizer.
        }
        const bool accepted{
            !discard && completion &&
            !state->cancelled.load(std::memory_order_acquire) &&
            !state->retired.load(std::memory_order_acquire) &&
            record->generation ==
                state->generation.load(std::memory_order_acquire)};
        if (accepted) {
            try {
                completion(result);
            } catch (...) {
                // boundary: a completion callback exception is contained at the
                // async boundary.
            }
        }
    }
}

void cleanup_abandoned_tasks(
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
        // cleanup-only: an allocation failure while gathering records stops the
        // sweep.
        return;
    }
    const auto through = state->abandon_through.load(std::memory_order_acquire);
    for (const auto &record : records) {
        if (!record || record->finalized || record->generation > through) {
            continue;
        }
        if (record->handle) {
            finalize_task_record(record, true);
        } else {
            finish_task_without_frame(record, refrain::status_ok(), true);
        }
    }
}

void spawn_task_record(const std::shared_ptr<task_record> &record,
                       std::function<task(task_context &)> work) noexcept {
    if (!record || record->finalized || record->discarded) {
        return;
    }
    auto state = record->state;
    if (!state) {
        return;
    }
    if (state->abandon_through.load(std::memory_order_acquire) >=
        record->generation) {
        finish_task_without_frame(record, refrain::status_ok(), true);
        return;
    }
    record->work = std::move(work);
    try {
        task created = record->work(*record->context);
        auto handle = task_finish_access::release(created);
        if (!handle) {
            finish_task_without_frame(record, refrain::status_ok(), false);
            return;
        }
        record->handle = handle;
        auto &promise = handle.promise();
        promise.record = record;
        promise.state = state;
        promise.generation = record->generation;
        promise.context_owner = record->context;
        handle.resume();
        if (record->handle && record->handle.done()) {
            finalize_task_record(record, false);
        }
    } catch (...) {
        // boundary: a spawn failure finalizes the task with a typed error
        // value.
        try {
            if (record->handle) {
                finalize_task_record(record, true);
            } else {
                finish_task_without_frame(
                    record,
                    std::unexpected{refrain::make_error(
                        refrain::error_code::unknown,
                        "montage: async task invocation threw an exception")},
                    false);
            }
        } catch (...) {
            // cleanup-only: a rollback failure after accounting already failed
            // is contained.
        }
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
            handle_.destroy();
        }
        handle_ = std::exchange(other.handle_, {});
    }
    return *this;
}

task::~task() {
    if (handle_) {
        handle_.destroy();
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
        // cleanup-only: task assignment cannot propagate frame destruction
        // failure.
    }
}

void task::promise_type::unhandled_exception() noexcept {
    try {
        result = std::unexpected{
            refrain::make_error(refrain::error_code::unknown,
                                "montage: async task threw an exception")};
    } catch (...) {
        // boundary: a result move failure keeps the default error-free task
        // result.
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
    const std::lock_guard lock{state_->mutex};
    const auto limit = state_->config.max_buffered_bytes;
    if (bytes > limit || state_->buffered_bytes > limit - bytes) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::limit_exceeded,
            fmt::format("montage: buffered byte reservation of {} exceeds "
                        "the group limit of {}",
                        bytes, limit))};
    }
    state_->buffered_bytes += bytes;
    bytes_ += bytes;
    return refrain::status_ok();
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
        // cleanup-only: configure cannot propagate a lock failure from a
        // noexcept setter.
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
                return std::unexpected{refrain::make_error(
                    refrain::error_code::limit_exceeded,
                    fmt::format("montage: {} outstanding async tasks reached "
                                "the group limit of {}",
                                state->outstanding, max_tasks))};
            }
            const auto max_bytes = state->config.max_buffered_bytes;
            if (buffered_bytes > max_bytes ||
                state->buffered_bytes > max_bytes - buffered_bytes) {
                return std::unexpected{refrain::make_error(
                    refrain::error_code::limit_exceeded,
                    fmt::format("montage: {} buffered bytes with {} "
                                "requested exceed the group limit of {}",
                                state->buffered_bytes, buffered_bytes,
                                max_bytes))};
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
                // rethrow: the reservation rollback rethrows the allocation
                // failure to the outer handler.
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
            // rethrow: the post rollback rethrows the queueing failure to the
            // outer handler.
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
    } catch (const std::exception &failure) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::unknown,
            fmt::format("montage: could not start async task: {}",
                        failure.what()))};
    } catch (...) {
        // boundary: the outer spawn handler converts any failure into a typed
        // error value.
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
        {
            const std::lock_guard lock{state->mutex};
            if (state->stopped.load(std::memory_order_acquire)) {
                const auto remaining = state->outstanding;
                report.drained = remaining == 0;
                report.timed_out = remaining != 0;
                report.outstanding = remaining;
                if (remaining != 0) {
                    try {
                        report.failure = refrain::make_error(
                            refrain::error_code::timeout,
                            fmt::format("montage: {} async tasks remain after "
                                        "the grace window",
                                        remaining));
                    } catch (...) {
                        // cleanup-only: a message allocation failure omits the
                        // optional timeout detail.
                        report.failure.reset();
                    }
                }
                return report;
            }
        }
        std::vector<std::shared_ptr<detail::task_operation_state>> waiting{};
        {
            const std::lock_guard lock{state->mutex};
            state->cancelled.store(true, std::memory_order_release);
            waiting = take_waiters_locked(*state);
        }
        state->wake_waiters(waiting);
        bool timed_out{false};
        std::size_t remaining{0};
        {
            std::unique_lock lock{state->mutex};
            if (state->outstanding == 0) {
                timed_out = false;
            } else if (grace.count() <= 0) {
                timed_out = true;
                remaining = state->outstanding;
            } else {
                const auto deadline = std::chrono::steady_clock::now() + grace;
                const bool drained = state->drain_cv.wait_until(
                    lock, deadline, [&] { return state->outstanding == 0; });
                if (!drained) {
                    timed_out = true;
                    remaining = state->outstanding;
                }
            }
            const auto old_generation =
                state->generation.load(std::memory_order_relaxed);
            state->retired.store(true, std::memory_order_release);
            state->generation.store(old_generation + 1,
                                    std::memory_order_release);
            state->stopped.store(true, std::memory_order_release);
            if (timed_out) {
                const auto abandoned =
                    state->abandon_through.load(std::memory_order_relaxed);
                if (abandoned < old_generation) {
                    state->abandon_through.store(old_generation,
                                                 std::memory_order_release);
                }
                report.drained = false;
                report.timed_out = true;
                report.outstanding = remaining;
            } else {
                report.drained = true;
                report.timed_out = false;
                report.outstanding = 0;
            }
        }
        if (timed_out) {
            try {
                report.failure = refrain::make_error(
                    refrain::error_code::timeout,
                    fmt::format("montage: {} async tasks did not drain within "
                                "{}ms",
                                remaining, grace.count()));
            } catch (...) {
                // cleanup-only: a message allocation failure omits the optional
                // timeout detail.
                report.failure.reset();
            }
            try {
                auto strand = state->lock_strand();
                if (strand) {
                    asio::post(*strand, [state] {
                        detail::cleanup_abandoned_tasks(state);
                    });
                }
            } catch (...) {
                // cleanup-only: a cleanup post failure leaves the timeout
                // report intact.
            }
        }
    } catch (...) {
        // boundary: a wait failure retires the group as timed out instead of
        // throwing.
        report.drained = false;
        report.timed_out = true;
    }
    return report;
}

void task_group::retire() noexcept {
    if (!state_) {
        return;
    }
    try {
        std::vector<std::shared_ptr<detail::task_operation_state>> waiting{};
        {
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
        const std::lock_guard lock{state_->mutex};
        const auto current = state_->generation.load(std::memory_order_relaxed);
        state_->generation.store(current + 1, std::memory_order_release);
        state_->cancelled.store(false, std::memory_order_release);
        state_->retired.store(false, std::memory_order_release);
        state_->stopped.store(false, std::memory_order_release);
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
