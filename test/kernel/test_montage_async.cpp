// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <montage/activation.hpp>
#include <montage/scope.hpp>
#include <montage/submod.hpp>
#include <montage/task_group.hpp>
#include <refrain/core/error.hpp>
#include <refrain/kernel/service_registry.hpp>

#include <boost/ut.hpp>

#include <atomic>
#include <barrier>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using namespace boost::ut;
using namespace std::chrono_literals;
using namespace refrain;
using namespace montage;

/// One-shot flag a coroutine or test thread can wait on without sleeping.
struct gate {
    std::mutex mutex{};
    std::condition_variable cv{};
    bool signalled{false};

    void set() {
        const std::lock_guard lock{mutex};
        signalled = true;
        cv.notify_all();
    }

    [[nodiscard]] auto
    wait(std::chrono::milliseconds timeout = std::chrono::seconds{5}) -> bool {
        std::unique_lock lock{mutex};
        return cv.wait_for(lock, timeout, [&] { return signalled; });
    }

    [[nodiscard]] auto is_set() -> bool {
        const std::lock_guard lock{mutex};
        return signalled;
    }
};

/// Counting barrier used to wait for several started or completed tasks.
struct count_gate {
    std::mutex mutex{};
    std::condition_variable cv{};
    int count{0};
    int target{1};

    explicit count_gate(int expected) : target{expected} {}

    void increment() {
        const std::lock_guard lock{mutex};
        ++count;
        cv.notify_all();
    }

    [[nodiscard]] auto
    wait(std::chrono::milliseconds timeout = std::chrono::seconds{5}) -> bool {
        std::unique_lock lock{mutex};
        return cv.wait_for(lock, timeout, [&] { return count >= target; });
    }
};

/// Blocking release latch waited on inside a task body to hold an actively
/// executing task past the grace window until the test releases it.
struct release_latch {
    std::mutex mutex{};
    std::condition_variable cv{};
    bool released{false};

    void wait() {
        std::unique_lock lock{mutex};
        cv.wait(lock, [&] { return released; });
    }

    void release() {
        const std::lock_guard lock{mutex};
        released = true;
        cv.notify_all();
    }
};

/// Awaitable that suspends without registering any wake-up with the task
/// group, leaving the coroutine frame suspended past the drain grace.
struct suspend_without_resume {
    [[nodiscard]] auto await_ready() const noexcept -> bool { return false; }
    void await_suspend(std::coroutine_handle<>) const noexcept {}
    [[nodiscard]] auto await_resume() const noexcept -> refrain::status {
        return status_ok();
    }
};

/// Bounded wait for the public accounting counters to return to zero after a
/// released task; used only after a barrier that already proved the body ran.
[[nodiscard]] auto wait_accounting_zero(task_group &group) -> bool {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while ((group.outstanding_tasks() != 0U || group.buffered_bytes() != 0U) &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    return group.outstanding_tasks() == 0U && group.buffered_bytes() == 0U;
}

/// Yield-spin until `predicate` holds or the bounded deadline expires.
template <typename Predicate>
[[nodiscard]] auto wait_condition(Predicate predicate,
                                  std::chrono::milliseconds timeout = 2s)
    -> bool {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!predicate() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    return predicate();
}

} // namespace

