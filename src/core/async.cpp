// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/async.hpp>

#include <refrain/core/exception_diagnostic.hpp>
#include <refrain/core/log.hpp>

#include <asio/executor_work_guard.hpp>
#include <asio/io_context.hpp>
#include <asio/post.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <utility>
#include <vector>

namespace refrain::core {
namespace {

constexpr log::logger log_async{"async"};

/// Runtime whose worker loop owns the calling thread, or null on an owner
/// thread. Tracking this per thread avoids reading the worker vector during a
/// concurrent stop() that joins and clears it.
thread_local const void *g_worker_runtime{nullptr};

struct worker_scope {
    explicit worker_scope(const void *owner) noexcept
        : previous{std::exchange(g_worker_runtime, owner)} {}
    ~worker_scope() noexcept { g_worker_runtime = previous; }

    worker_scope(const worker_scope &) = delete;
    auto operator=(const worker_scope &) -> worker_scope & = delete;

  private:
    const void *previous;
};

/// Drive the context until `stop()`.
///
/// Asio reports its own failures through `error_code`, but a *posted task* may
/// still throw: `io_context::run()` propagates handler exceptions, so they are
/// contained here at the thread boundary (the jobs pool does the same) instead
/// of terminating the process or killing the event loop.
auto drain(asio::io_context &context,
           exception_diagnostic &failed_tasks) noexcept -> void {
    while (!context.stopped()) {
        try {
            (void)context.run();
        } catch (...) {
            // A posted task's exception must not kill the event loop; record
            // it with a bounded diagnostic so the fault stays visible.
            failed_tasks.record();
        }
    }
}

/// Refuse to release `state` from one of its own worker threads.
///
/// Refusing stop() alone cannot save self-destruction: the destructor and move
/// assignment still free the state while the calling worker is on its stack.
auto refuse_self_destruction(const void *state) noexcept -> void {
    if (state != nullptr && g_worker_runtime == state) {
        log_async.critical("refused to destroy the async runtime from one of "
                           "its worker threads");
        std::terminate();
    }
}

} // namespace

struct async_runtime::impl {
    using work_guard_type =
        asio::executor_work_guard<asio::io_context::executor_type>;

    impl() : work{asio::make_work_guard(context)} {}

    /// Start `count` threads that drive the context. On failure the threads
    /// started so far are left joinable; the caller calls stop() to roll back.
    auto start(std::size_t count) -> bool {
        threads.reserve(count);
        for (std::size_t index{0}; index < count; ++index) {
            try {
                threads.emplace_back([this, index] {
                    char name[16]{};
                    const auto written{fmt::format_to_n(name, sizeof(name) - 1,
                                                        "io-{}", index)};
                    log::set_thread_name(std::string_view{
                        name, static_cast<std::size_t>(written.out - name)});
                    worker_scope scope{this};
                    drain(context, failed_tasks);
                });
            } catch (...) {
                // boundary: thread creation failure becomes false so open()
                // reports it as an out_of_memory value instead of terminating.
                return false;
            }
        }
        return true;
    }

    /// Join the threads owned by this runtime. Requires `stop_mutex` and an
    /// owner thread that is not one of these workers.
    void join_threads_locked() noexcept {
        for (auto &thread : threads) {
            if (!thread.joinable()) {
                continue;
            }
            try {
                thread.join();
            } catch (...) {
                // cleanup-only: a failed join leaves a worker that would still
                // reference this runtime after teardown; detaching would turn
                // that into a use-after-free, so fail fast after logging.
                log_async.critical(
                    "failed to join an async runtime worker thread");
                std::terminate();
            }
        }
        threads.clear();
    }

