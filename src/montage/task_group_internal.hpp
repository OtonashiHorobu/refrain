// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <montage/task_group.hpp>

#include <asio/bind_executor.hpp>
#include <asio/executor_work_guard.hpp>
#include <asio/io_context.hpp>
#include <asio/post.hpp>
#include <asio/steady_timer.hpp>
#include <asio/strand.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <coroutine>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace montage::detail {

using task_executor_type = asio::io_context::executor_type;
using task_strand_type = asio::strand<task_executor_type>;

/// Shared Asio execution service. Every task group owns a strand on this
/// context, so tasks of one group are strictly serialized while groups remain
/// independent. The service lives for the process lifetime so a worker never
/// destroys the context it is running on.
struct task_runtime {
    asio::io_context context{};
    asio::executor_work_guard<task_executor_type> work{
        asio::make_work_guard(context)};
    std::vector<std::thread> threads{};

    task_runtime();
    ~task_runtime();
    task_runtime(const task_runtime &) = delete;
    auto operator=(const task_runtime &) -> task_runtime & = delete;
};

/// Returns the shared runtime, or an empty pointer when worker startup failed.
[[nodiscard]] auto shared_task_runtime() -> std::shared_ptr<task_runtime>;

struct task_operation_state;
struct task_record;

struct task_group_state : std::enable_shared_from_this<task_group_state> {
    explicit task_group_state(task_group_config initial) noexcept;
    ~task_group_state();

    task_group_state(const task_group_state &) = delete;
    auto operator=(const task_group_state &) -> task_group_state & = delete;

    [[nodiscard]] auto ensure_executor() -> std::shared_ptr<task_strand_type>;
    [[nodiscard]] auto lock_strand() const -> std::shared_ptr<task_strand_type>;
    [[nodiscard]] auto lock_runtime() const -> std::shared_ptr<task_runtime>;
    [[nodiscard]] auto validate(std::uint64_t captured) const
        -> refrain::status;
    void wake_waiters(const std::vector<std::shared_ptr<task_operation_state>>
                          &waiting) noexcept;
    void compact_waiters_locked();

    mutable std::mutex mutex{};
    std::condition_variable drain_cv{};
    task_group_config config{};
    std::uint64_t next_task_id{1};
    std::size_t outstanding{0};
    std::size_t buffered_bytes{0};
    std::unordered_map<std::uint64_t, std::shared_ptr<task_record>>
        active_tasks{};
    std::vector<std::weak_ptr<task_operation_state>> waiters{};
    std::chrono::steady_clock::time_point created{};

    std::atomic<std::uint64_t> generation{1};
    std::atomic<bool> cancelled{false};
    std::atomic<bool> retired{false};
    /// Tasks in generations at or below this value were abandoned after a
    /// grace timeout; their frames are destroyed instead of resumed.
    std::atomic<std::uint64_t> abandon_through{0};
    std::atomic<bool> stopped{false};

    /// Serializes stop() ownership so concurrent callers observe one outcome.
    bool stop_in_progress{false};
    std::optional<task_group_report> stop_report{};
    /// Serializes cancellation/retirement transitions and callback gate
    /// closure. While a transition waits for accepted callbacks it owns these
    /// fields, but no mutex is held while a callback runs.
    bool publication_in_progress{false};
    bool callbacks_closing{false};
    std::size_t callbacks_in_flight{0};
    std::condition_variable callback_cv{};
    std::condition_variable publication_cv{};
    /// Guards coroutine frame ownership, execution state and destruction.
    std::mutex frame_mutex{};

    mutable std::mutex executor_mutex{};
    std::shared_ptr<task_runtime> runtime{};
    std::shared_ptr<task_strand_type> strand{};
};

struct task_operation_state
    : std::enable_shared_from_this<task_operation_state> {
    enum class kind : std::uint8_t {
        checkpoint,
        sleep,
    };

    std::shared_ptr<task_group_state> group{};
    std::weak_ptr<task_record> record{};
    std::uint64_t generation{0};
    kind wait_kind{kind::checkpoint};
    std::chrono::steady_clock::duration duration{};
    /// Guards the timer handle against frame-local detach and a queued resume.
    std::mutex timer_mutex{};
    std::unique_ptr<asio::steady_timer> timer{};
    std::atomic<bool> triggered{false};

    void trigger() noexcept;
    void detach() noexcept;
    void resume_on_strand() noexcept;
};

struct task_record : std::enable_shared_from_this<task_record> {
    std::uint64_t id{0};
    std::shared_ptr<task_group_state> state{};
    std::shared_ptr<task_context> context{};
    std::function<task(task_context &)> work{};
    std::function<void(refrain::status)> completion{};
    std::coroutine_handle<task::promise_type> handle{};
    std::uint64_t generation{0};
    /// All fields below are guarded by `state->frame_mutex`.
    bool executing{false};
    bool finalized{false};
    bool abandoned{false};
};

/// Entry point posted to the group strand to start one task.
void spawn_task_record(const std::shared_ptr<task_record> &record,
                       std::function<task(task_context &)> work) noexcept;

/// Destroy every non-executing task frame of an abandoned generation
/// synchronously on the stopping thread. Executing frames are marked
/// abandoned; their resume wrapper destroys them once they yield or return,
/// and stop waits for that finalization before releasing scope state.
void abandon_tasks_synchronously(
    const std::shared_ptr<task_group_state> &state) noexcept;

struct task_finish_access {
    [[nodiscard]] static auto release(task &handle) noexcept
        -> std::coroutine_handle<task::promise_type> {
        return handle.release();
    }
};

} // namespace montage::detail