suite<"montage/async"> async_task_group_tests = [] {
    "task group cancels sleepers and checkpoints at await points"_test = [] {
        task_group group;
        gate entered;
        gate finished;
        std::atomic<int> finished_count{0};
        std::atomic<error_code> sleep_status{error_code::success};
        std::atomic<error_code> checkpoint_status{error_code::success};
        std::atomic<int> completions{0};

        expect(group
                   .spawn(
                       [&](task_context &ctx) -> task {
                           entered.set();
                           auto status = co_await ctx.sleep_for(30s);
                           sleep_status.store(status ? error_code::success
                                                     : status.error().code);
                           finished_count.fetch_add(1);
                           finished.set();
                           co_return status;
                       },
                       [&](status) { completions.fetch_add(1); })
                   .has_value());
        expect(entered.wait());

        release_latch latch;
        gate checkpoint_entered;
        gate checkpoint_finished;
        expect(group
                   .spawn(
                       [&](task_context &ctx) -> task {
                           checkpoint_entered.set();
                           latch.wait();
                           auto status = co_await ctx.checkpoint();
                           checkpoint_status.store(status
                                                       ? error_code::success
                                                       : status.error().code);
                           finished_count.fetch_add(1);
                           checkpoint_finished.set();
                           co_return status;
                       },
                       [&](status) { completions.fetch_add(1); })
                   .has_value());
        expect(checkpoint_entered.wait());
        expect(group.outstanding_tasks() == 2U);

        group.cancel();
        auto rejected =
            group.spawn([](task_context &) -> task { co_return status_ok(); });
        expect(!rejected);
        if (!rejected) {
            expect(rejected.error().code == error_code::cancelled);
        }
        latch.release();
        expect(finished.wait());
        expect(checkpoint_finished.wait());
        // stop() drains the accounting barrier after the cancelled tasks
        // return.
        auto report = group.stop(2s);
        expect(report.drained);
        expect(!report.timed_out);
        expect(group.outstanding_tasks() == 0U);
        expect(group.buffered_bytes() == 0U);
        expect(finished_count.load() == 2);
        expect(sleep_status.load() == error_code::cancelled);
        expect(checkpoint_status.load() == error_code::cancelled);
        expect(completions.load() == 0);
    };

    "task group stop drains cooperative tasks within the grace window"_test =
        [] {
            task_group group{task_group_config{
                .max_outstanding_tasks = 8,
                .max_buffered_bytes = 1024,
                .drain_grace = 1000ms,
            }};
            count_gate started{3};
            std::atomic<int> finished{0};
            std::atomic<int> completions{0};
            for (int index{0}; index < 3; ++index) {
                expect(group
                           .spawn(
                               [&](task_context &ctx) -> task {
                                   started.increment();
                                   auto status = co_await ctx.sleep_for(30s);
                                   finished.fetch_add(1);
                                   co_return status;
                               },
                               [&](status) { completions.fetch_add(1); })
                           .has_value());
            }
            expect(started.wait());
            const auto begin = std::chrono::steady_clock::now();
            auto report = group.stop();
            const auto elapsed = std::chrono::steady_clock::now() - begin;
            expect(report.drained);
            expect(!report.timed_out);
            expect(report.outstanding == 0U);
            expect(elapsed < 1s);
            expect(group.outstanding_tasks() == 0U);
            expect(group.buffered_bytes() == 0U);
            expect(!group.active());
            expect(finished.load() == 3);
            expect(completions.load() == 0);
        };

    "task group stop times out within the grace bound and destroys suspended frames"_test =
        [] {
            task_group group{task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 50ms,
            }};
            gate entered;
            gate destroyed;
            std::atomic<int> completions{0};
            struct suspended_guard {
                gate *destroyed;
                ~suspended_guard() { destroyed->set(); }
            };
            expect(group
                       .spawn(
                           [&](task_context &) -> task {
                               suspended_guard guard{&destroyed};
                               entered.set();
                               auto status = co_await suspend_without_resume{};
                               co_return status;
                           },
                           [&](status) { completions.fetch_add(1); }, 32)
                       .has_value());
            expect(entered.wait());
            const auto begin = std::chrono::steady_clock::now();
            auto report = group.stop(50ms);
            const auto elapsed = std::chrono::steady_clock::now() - begin;
            expect(!report.drained);
            expect(report.timed_out);
            expect(report.outstanding == 1U);
            expect(report.failure.has_value());
            if (report.failure.has_value()) {
                expect(report.failure->code == error_code::timeout);
            }
            expect(elapsed < 1s);
            expect(destroyed.is_set());
            expect(group.outstanding_tasks() == 0U);
            expect(group.buffered_bytes() == 0U);
            expect(!group.active());
            expect(completions.load() == 0);
        };

    "activation stop timeout quarantines and still unwinds its effects"_test =
        [] {
            kernel::service_registry registry;
            scope owner{registry, affinity::current()};
            activation_manager manager{owner};
            std::atomic<int> disposed{0};
            std::atomic<bool> frame_destroyed{false};
            submod_descriptor descriptor{
                .id = "test:async-mod",
                .mod_id = "test",
                .declaration_index = 0,
            };
            descriptor.apply = [&](scope &frame, std::string_view) -> status {
                auto effect = frame.effect(
                    [&]() -> status {
                        disposed.fetch_add(1);
                        return status_ok();
                    },
                    registration_kind::command, "async-effect", "test");
                return frame.retain(std::move(effect));
            };
            auto registered = manager.register_submod(std::move(descriptor));
            expect(registered.has_value());
            if (!registered) {
                return;
            }
            auto *mod = *registered;
            expect(manager.activate().has_value());
            mod->tasks().configure(task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 50ms,
            });
            gate entered;
            struct suspended_guard {
                std::atomic<bool> *destroyed;
                ~suspended_guard() { destroyed->store(true); }
            };
            expect(mod->tasks()
                       .spawn(
                           [&](task_context &) -> task {
                               suspended_guard guard{&frame_destroyed};
                               entered.set();
                               auto status = co_await suspend_without_resume{};
                               co_return status;
                           },
                           [](status) {})
                       .has_value());
            expect(entered.wait());
            const auto old_generation = mod->tasks().generation();
            auto report = manager.stop("test:async-mod");
            expect(!report.ok());
            expect(!report.errors.empty());
            if (!report.errors.empty()) {
                expect(report.errors.front().code == error_code::timeout);
            }
            expect(mod->state() == activation_state::quarantined);
            expect(disposed.load() == 1);
            expect(mod->effect_ids().empty());
            expect(frame_destroyed.load());
            expect(mod->tasks().outstanding_tasks() == 0U);

            // Retrying rebuilds the activation with a fresh task generation.
            expect(manager.retry_quarantined().has_value());
            expect(mod->state() == activation_state::active);
            expect(mod->tasks().active());
            expect(mod->tasks().generation() > old_generation);
            gate completed;
            std::atomic<int> completions{0};
            expect(mod->tasks()
                       .spawn(
                           [](task_context &ctx) -> task {
                               auto status = co_await ctx.checkpoint();
                               co_return status;
                           },
                           [&](status) {
                               completions.fetch_add(1);
                               completed.set();
                           })
                       .has_value());
            expect(completed.wait());
            expect(completions.load() == 1);
            expect(mod->tasks().stop(2s).drained);
        };

    "task group retire wakes tasks with stale and discards completions"_test =
        [] {
            task_group group;
            gate entered;
            gate finished;
            std::atomic<error_code> observed{error_code::success};
            std::atomic<int> completions{0};
            const auto initial_generation = group.generation();
            expect(group
                       .spawn(
                           [&](task_context &ctx) -> task {
                               entered.set();
                               auto status = co_await ctx.sleep_for(30s);
                               auto check = ctx.validate();
                               observed.store(check ? error_code::success
                                                    : check.error().code);
                               finished.set();
                               co_return status;
                           },
                           [&](status) { completions.fetch_add(1); })
                       .has_value());
            expect(entered.wait());
            group.retire();
            expect(finished.wait());
            expect(group.stop(2s).drained);
            expect(observed.load() == error_code::stale);
            expect(completions.load() == 0);
            expect(group.generation() > initial_generation);

            group.reopen();
            expect(group.active());
            expect(group.generation() > initial_generation);
            gate completed;
            expect(group
                       .spawn([](task_context &ctx)
                                  -> task { co_return ctx.validate(); },
                              [&](status) {
                                  completions.fetch_add(1);
                                  completed.set();
                              })
                       .has_value());
            expect(completed.wait());
            expect(completions.load() == 1);
            expect(group.stop(2s).drained);
        };

    "concurrent stop calls drain running tasks without losing accounting"_test =
        [] {
            task_group group{task_group_config{
                .max_outstanding_tasks = 32,
                .max_buffered_bytes = 4096,
                .drain_grace = 2000ms,
            }};
            constexpr int task_count{16};
            count_gate started{task_count};
            count_gate finished{task_count};
            std::atomic<int> completions{0};
            for (int index{0}; index < task_count; ++index) {
                expect(group
                           .spawn(
                               [&](task_context &ctx) -> task {
                                   started.increment();
                                   auto status = co_await ctx.sleep_for(60s);
                                   finished.increment();
                                   co_return status;
                               },
                               [&](status) { completions.fetch_add(1); })
                           .has_value());
            }
            expect(started.wait());
            constexpr int stopper_count{4};
            std::vector<task_group_report> reports(stopper_count);
            std::vector<std::thread> stoppers;
            stoppers.reserve(stopper_count);
            std::atomic<bool> go{false};
            for (int index{0}; index < stopper_count; ++index) {
                stoppers.emplace_back([&, index] {
                    while (!go.load(std::memory_order_acquire)) {
                        std::this_thread::yield();
                    }
                    reports[static_cast<std::size_t>(index)] = group.stop(2s);
                });
            }
            go.store(true, std::memory_order_release);
            for (auto &thread : stoppers) {
                thread.join();
            }
            expect(finished.wait());
            for (const auto &report : reports) {
                expect(report.drained);
                expect(!report.timed_out);
                expect(report.outstanding == 0U);
            }
            expect(group.outstanding_tasks() == 0U);
            expect(group.buffered_bytes() == 0U);
            expect(completions.load() == 0);
        };

    "task group enforces outstanding and buffered byte limits and recovers"_test =
        [] {
            task_group group{task_group_config{
                .max_outstanding_tasks = 2,
                .max_buffered_bytes = 64,
                .drain_grace = 1000ms,
            }};
            gate entered;
            release_latch latch;
            count_gate completed{2};
            std::atomic<int> completions{0};
            std::atomic<error_code> reserve_code{error_code::success};
            std::atomic<std::size_t> observed_bytes{0};
            expect(group
                       .spawn(
                           [&](task_context &ctx) -> task {
                               auto reserved = ctx.reserve_bytes(16);
                               if (!reserved) {
                                   reserve_code.store(reserved.error().code);
                               }
                               observed_bytes.store(ctx.buffered_bytes());
                               auto over = ctx.reserve_bytes(1);
                               if (!over) {
                                   reserve_code.store(over.error().code);
                               }
                               entered.set();
                               latch.wait();
                               ctx.release_bytes(16);
                               co_return status_ok();
                           },
                           [&](status) {
                               completions.fetch_add(1);
                               completed.increment();
                           },
                           48)
                       .has_value());
            expect(entered.wait());
            expect(group.outstanding_tasks() == 1U);
            expect(group.buffered_bytes() == 64U);
            expect(observed_bytes.load() == 64U);
            expect(reserve_code.load() == error_code::limit_exceeded);

            auto rejected_bytes = group.spawn(
                [](task_context &) -> task { co_return status_ok(); }, {}, 1);
            expect(!rejected_bytes);
            if (!rejected_bytes) {
                expect(rejected_bytes.error().code ==
                       error_code::limit_exceeded);
            }
            expect(group.outstanding_tasks() == 1U);
            expect(group.buffered_bytes() == 64U);

            expect(
                group
                    .spawn(
                        [&](task_context &) -> task { co_return status_ok(); },
                        [&](status) {
                            completions.fetch_add(1);
                            completed.increment();
                        })
                    .has_value());
            expect(group.outstanding_tasks() == 2U);
            auto rejected_tasks = group.spawn(
                [](task_context &) -> task { co_return status_ok(); }, {}, 0);
            expect(!rejected_tasks);
            if (!rejected_tasks) {
                expect(rejected_tasks.error().code ==
                       error_code::limit_exceeded);
            }
            expect(group.outstanding_tasks() == 2U);
            expect(group.buffered_bytes() == 64U);

            latch.release();
            expect(completed.wait());
            // Wait for both task frames to finish accounting.
            expect(group.stop(2s).drained);
            expect(group.outstanding_tasks() == 0U);
            expect(group.buffered_bytes() == 0U);
            expect(completions.load() == 2);

            group.configure(task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 64,
                .drain_grace = 1000ms,
            });
            expect(group.config().max_buffered_bytes == 64U);
            group.reopen();
            gate recovered;
            expect(
                group
                    .spawn(
                        [](task_context &) -> task { co_return status_ok(); },
                        [&](status) { recovered.set(); }, 64)
                    .has_value());
            expect(recovered.wait());
            expect(group.stop(2s).drained);
            expect(group.buffered_bytes() == 0U);
        };

    "scope stop_tasks drains cooperative work and records timeout"_test = [] {
        kernel::service_registry registry;
        std::atomic<int> disposed{0};
        auto owned = std::make_unique<scope>(registry, affinity::current());
        auto effect = owned->effect(
            [&]() -> status {
                disposed.fetch_add(1);
                return status_ok();
            },
            registration_kind::command, "scope-effect", "test");
        expect(owned->retain(std::move(effect)).has_value());

        gate started;
        gate task_finished;
        expect(owned->tasks()
                   .spawn(
                       [&](task_context &ctx) -> task {
                           started.set();
                           auto status = co_await ctx.sleep_for(30s);
                           task_finished.set();
                           co_return status;
                       },
                       [](status) {})
                   .has_value());
        expect(started.wait());
        auto drained = owned->stop_tasks(1s);
        expect(drained.drained);
        expect(!drained.timed_out);
        expect(task_finished.wait());
        expect(disposed.load() == 0);
        expect(owned->unwind_report().errors.empty());

        owned->tasks().configure(task_group_config{
            .max_outstanding_tasks = 4,
            .max_buffered_bytes = 1024,
            .drain_grace = 50ms,
        });
        owned->tasks().reopen();
        gate entered;
        gate destroyed;
        struct suspended_guard {
            gate *destroyed;
            ~suspended_guard() { destroyed->set(); }
        };
        expect(owned->tasks()
                   .spawn(
                       [&](task_context &) -> task {
                           suspended_guard guard{&destroyed};
                           entered.set();
                           auto status = co_await suspend_without_resume{};
                           co_return status;
                       },
                       [](status) {})
                   .has_value());
        expect(entered.wait());
        const auto begin = std::chrono::steady_clock::now();
        auto timed_out = owned->stop_tasks(50ms);
        const auto elapsed = std::chrono::steady_clock::now() - begin;
        expect(!timed_out.drained);
        expect(timed_out.timed_out);
        expect(elapsed < 1s);
        expect(destroyed.is_set());
        expect(owned->tasks().outstanding_tasks() == 0U);
        expect(disposed.load() == 0);
        bool recorded_timeout{false};
        for (const auto &failure : owned->unwind_report().errors) {
            if (failure.code == error_code::timeout) {
                recorded_timeout = true;
            }
        }
        expect(recorded_timeout);

        owned.reset();
        expect(disposed.load() == 1);
    };

    "scope destruction destroys suspended frames before releasing effects"_test =
        [] {
            kernel::service_registry registry;
            struct probe_state {
                std::atomic<bool> alive{true};
                std::atomic<int> touches{0};
                std::atomic<int> resumed_after_await{0};
                std::atomic<int> guard_release_code{-1};
                std::atomic<int> guard_disposed{0};
                std::atomic<bool> guard_observed_scope_alive{false};
                gate t2_started;
                gate t2_destroyed;
            } probe;

            auto owned = std::make_unique<scope>(registry, affinity::current());
            scope *raw_scope = owned.get();
            owned->tasks().configure(task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 50ms,
            });
            auto effect = owned->effect(
                [&]() -> status {
                    probe.alive.store(false);
                    return status_ok();
                },
                registration_kind::command, "scope-effect", "test");
            expect(owned->retain(std::move(effect)).has_value());

            std::shared_ptr<std::optional<registration>>
                pending_guard_registration{};
            auto guard_effect = owned->effect(
                [&]() -> status {
                    probe.guard_disposed.fetch_add(1);
                    return status_ok();
                },
                registration_kind::command, "guard-effect", "test");
            expect(static_cast<bool>(guard_effect));
            if (guard_effect) {
                pending_guard_registration =
                    std::make_shared<std::optional<registration>>();
                pending_guard_registration->emplace(std::move(guard_effect));
            }

            // Frame-local destructor touches the live scope and releases a
            // registration; synchronous timeout cleanup must run it on this
            // thread before stop returns and before effects unwind.
            struct scope_touch_guard {
                probe_state *probe;
                scope *scope_ptr;
                std::shared_ptr<std::optional<registration>> pending;
                ~scope_touch_guard() {
                    if (pending && pending->has_value()) {
                        auto released = (*pending)->release();
                        probe->guard_release_code.store(
                            released ? 0
                                     : static_cast<int>(released.error().code));
                    } else {
                        probe->guard_release_code.store(0);
                    }
                    (void)scope_ptr->name();
                    (void)scope_ptr->domain();
                    probe->guard_observed_scope_alive.store(
                        probe->alive.load());
                    probe->t2_destroyed.set();
                }
            };

            expect(owned->tasks()
                       .spawn(
                           [&](task_context &) -> task {
                               scope_touch_guard guard{
                                   &probe, raw_scope,
                                   pending_guard_registration};
                               probe.t2_started.set();
                               auto status = co_await suspend_without_resume{};
                               probe.resumed_after_await.fetch_add(1);
                               probe.touches.fetch_add(1);
                               (void)raw_scope->name();
                               co_return status;
                           },
                           [](status) {})
                       .has_value());
            expect(probe.t2_started.wait());
            // The frame guard now owns the registration, so its destruction
            // occurs while the scope is still alive.
            pending_guard_registration.reset();

            const auto begin = std::chrono::steady_clock::now();
            owned.reset();
            const auto elapsed = std::chrono::steady_clock::now() - begin;
            expect(elapsed < 1s);
            expect(!probe.alive.load());
            expect(probe.touches.load() == 0);
            expect(probe.resumed_after_await.load() == 0);
            expect(probe.t2_destroyed.is_set());
            expect(probe.guard_release_code.load() == 0);
            expect(probe.guard_disposed.load() == 1);
            expect(probe.guard_observed_scope_alive.load());
        };

    "scope destruction waits for an actively executing task before releasing state"_test =
        [] {
            kernel::service_registry registry;
            struct probe_state {
                std::atomic<bool> alive{true};
                std::atomic<int> touches{0};
                std::atomic<int> resumed_after_await{0};
                std::atomic<int> guard_release_code{-1};
                std::atomic<int> guard_disposed{0};
                std::atomic<bool> guard_observed_scope_alive{false};
                std::atomic<bool> t1_scope_alive{false};
                std::atomic<bool> t1_guard_destroyed{false};
                std::atomic<error_code> last_status{error_code::success};
                gate t2_started;
                gate t2_destroyed;
                gate t1_entered;
                gate t1_finished;
                release_latch stuck;
            } probe;

            auto owned = std::make_unique<scope>(registry, affinity::current());
            scope *raw_scope = owned.get();
            owned->tasks().configure(task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 50ms,
            });
            auto effect = owned->effect(
                [&]() -> status {
                    probe.alive.store(false);
                    return status_ok();
                },
                registration_kind::command, "scope-effect", "test");
            expect(owned->retain(std::move(effect)).has_value());

            std::shared_ptr<std::optional<registration>>
                pending_guard_registration{};
            auto guard_effect = owned->effect(
                [&]() -> status {
                    probe.guard_disposed.fetch_add(1);
                    return status_ok();
                },
                registration_kind::command, "guard-effect", "test");
            expect(static_cast<bool>(guard_effect));
            if (guard_effect) {
                pending_guard_registration =
                    std::make_shared<std::optional<registration>>();
                pending_guard_registration->emplace(std::move(guard_effect));
            }

            struct scope_touch_guard {
                probe_state *probe;
                scope *scope_ptr;
                std::shared_ptr<std::optional<registration>> pending;
                ~scope_touch_guard() {
                    if (pending && pending->has_value()) {
                        auto released = (*pending)->release();
                        probe->guard_release_code.store(
                            released ? 0
                                     : static_cast<int>(released.error().code));
                    } else {
                        probe->guard_release_code.store(0);
                    }
                    (void)scope_ptr->name();
                    (void)scope_ptr->domain();
                    probe->guard_observed_scope_alive.store(
                        probe->alive.load());
                    probe->t2_destroyed.set();
                }
            };
            struct running_guard {
                probe_state *probe;
                scope *scope_ptr;
                ~running_guard() {
                    (void)scope_ptr->name();
                    probe->t1_scope_alive.store(true);
                    probe->t1_guard_destroyed.store(true);
                }
            };

            expect(owned->tasks()
                       .spawn(
                           [&](task_context &) -> task {
                               scope_touch_guard guard{
                                   &probe, raw_scope,
                                   pending_guard_registration};
                               probe.t2_started.set();
                               auto status = co_await suspend_without_resume{};
                               probe.resumed_after_await.fetch_add(1);
                               probe.touches.fetch_add(1);
                               co_return status;
                           },
                           [](status) {})
                       .has_value());
            expect(probe.t2_started.wait());
            // The frame guard now owns the registration, so its destruction
            // occurs while the scope is still alive.
            pending_guard_registration.reset();

            expect(owned->tasks()
                       .spawn(
                           [&](task_context &ctx) -> task {
                               running_guard guard{&probe, raw_scope};
                               probe.t1_entered.set();
                               probe.stuck.wait();
                               auto status = ctx.validate();
                               probe.last_status.store(
                                   status ? error_code::success
                                          : status.error().code);
                               if (status) {
                                   probe.touches.fetch_add(1);
                                   (void)raw_scope->name();
                               }
                               probe.t1_finished.set();
                               co_return status;
                           },
                           [](status) {})
                       .has_value());
            expect(probe.t1_entered.wait());

            std::atomic<bool> reset_returned{false};
            std::thread releaser{[&] {
                owned.reset();
                reset_returned.store(true);
            }};
            // The suspended frame is destroyed at grace expiry while the
            // scope teardown still waits for the active task.
            expect(probe.t2_destroyed.wait());
            expect(!reset_returned.load());
            expect(probe.alive.load());
            expect(!probe.t1_guard_destroyed.load());

            probe.stuck.release();
            expect(probe.t1_finished.wait());
            releaser.join();
            expect(reset_returned.load());
            expect(!probe.alive.load());
            expect(probe.t1_guard_destroyed.load());
            expect(probe.t1_scope_alive.load());
            expect(probe.touches.load() == 0);
            expect(probe.resumed_after_await.load() == 0);
            expect(probe.t2_destroyed.is_set());
            expect(probe.guard_release_code.load() ==
                   static_cast<int>(error_code::permission_denied));
            expect(probe.guard_disposed.load() == 1);
            expect(probe.guard_observed_scope_alive.load());
            expect(probe.last_status.load() == error_code::stale);
        };

    "completion callback keeps stop waiting until it returns"_test = [] {
        task_group group{task_group_config{
            .max_outstanding_tasks = 4,
            .max_buffered_bytes = 1024,
            .drain_grace = 1000ms,
        }};
        gate completion_started;
        gate release_completion;
        gate completion_finished;
        gate stop_calling;
        std::atomic<int> completions{0};
        std::atomic<error_code> completion_code{error_code::success};
        std::atomic<bool> stop_returned{false};
        std::atomic<bool> stop_drained{false};
        std::atomic<bool> stop_timed_out{true};
        expect(group
                   .spawn([](task_context &) -> task { co_return status_ok(); },
                          [&](status result) {
                              completion_code.store(result
                                                        ? error_code::success
                                                        : result.error().code);
                              completions.fetch_add(1);
                              completion_started.set();
                              (void)release_completion.wait();
                              completion_finished.set();
                          })
                   .has_value());
        expect(completion_started.wait());
        std::thread stopper{[&] {
            stop_calling.set();
            auto report = group.stop(2s);
            stop_drained.store(report.drained);
            stop_timed_out.store(report.timed_out);
            stop_returned.store(true);
        }};
        expect(stop_calling.wait());
        for (int index{0}; index < 1000 && !stop_returned.load(); ++index) {
            std::this_thread::yield();
        }
        expect(!stop_returned.load());
        release_completion.set();
        stopper.join();
        expect(stop_returned.load());
        expect(completion_finished.wait());
        expect(stop_drained.load());
        expect(!stop_timed_out.load());
        expect(completions.load() == 1);
        expect(completion_code.load() == error_code::success);
        expect(!group.active());
        auto rejected =
            group.spawn([](task_context &) -> task { co_return status_ok(); });
        expect(!rejected);
        if (!rejected) {
            expect(rejected.error().code == error_code::cancelled);
        }
    };

    "cancel waits for an in-flight completion callback before returning"_test =
        [] {
            task_group group{task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 1000ms,
            }};
            gate completion_started;
            gate release_completion;
            gate completion_finished;
            gate cancel_calling;
            std::atomic<int> completions{0};
            std::atomic<bool> cancel_returned{false};
            expect(
                group
                    .spawn(
                        [](task_context &) -> task { co_return status_ok(); },
                        [&](status) {
                            completions.fetch_add(1);
                            completion_started.set();
                            (void)release_completion.wait();
                            completion_finished.set();
                        })
                    .has_value());
            expect(completion_started.wait());
            std::thread canceller{[&] {
                cancel_calling.set();
                group.cancel();
                cancel_returned.store(true);
            }};
            expect(cancel_calling.wait());
            for (int index{0}; index < 1000 && !cancel_returned.load();
                 ++index) {
                std::this_thread::yield();
            }
            expect(!cancel_returned.load());
            release_completion.set();
            canceller.join();
            expect(cancel_returned.load());
            expect(completion_finished.wait());
            expect(completions.load() == 1);
            auto rejected = group.spawn(
                [](task_context &) -> task { co_return status_ok(); });
            expect(!rejected);
            if (!rejected) {
                expect(rejected.error().code == error_code::cancelled);
            }
            expect(group.stop(2s).drained);
        };

    "retire waits for a running completion and discards later tasks"_test = [] {
        task_group group{task_group_config{
            .max_outstanding_tasks = 4,
            .max_buffered_bytes = 1024,
            .drain_grace = 1000ms,
        }};
        gate completion_started;
        gate release_completion;
        gate completion_finished;
        gate retire_calling;
        gate second_started;
        gate second_finished;
        std::atomic<int> completions{0};
        std::atomic<int> second_completions{0};
        std::atomic<bool> retire_returned{false};
        std::atomic<error_code> second_status{error_code::success};
        expect(group
                   .spawn(
                       [&](task_context &ctx) -> task {
                           second_started.set();
                           auto status = co_await ctx.sleep_for(30s);
                           second_status.store(status ? error_code::success
                                                      : status.error().code);
                           second_finished.set();
                           co_return status;
                       },
                       [&](status) { second_completions.fetch_add(1); })
                   .has_value());
        expect(second_started.wait());
        expect(group
                   .spawn([](task_context &) -> task { co_return status_ok(); },
                          [&](status) {
                              completions.fetch_add(1);
                              completion_started.set();
                              (void)release_completion.wait();
                              completion_finished.set();
                          })
                   .has_value());
        expect(completion_started.wait());
        std::thread retirer{[&] {
            retire_calling.set();
            group.retire();
            retire_returned.store(true);
        }};
        expect(retire_calling.wait());
        for (int index{0}; index < 1000 && !retire_returned.load(); ++index) {
            std::this_thread::yield();
        }
        expect(!retire_returned.load());
        release_completion.set();
        retirer.join();
        expect(retire_returned.load());
        expect(completion_finished.wait());
        expect(completions.load() == 1);
        expect(second_finished.wait());
        expect(second_status.load() == error_code::stale);
        expect(second_completions.load() == 0);
        expect(group.stop(2s).drained);
        expect(group.outstanding_tasks() == 0U);
    };

    "timeout destroys suspended frames while waiting for an actively running task"_test =
        [] {
            task_group group{task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 50ms,
            }};
            gate suspended_started;
            gate suspended_destroyed;
            gate running_entered;
            gate running_finished;
            gate running_guard_destroyed;
            release_latch latch;
            std::atomic<bool> suspended_touched{false};
            std::atomic<error_code> running_status{error_code::success};
            std::atomic<int> completions{0};
            std::atomic<bool> stop_returned{false};
            task_group_report report{};
            struct suspended_guard {
                gate *destroyed;
                ~suspended_guard() { destroyed->set(); }
            };
            struct running_guard {
                gate *destroyed;
                ~running_guard() { destroyed->set(); }
            };
            expect(group
                       .spawn(
                           [&](task_context &) -> task {
                               suspended_guard guard{&suspended_destroyed};
                               suspended_started.set();
                               auto status = co_await suspend_without_resume{};
                               suspended_touched.store(true);
                               co_return status;
                           },
                           [&](status) { completions.fetch_add(1); })
                       .has_value());
            expect(suspended_started.wait());
            expect(group
                       .spawn(
                           [&](task_context &ctx) -> task {
                               running_guard guard{&running_guard_destroyed};
                               running_entered.set();
                               latch.wait();
                               auto status = ctx.validate();
                               running_status.store(status
                                                        ? error_code::success
                                                        : status.error().code);
                               running_finished.set();
                               co_return status;
                           },
                           [&](status) { completions.fetch_add(1); })
                       .has_value());
            expect(running_entered.wait());
            std::thread stopper{[&] {
                report = group.stop(50ms);
                stop_returned.store(true);
            }};
            // The grace timeout destroys the suspended frame even though the
            // active task still blocks the strand.
            expect(suspended_destroyed.wait());
            expect(wait_condition(
                [&] { return group.outstanding_tasks() == 1U; }));
            expect(!stop_returned.load());
            expect(!suspended_touched.load());
            expect(!running_guard_destroyed.is_set());

            latch.release();
            expect(running_finished.wait());
            stopper.join();
            expect(stop_returned.load());
            expect(!report.drained);
            expect(report.timed_out);
            expect(report.outstanding == 2U);
            expect(running_status.load() == error_code::stale);
            expect(running_guard_destroyed.is_set());
            expect(wait_accounting_zero(group));
            expect(completions.load() == 0);
        };

    "timeout destroys a sleeping task while a queued resume runs"_test = [] {
        task_group group{task_group_config{
            .max_outstanding_tasks = 4,
            .max_buffered_bytes = 1024,
            .drain_grace = 50ms,
        }};
        gate sleeping_started;
        gate active_entered;
        gate destroy_starting;
        gate active_finished;
        release_latch release;
        std::atomic<bool> resumed{false};
        std::atomic<int> touched{0};
        std::atomic<int> completions{0};
        std::atomic<bool> stop_returned{false};
        task_group_report report{};
        struct destroy_signal {
            gate *signal;
            ~destroy_signal() { signal->set(); }
        };
        expect(group
                   .spawn(
                       [&](task_context &ctx) -> task {
                           auto operation = ctx.sleep_for(1ms);
                           destroy_signal signal{&destroy_starting};
                           sleeping_started.set();
                           auto status = co_await std::move(operation);
                           resumed.store(true);
                           touched.fetch_add(1);
                           co_return status;
                       },
                       [&](status) { completions.fetch_add(1); })
                   .has_value());
        expect(sleeping_started.wait());
        expect(group
                   .spawn(
                       [&](task_context &ctx) -> task {
                           active_entered.set();
                           release.wait();
                           auto status = ctx.validate();
                           active_finished.set();
                           co_return status;
                       },
                       [&](status) { completions.fetch_add(1); })
                   .has_value());
        expect(active_entered.wait());
        std::this_thread::sleep_for(10ms);
        std::thread stopper{[&] {
            report = group.stop(50ms);
            stop_returned.store(true);
        }};
        // The frame destructor signals before its task_operation detaches the
        // timer; releasing the active strand here races the queued resume
        // against that destruction.
        expect(destroy_starting.wait());
        release.release();
        expect(active_finished.wait());
        stopper.join();
        expect(stop_returned.load());
        expect(!report.drained);
        expect(report.timed_out);
        expect(!resumed.load());
        expect(touched.load() == 0);
        expect(completions.load() == 0);
        expect(wait_accounting_zero(group));
    };

    "activation timeout publishes quarantine before disposers run"_test = [] {
        kernel::service_registry registry;
        scope owner{registry, affinity::current()};
        activation_manager manager{owner};
        activation *mod{nullptr};
        std::atomic<int> disposed{0};
        std::atomic<bool> observed_quarantined{false};
        std::atomic<error_code> observed_code{error_code::success};
        std::string observed_message{};
        submod_descriptor descriptor{
            .id = "test:observed-quarantine",
            .mod_id = "test",
            .declaration_index = 0,
        };
        descriptor.apply = [&](scope &frame, std::string_view) -> status {
            auto effect = frame.effect(
                [&]() -> status {
                    if (mod != nullptr) {
                        observed_quarantined.store(
                            mod->state() == activation_state::quarantined);
                        if (mod->last_error().has_value()) {
                            observed_code.store(mod->last_error()->code);
                            observed_message = mod->last_error()->message;
                        }
                    }
                    disposed.fetch_add(1);
                    return status_ok();
                },
                registration_kind::command, "observed-effect", "test");
            return frame.retain(std::move(effect));
        };
        auto registered = manager.register_submod(std::move(descriptor));
        expect(registered.has_value());
        if (!registered) {
            return;
        }
        mod = *registered;
        expect(manager.activate().has_value());
        mod->tasks().configure(task_group_config{
            .max_outstanding_tasks = 4,
            .max_buffered_bytes = 1024,
            .drain_grace = 50ms,
        });
        gate entered;
        expect(mod->tasks()
                   .spawn(
                       [&](task_context &) -> task {
                           entered.set();
                           auto status = co_await suspend_without_resume{};
                           co_return status;
                       },
                       [](status) {})
                   .has_value());
        expect(entered.wait());
        auto report = manager.stop("test:observed-quarantine");
        expect(!report.ok());
        expect(mod->state() == activation_state::quarantined);
        expect(disposed.load() == 1);
        expect(observed_quarantined.load());
        expect(observed_code.load() == error_code::mod_error);
        expect(observed_message.find("did not drain") != std::string::npos);
        expect(mod->tasks().outstanding_tasks() == 0U);
    };

    "quarantined no-effects activation stop still cancels its tasks"_test = [] {
        kernel::service_registry registry;
        scope owner{registry, affinity::current()};
        activation_manager manager{owner};
        submod_descriptor descriptor{
            .id = "test:no-effects-quarantine",
            .mod_id = "test",
            .declaration_index = 0,
        };
        descriptor.apply = [](scope &, std::string_view) -> status {
            return status_ok();
        };
        auto registered = manager.register_submod(std::move(descriptor));
        expect(registered.has_value());
        if (!registered) {
            return;
        }
        auto *mod = *registered;
        expect(manager.activate().has_value());
        mod->quarantine("manual quarantine");
        expect(mod->state() == activation_state::quarantined);
        gate started;
        gate finished;
        std::atomic<error_code> observed{error_code::success};
        expect(mod->tasks()
                   .spawn(
                       [&](task_context &ctx) -> task {
                           started.set();
                           auto status = co_await ctx.sleep_for(30s);
                           observed.store(status ? error_code::success
                                                 : status.error().code);
                           finished.set();
                           co_return status;
                       },
                       [](status) {})
                   .has_value());
        expect(started.wait());
        auto report = mod->stop();
        expect(report.ok());
        expect(mod->state() == activation_state::quarantined);
        expect(mod->last_error().has_value());
        if (mod->last_error().has_value()) {
            expect(mod->last_error()->message.find("manual quarantine") !=
                   std::string::npos);
        }
        expect(finished.wait());
        expect(observed.load() == error_code::cancelled);
        expect(mod->tasks().outstanding_tasks() == 0U);
    };

    "stopped activation still cancels tasks after reopening its group"_test =
        [] {
            kernel::service_registry registry;
            scope owner{registry, affinity::current()};
            activation_manager manager{owner};
            submod_descriptor descriptor{
                .id = "test:stopped-with-tasks",
                .mod_id = "test",
                .declaration_index = 0,
            };
            descriptor.apply = [](scope &, std::string_view) -> status {
                return status_ok();
            };
            auto registered = manager.register_submod(std::move(descriptor));
            expect(registered.has_value());
            if (!registered) {
                return;
            }
            auto *mod = *registered;
            expect(manager.activate().has_value());
            expect(mod->stop().ok());
            expect(mod->state() == activation_state::stopped);
            mod->tasks().reopen();
            expect(mod->tasks().active());
            gate started;
            gate finished;
            std::atomic<error_code> observed{error_code::success};
            expect(mod->tasks()
                       .spawn(
                           [&](task_context &ctx) -> task {
                               started.set();
                               auto status = co_await ctx.sleep_for(30s);
                               observed.store(status ? error_code::success
                                                     : status.error().code);
                               finished.set();
                               co_return status;
                           },
                           [](status) {})
                       .has_value());
            expect(started.wait());
            expect(mod->stop().ok());
            expect(mod->state() == activation_state::stopped);
            expect(finished.wait());
            expect(observed.load() == error_code::cancelled);
            expect(mod->tasks().outstanding_tasks() == 0U);
        };

    "concurrent stop calls with different grace observe one outcome"_test = [] {
        task_group group{task_group_config{
            .max_outstanding_tasks = 4,
            .max_buffered_bytes = 1024,
            .drain_grace = 50ms,
        }};
        gate entered;
        gate destroyed;
        std::atomic<int> completions{0};
        struct suspended_guard {
            gate *destroyed;
            ~suspended_guard() { destroyed->set(); }
        };
        expect(group
                   .spawn(
                       [&](task_context &) -> task {
                           suspended_guard guard{&destroyed};
                           entered.set();
                           auto status = co_await suspend_without_resume{};
                           co_return status;
                       },
                       [&](status) { completions.fetch_add(1); })
                   .has_value());
        expect(entered.wait());
        task_group_report short_report{};
        task_group_report long_report{};
        std::thread first{[&] { short_report = group.stop(50ms); }};
        expect(wait_condition([&] { return group.cancelled(); }));
        std::thread second{[&] { long_report = group.stop(1000ms); }};
        first.join();
        second.join();
        expect(!short_report.drained);
        expect(short_report.timed_out);
        expect(!long_report.drained);
        expect(long_report.timed_out);
        expect(long_report.outstanding == short_report.outstanding);
        expect(short_report.outstanding == 1U);
        expect(long_report.failure.has_value());
        if (long_report.failure.has_value()) {
            expect(long_report.failure->code == error_code::timeout);
        }
        expect(destroyed.is_set());
        expect(wait_accounting_zero(group));
        expect(completions.load() == 0);
    };

    "concurrent spawn and stop keep task and byte accounting balanced"_test =
        [] {
            task_group group{task_group_config{
                .max_outstanding_tasks = 256,
                .max_buffered_bytes = 4096,
                .drain_grace = 1000ms,
            }};
            constexpr int spawner_count{4};
            std::barrier start{spawner_count + 1};
            std::atomic<int> accepted{0};
            std::atomic<int> rejected{0};
            std::atomic<int> unexpected{0};
            std::atomic<int> completions{0};
            std::vector<std::thread> spawners;
            spawners.reserve(spawner_count);
            for (int index{0}; index < spawner_count; ++index) {
                spawners.emplace_back([&] {
                    start.arrive_and_wait();
                    for (int item{0}; item < 32; ++item) {
                        auto status = group.spawn(
                            [](task_context &ctx) -> task {
                                auto result = co_await ctx.sleep_for(30s);
                                co_return result;
                            },
                            [&](refrain::status) { completions.fetch_add(1); },
                            8);
                        if (status) {
                            accepted.fetch_add(1);
                        } else if (status.error().code ==
                                   error_code::cancelled) {
                            rejected.fetch_add(1);
                        } else {
                            unexpected.fetch_add(1);
                        }
                    }
                });
            }
            task_group_report report{};
            start.arrive_and_wait();
            report = group.stop(2s);
            for (auto &thread : spawners) {
                thread.join();
            }
            expect(report.drained);
            expect(!report.timed_out);
            expect(unexpected.load() == 0);
            expect(accepted.load() + rejected.load() == spawner_count * 32);
            expect(group.outstanding_tasks() == 0U);
            expect(group.buffered_bytes() == 0U);
            expect(completions.load() == 0);
        };

    "stop called from a task body retires without waiting for itself"_test =
        [] {
            task_group group{task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 1000ms,
            }};
            gate entered;
            gate finished;
            std::atomic<bool> stop_returned{false};
            std::atomic<bool> stop_drained{true};
            std::atomic<bool> stop_timed_out{false};
            std::atomic<int> completions{0};
            expect(group
                       .spawn(
                           [&](task_context &ctx) -> task {
                               entered.set();
                               auto report = group.stop(2s);
                               stop_drained.store(report.drained);
                               stop_timed_out.store(report.timed_out);
                               stop_returned.store(true);
                               auto status = ctx.validate();
                               finished.set();
                               co_return status;
                           },
                           [&](status) { completions.fetch_add(1); })
                       .has_value());
            expect(entered.wait());
            expect(finished.wait());
            expect(stop_returned.load());
            expect(!stop_drained.load());
            expect(stop_timed_out.load());
            expect(wait_accounting_zero(group));
            expect(completions.load() == 0);
            expect(!group.active());
        };

    "external stop waits for a task that stopped its group and then blocked"_test =
        [] {
            task_group group{task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 20ms,
            }};
            gate stop_returned;
            gate finished;
            gate external_calling;
            release_latch release;
            std::atomic<bool> internal_timed_out{false};
            std::atomic<bool> external_returned{false};
            std::atomic<int> completions{0};
            task_group_report external_report{};
            expect(group
                       .spawn(
                           [&](task_context &ctx) -> task {
                               auto report = group.stop(2s);
                               internal_timed_out.store(report.timed_out);
                               stop_returned.set();
                               release.wait();
                               auto status = ctx.validate();
                               finished.set();
                               co_return status;
                           },
                           [&](status) { completions.fetch_add(1); })
                       .has_value());
            expect(stop_returned.wait());
            expect(internal_timed_out.load());
            std::thread external{[&] {
                external_calling.set();
                external_report = group.stop(20ms);
                external_returned.store(true);
            }};
            expect(external_calling.wait());
            std::this_thread::sleep_for(60ms);
            expect(!external_returned.load());
            release.release();
            expect(finished.wait());
            external.join();
            expect(external_returned.load());
            expect(!external_report.drained);
            expect(external_report.timed_out);
            expect(wait_accounting_zero(group));
            expect(completions.load() == 0);
        };

    "external stop waits for a callback that stopped its group and then blocked"_test =
        [] {
            task_group group{task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 20ms,
            }};
            gate stop_returned;
            gate callback_finished;
            gate external_calling;
            release_latch release;
            std::atomic<bool> internal_timed_out{false};
            std::atomic<bool> external_returned{false};
            std::atomic<int> completions{0};
            task_group_report external_report{};
            expect(
                group
                    .spawn(
                        [](task_context &) -> task { co_return status_ok(); },
                        [&](status) {
                            completions.fetch_add(1);
                            auto report = group.stop(2s);
                            internal_timed_out.store(report.timed_out);
                            stop_returned.set();
                            release.wait();
                            callback_finished.set();
                        })
                    .has_value());
            expect(stop_returned.wait());
            expect(internal_timed_out.load());
            std::thread external{[&] {
                external_calling.set();
                external_report = group.stop(20ms);
                external_returned.store(true);
            }};
            expect(external_calling.wait());
            std::this_thread::sleep_for(40ms);
            expect(!external_returned.load());
            release.release();
            expect(callback_finished.wait());
            external.join();
            expect(external_returned.load());
            expect(external_report.drained);
            expect(!external_report.timed_out);
            expect(wait_accounting_zero(group));
            expect(completions.load() == 1);
        };

    "completion callbacks can stop each other's groups without deadlock"_test =
        [] {
            task_group first{task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 20ms,
            }};
            task_group second{task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 20ms,
            }};
            std::barrier callbacks_ready{2};
            std::atomic<int> callbacks_finished{0};
            gate both_returned;
            expect(
                first
                    .spawn(
                        [](task_context &) -> task { co_return status_ok(); },
                        [&](status) {
                            callbacks_ready.arrive_and_wait();
                            (void)second.stop(2s);
                            if (callbacks_finished.fetch_add(1) + 1 == 2) {
                                both_returned.set();
                            }
                        })
                    .has_value());
            expect(
                second
                    .spawn(
                        [](task_context &) -> task { co_return status_ok(); },
                        [&](status) {
                            callbacks_ready.arrive_and_wait();
                            (void)first.stop(2s);
                            if (callbacks_finished.fetch_add(1) + 1 == 2) {
                                both_returned.set();
                            }
                        })
                    .has_value());
            expect(both_returned.wait());
            expect(first.stop(2s).drained);
            expect(second.stop(2s).drained);
            expect(wait_accounting_zero(first));
            expect(wait_accounting_zero(second));
        };

    "external stop resolves cross-group callback waits without deadlock"_test =
        [] {
            for (const bool cancel_wait : {false, true}) {
                task_group first{task_group_config{
                    .max_outstanding_tasks = 4,
                    .max_buffered_bytes = 1024,
                    .drain_grace = 20ms,
                }};
                task_group second{task_group_config{
                    .max_outstanding_tasks = 4,
                    .max_buffered_bytes = 1024,
                    .drain_grace = 20ms,
                }};
                count_gate callbacks_ready{2};
                gate external_calling;
                gate release_first_callback;
                gate first_in_second_stop;
                gate second_callback_returned;
                std::atomic<int> completions{0};
                task_group_report external_report{};
                task_group_report second_stop_report{};
                task_group_report nested_stop_report{};
                expect(first
                           .spawn([](task_context &)
                                      -> task { co_return status_ok(); },
                                  [&](status) {
                                      completions.fetch_add(1);
                                      callbacks_ready.increment();
                                      static_cast<void>(
                                          release_first_callback.wait());
                                      first_in_second_stop.set();
                                      second_stop_report = second.stop(2s);
                                  })
                           .has_value());
                expect(second
                           .spawn([](task_context &)
                                      -> task { co_return status_ok(); },
                                  [&](status) {
                                      completions.fetch_add(1);
                                      callbacks_ready.increment();
                                      static_cast<void>(
                                          first_in_second_stop.wait());
                                      std::this_thread::sleep_for(20ms);
                                      if (cancel_wait) {
                                          first.cancel();
                                      } else {
                                          nested_stop_report = first.stop(2s);
                                      }
                                      second_callback_returned.set();
                                  })
                           .has_value());
                expect(callbacks_ready.wait());
                std::thread external{[&] {
                    external_calling.set();
                    external_report = first.stop(2s);
                }};
                expect(external_calling.wait());
                std::this_thread::sleep_for(40ms);
                release_first_callback.set();
                expect(second_callback_returned.wait());
                external.join();
                expect(external_report.drained);
                expect(!external_report.timed_out);
                expect(second_stop_report.drained);
                expect(!second_stop_report.timed_out);
                if (!cancel_wait) {
                    expect(!nested_stop_report.drained);
                    expect(nested_stop_report.timed_out);
                }
                expect(wait_accounting_zero(first));
                expect(wait_accounting_zero(second));
                expect(completions.load() == 2);
            }
        };

    "tick dispatch never spawns tasks or touches the task group"_test = [] {
        kernel::service_registry registry;
        scope s{registry, affinity::current()};
        int calls{0};
        auto registration = s.register_tick_hook(
            "tick", 0,
            [&](dispatch_payload &, std::function<status()>) -> status {
                ++calls;
                return status_ok();
            },
            "test");
        expect(static_cast<bool>(registration));
        const auto initial_generation = s.tasks().generation();
        for (int index{0}; index < 200; ++index) {
            expect(s.dispatch_tick_hook("tick").has_value());
        }
        expect(calls == 200);
        expect(s.tasks().outstanding_tasks() == 0U);
        expect(s.tasks().buffered_bytes() == 0U);
        expect(s.tasks().generation() == initial_generation);
        (void)registration.release();
    };
};