    /// Not `noexcept`: it locks `stop_mutex` and joins threads. The public
    /// `async_runtime::stop()` (declared `noexcept`) is the barrier.
    void stop() {
        // Refuse self-stop before taking the lock: a worker cannot join
        // itself, and detaching it would leave a thread reading runtime state
        // after teardown. Checking first also lets a concurrent owner-thread
        // stop() hold the mutex while joining this worker without deadlocking.
        if (g_worker_runtime == this) {
            log_async.warn("refused to stop the async runtime from one of its "
                           "worker threads");
            return;
        }
        // Serialise concurrent stop() calls: only the first one stops the
        // context, but every caller must not race on `threads`.
        std::lock_guard lock{stop_mutex};
        if (!stopped.exchange(true, std::memory_order_acq_rel)) {
            // context.stop() makes run()/drain() return promptly and drops
            // queued handlers; resetting the guard releases the work
            // reference that keeps the context alive when idle.
            context.stop();
            work.reset();
        }
        join_threads_locked();
    }

    [[nodiscard]] auto valid() const noexcept -> bool {
        return !stopped.load(std::memory_order_acquire);
    }

    asio::io_context context{};
    work_guard_type work;
    std::vector<std::thread> threads{};
    exception_diagnostic failed_tasks{log_async, "posted async task"};
    std::atomic<bool> stopped{false};
    std::mutex stop_mutex{};
};

async_runtime::async_runtime(std::unique_ptr<impl> state) noexcept
    : impl_{std::move(state)} {}

async_runtime::async_runtime(async_runtime &&other) noexcept
    : impl_{std::move(other.impl_)} {}

auto async_runtime::operator=(async_runtime &&other) noexcept
    -> async_runtime & {
    if (this != &other) {
        refuse_self_destruction(impl_.get());
        stop();
        impl_ = std::move(other.impl_);
    }
    return *this;
}

async_runtime::~async_runtime() {
    refuse_self_destruction(impl_.get());
    stop();
}

auto async_runtime::open(std::size_t worker_threads) -> result<async_runtime> {
    std::unique_ptr<impl> state;
    try {
        state = std::make_unique<impl>();
        if (!state->start(worker_threads)) {
            state->stop();
            return std::unexpected{
                make_error(error_code::unknown,
                           "could not start an async runtime worker thread")};
        }
    } catch (const std::bad_alloc &) {
        if (state) {
            state->stop();
        }
        return std::unexpected{make_error(error_code::out_of_memory,
                                          "async runtime allocation failed")};
    } catch (const std::exception &failure) {
        if (state) {
            state->stop();
        }
        return std::unexpected{make_error(error_code::unknown, failure.what())};
    } catch (...) {
        // Nothing in the runtime is supposed to throw a non-std exception;
        // keep the public API value-based even if a platform/allocator hook
        // does something unusual.
        if (state) {
            state->stop();
        }
        return std::unexpected{make_error(
            error_code::unknown, "async runtime initialisation failed")};
    }
    return async_runtime{std::move(state)};
}

auto async_runtime::valid() const noexcept -> bool {
    return impl_ != nullptr && impl_->valid();
}

auto async_runtime::failed_tasks() const noexcept -> std::uint64_t {
    return impl_ != nullptr ? impl_->failed_tasks.count() : 0;
}

void async_runtime::post(std::function<void()> task) {
    if (impl_ == nullptr || !impl_->valid() || !task) {
        return;
    }
    // Asio moves the handler into the io_context queue. The valid() gate
    // keeps tasks from piling up on a stopped context that will never run
    // them again.
    asio::post(impl_->context, std::move(task));
}

auto async_runtime::run() -> void {
    if (impl_ == nullptr) {
        return;
    }
    drain(impl_->context, impl_->failed_tasks);
}

void async_runtime::stop() noexcept {
    // Exception barrier: impl::stop() locks and joins; this entry point is
    // `noexcept` and is also called from the destructor, so it must not let a
    // `std::system_error` escape.
    if (impl_ != nullptr) {
        try {
            impl_->stop();
        } catch (...) {
            // cleanup-only: the public stop() is noexcept and called from the
            // destructor; the join barrier already logged its failure.
        }
    }
}

} // namespace refrain::core
