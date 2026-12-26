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
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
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

/// Blocking release latch waited on inside a task body to simulate a task
/// that does not reach an await point during the grace window.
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

/// Bounded wait for the public accounting counters to return to zero after a
/// released task; used only after a barrier that already proved the body ran.
[[nodiscard]] auto wait_accounting_zero(task_group &group) -> bool {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while ((group.outstanding_tasks() != 0U || group.buffered_bytes() != 0U) &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(1ms);
    }
    return group.outstanding_tasks() == 0U && group.buffered_bytes() == 0U;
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
            expect(elapsed < 500ms);
            expect(group.outstanding_tasks() == 0U);
            expect(group.buffered_bytes() == 0U);
            expect(!group.active());
            expect(finished.load() == 3);
            expect(completions.load() == 0);
        };

    "task group stop times out within the grace bound and recovers accounting"_test =
        [] {
            task_group group{task_group_config{
                .max_outstanding_tasks = 4,
                .max_buffered_bytes = 1024,
                .drain_grace = 50ms,
            }};
            gate entered;
            gate finished;
            release_latch latch;
            std::atomic<error_code> observed{error_code::success};
            std::atomic<int> completions{0};
            expect(group
                       .spawn(
                           [&](task_context &ctx) -> task {
                               entered.set();
                               latch.wait();
                               auto status = ctx.validate();
                               observed.store(status ? error_code::success
                                                     : status.error().code);
                               finished.set();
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
            expect(elapsed < 500ms);
            expect(group.outstanding_tasks() == 1U);
            expect(group.buffered_bytes() == 32U);
            expect(!group.active());

            latch.release();
            expect(finished.wait());
            expect(wait_accounting_zero(group));
            expect(observed.load() == error_code::stale);
            expect(completions.load() == 0);
        };

    "activation stop timeout quarantines and still unwinds its effects"_test =
        [] {
            kernel::service_registry registry;
            scope owner{registry, affinity::current()};
            activation_manager manager{owner};
            std::atomic<int> disposed{0};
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
            gate finished;
            release_latch latch;
            std::atomic<error_code> observed{error_code::success};
            expect(mod->tasks()
                       .spawn(
                           [&](task_context &ctx) -> task {
                               entered.set();
                               latch.wait();
                               auto status = ctx.validate();
                               observed.store(status ? error_code::success
                                                     : status.error().code);
                               finished.set();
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
            expect(mod->tasks().outstanding_tasks() == 1U);

            latch.release();
            expect(finished.wait());
            expect(wait_accounting_zero(mod->tasks()));
            expect(observed.load() == error_code::stale);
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
        gate finished;
        release_latch latch;
        expect(owned->tasks()
                   .spawn(
                       [&](task_context &ctx) -> task {
                           entered.set();
                           latch.wait();
                           auto status = ctx.validate();
                           finished.set();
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
        expect(elapsed < 500ms);
        expect(disposed.load() == 0);
        bool recorded_timeout{false};
        for (const auto &failure : owned->unwind_report().errors) {
            if (failure.code == error_code::timeout) {
                recorded_timeout = true;
            }
        }
        expect(recorded_timeout);

        latch.release();
        expect(finished.wait());
        expect(wait_accounting_zero(owned->tasks()));
        owned.reset();
        expect(disposed.load() == 1);
    };

    "scope destruction bounds shutdown and never resumes tasks after timeout"_test =
        [] {
            kernel::service_registry registry;
            struct probe_state {
                std::atomic<bool> alive{true};
                std::atomic<int> touches{0};
                std::atomic<int> resumed_after_await{0};
                std::atomic<error_code> last_status{error_code::success};
                gate t2_started;
                gate t2_destroyed;
                gate t1_entered;
                gate t1_finished;
                release_latch stuck;
            } probe;
            struct frame_guard {
                probe_state *state;
                ~frame_guard() { state->t2_destroyed.set(); }
            };

            auto owned = std::make_unique<scope>(registry, affinity::current());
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

            expect(owned->tasks()
                       .spawn(
                           [&](task_context &ctx) -> task {
                               frame_guard guard{&probe};
                               probe.t2_started.set();
                               auto status = co_await ctx.sleep_for(
                                   std::chrono::hours{1});
                               probe.resumed_after_await.fetch_add(1);
                               if (status) {
                                   probe.touches.fetch_add(1);
                                   (void)owned->name();
                               }
                               co_return status;
                           },
                           [](status) {})
                       .has_value());
            expect(probe.t2_started.wait());

            expect(owned->tasks()
                       .spawn(
                           [&](task_context &ctx) -> task {
                               probe.t1_entered.set();
                               probe.stuck.wait();
                               auto status = ctx.validate();
                               probe.last_status.store(
                                   status ? error_code::success
                                          : status.error().code);
                               if (status) {
                                   probe.touches.fetch_add(1);
                                   (void)owned->name();
                               }
                               probe.t1_finished.set();
                               co_return status;
                           },
                           [](status) {})
                       .has_value());
            expect(probe.t1_entered.wait());

            const auto begin = std::chrono::steady_clock::now();
            owned.reset();
            const auto elapsed = std::chrono::steady_clock::now() - begin;
            expect(elapsed < 500ms);
            expect(!probe.alive.load());
            expect(probe.touches.load() == 0);
            expect(probe.resumed_after_await.load() == 0);

            probe.stuck.release();
            expect(probe.t1_finished.wait());
            expect(probe.t2_destroyed.wait());
            expect(probe.last_status.load() == error_code::stale);
            expect(probe.resumed_after_await.load() == 0);
            expect(probe.touches.load() == 0);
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
