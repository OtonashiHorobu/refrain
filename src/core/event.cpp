// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Event bus implementation.
//
// Thread-safety contract: the bus is owned by a single thread (the owner /
// kernel thread). subscribe/unsubscribe/publish/post/dispatch must all be
// called from that thread; workers hand messages back through queues instead of
// touching the bus directly. `dispatch()` is not re-entrant: a deferred
// callback must not call dispatch() again.
//
// Mutation from inside a listener is supported: removals are deferred
// (tombstoned) until the outermost publish returns, so unsubscribing a listener
// - including the one currently running - can never shift the iteration cursor
// and skip the listener that follows it. Subscriptions added during a
// publish do not receive the in-flight event (the listener count is snapshotted
// when the publish starts); they are appended and the outermost publish
// restores dispatch order before it returns, so a listener added with a higher
// priority than the listeners already registered still runs first on the next
// publish.
//
// Event types are RTTI-free: `type_of<Event>()` in event.hpp is a compile-time
// hash of the compiler-canonical type name, so -fno-rtti builds keep working
// and the tag is stable across translation units and dynamic libraries.

#include <refrain/core/event.hpp>

#include <refrain/core/jobs.hpp>
#include <refrain/core/log.hpp>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <fmt/format.h>
#include <functional>
#include <string>
#include <utility>

namespace refrain::core::events {

namespace {

constexpr refrain::log::logger log_event{"event"};

/// Keep `listeners` in dispatch order: priority descending, subscription id
/// ascending (registration order) for equal priorities. The caller must not be
/// iterating the vector: this is either a `subscribe()` outside a publish or
/// the outermost publish, after its iteration has finished.
template <typename Entry> void sort_listeners(std::vector<Entry> &listeners) {
    std::stable_sort(listeners.begin(), listeners.end(),
                     [](const Entry &lhs, const Entry &rhs) {
                         if (lhs.priority != rhs.priority) {
                             return static_cast<std::int32_t>(lhs.priority) >
                                    static_cast<std::int32_t>(rhs.priority);
                         }
                         return lhs.id < rhs.id;
                     });
}

} // namespace

auto bus::subscribe(event_type type, listener fn, event_priority priority)
    -> subscription_id {
    const auto id{next_id_++};
    listeners_.push_back(entry{
        .id = id,
        .type = type,
        .callback = std::move(fn),
        .priority = priority,
    });
    // Keep the vector in dispatch order. During a publish the snapshot count
    // means appending is safe and the new listener misses the in-flight event;
    // the outermost publish sorts once its iteration is over instead of
    // shifting live entries now.
    if (publish_depth_ == 0) {
        sort_listeners(listeners_);
    }
    return id;
}

void bus::unsubscribe(subscription_id id) {
    // Unknown ids are a no-op so callers can turn unsubscribe into a blind
    // teardown step.
    for (auto it{listeners_.begin()}; it != listeners_.end(); ++it) {
        if (it->id != id) {
            continue;
        }
        if (publish_depth_ > 0) {
            // A publish is iterating this vector: erasing now would shift the
            // entries under the cursor and could skip the next listener.
            // Tombstone instead; the callback is released immediately so the
            // removed listener is never invoked again, and finish_publish()
            // compacts the vector once the outermost publish returns.
            it->alive = false;
            it->callback = nullptr;
            return;
        }
        listeners_.erase(it);
        return;
    }
}

auto bus::dispatch() -> std::size_t {
    auto executed{std::size_t{}};
    auto head{std::size_t{}};

    // deferred_ is re-read every iteration: events posted from a callback are
    // appended and drained by this same call, in post order (FIFO). Each task
    // is moved out before it runs, so a nested post that reallocates the vector
    // cannot invalidate the entry being executed. The per-dispatch budget stops
    // a listener that keeps re-posting from keeping the owner thread inside
    // dispatch() forever; the events still queued stay in deferred_ for the
    // next call.
    while (head < deferred_.size()) {
        if (max_events_per_dispatch_ != 0 &&
            executed >= max_events_per_dispatch_) {
            break;
        }
        auto task{std::move(deferred_[head])};
        ++head;
        if (task) {
            task();
            ++executed;
        }
    }
    // Drop only the drained prefix: events appended past the budget (or left
    // behind when a callback threw) must stay queued for the next dispatch.
    deferred_.erase(deferred_.begin(),
                    deferred_.begin() + static_cast<std::ptrdiff_t>(head));
    return executed;
}

void bus::set_max_events_per_dispatch(std::size_t max) noexcept {
    max_events_per_dispatch_ = max;
}

auto bus::pending() const noexcept -> std::size_t { return deferred_.size(); }

auto bus::listener_count(event_type type) const noexcept -> std::size_t {
    auto count{std::size_t{}};
    for (const auto &current : listeners_) {
        if (current.alive && current.type == type) {
            ++count;
        }
    }
    return count;
}

auto bus::subscribers() const noexcept -> std::size_t {
    auto count{std::size_t{}};
    for (const auto &current : listeners_) {
        if (current.alive) {
            ++count;
        }
    }
    return count;
}

void bus::clear() noexcept {
    if (publish_depth_ > 0) {
        // Called from a listener: tombstone every entry so the running publish
        // finishes without touching freed callbacks; the vector is compacted
        // once the outermost publish returns. Queued events are dropped now.
        for (auto &current : listeners_) {
            current.alive = false;
            current.callback = nullptr;
        }
        deferred_.clear();
        return;
    }
    listeners_.clear();
    deferred_.clear();
    // next_id_ is deliberately not reset: subscription ids stay unique for the
    // lifetime of the bus, so a stale id can never unsubscribe a later
    // listener.
}

void bus::publish_raw(event_type type, const void *event) {
    // Snapshot the listener count: subscriptions added by a callback must not
    // receive the event that is currently being published, and must not shift
    // the entries the loop is about to visit. The callback is copied so a
    // listener may unsubscribe itself without destroying the std::function that
    // is currently executing.
    const auto count{listeners_.size()};
    // A subscription bumps `next_id_`; comparing it with this snapshot tells
    // the outermost publish whether a listener subscribed during the dispatch
    // and therefore appended an entry out of order.
    const auto ids_before{next_id_};
    ++publish_depth_;
    std::exception_ptr failure{};
    std::size_t failed_listeners{0};
    for (std::size_t index{}; index < count && index < listeners_.size();
         ++index) {
        const auto &current{listeners_[index]};
        if (!current.alive || current.type != type) {
            continue;
        }
        const auto callback{current.callback};
        if (!callback) {
            continue; // an empty listener would throw std::bad_function_call
        }
        // A listener that throws must not take the event away from the ones
        // behind it. The first failure is recorded and the chain keeps
        // running; the exception is rethrown once every listener has seen the
        // event, so the caller still observes it. `id` is copied because the
        // callback may mutate the listener table before it throws.
        const auto id{current.id};
        try {
            callback(event);
        } catch (...) {
            ++failed_listeners;
            if (!failure) {
                failure = std::current_exception();
                log_event.error(
                    "listener {} threw while handling event type {}", id, type);
            }
        }
    }
    if (failed_listeners > 1) {
        // One summary line per publish reports the listeners hidden behind
        // the first failure without logging every failing listener on a hot
        // bus.
        log_event.error("event type {} had {} failing listeners", type,
                        failed_listeners);
    }
    finish_publish();
    if (publish_depth_ == 0 && next_id_ != ids_before) {
        // A listener subscribed while this event was being published, so its
        // entry was appended after the iterated range. The outermost publish
        // restores dispatch order once no iteration is live; a sort may
        // allocate (hard OOM), which is why this is not part of the noexcept
        // finish_publish().
        sort_listeners(listeners_);
    }
    if (failure) {
        std::rethrow_exception(failure);
    }
}

void bus::finish_publish() noexcept {
    if (publish_depth_ > 0) {
        --publish_depth_;
    }
    if (publish_depth_ != 0) {
        return; // a nested publish still owns the iteration
    }
    listeners_.erase(
        std::remove_if(listeners_.begin(), listeners_.end(),
                       [](const entry &current) { return !current.alive; }),
        listeners_.end());
}

void bus::post_raw(std::function<void()> fn) {
    deferred_.push_back(std::move(fn));
}

namespace {

[[nodiscard]] auto listener_exception_error() -> error {
    return make_error(error_code::unknown, "event listener threw an exception");
}

[[nodiscard]] auto listener_budget_error(std::size_t count, std::size_t budget)
    -> status {
    return std::unexpected{make_error(
        error_code::unsupported,
        fmt::format("event dispatch: {} listeners exceed the budget of {}",
                    count, budget))};
}

[[nodiscard]] auto fallback_job_pool() -> jobs::executor & {
    // A small process-wide pool for embeddings and tests that do not attach
    // their own executor. Two workers are enough to observe out-of-order
    // completion while keeping idle thread cost bounded.
    static jobs::executor pool{2};
    return pool;
}

} // namespace

auto aggregate_status(status aggregate, status next) -> status {
    if (!aggregate) {
        auto combined{std::move(aggregate.error())};
        if (next) {
            return std::unexpected{std::move(combined)};
        }
        combined.message += "; ";
        combined.message += next.error().message;
        return std::unexpected{std::move(combined)};
    }
    return next;
}

void dispatch_parallel_tasks(std::size_t count, jobs::executor *executor,
                             const std::function<void(std::size_t)> &task) {
    if (count == 0) {
        return;
    }
    auto &pool{executor != nullptr ? *executor : fallback_job_pool()};
    pool.parallel_for(count, 1, task);
}

void typed_bus::unsubscribe(subscription_id id) {
    const std::lock_guard lock{mutex_};
    const auto found{std::find_if(listeners_.begin(), listeners_.end(),
                                  [id](const std::shared_ptr<entry> &current) {
                                      return current->id == id;
                                  })};
    if (found == listeners_.end()) {
        return;
    }
    (*found)->alive.store(false, std::memory_order_release);
    listeners_.erase(found);
}

void typed_bus::clear() noexcept {
    const std::lock_guard lock{mutex_};
    for (auto &current : listeners_) {
        current->alive.store(false, std::memory_order_release);
    }
    listeners_.clear();
}

void typed_bus::set_max_listeners_per_dispatch(std::size_t max) noexcept {
    max_listeners_per_dispatch_.store(max, std::memory_order_relaxed);
}

void typed_bus::set_max_around_depth(std::size_t max) noexcept {
    max_around_depth_.store(max, std::memory_order_relaxed);
}

void typed_bus::set_job_executor(jobs::executor *executor) noexcept {
    job_executor_.store(executor, std::memory_order_release);
}

auto typed_bus::listener_count(event_type type) const -> std::size_t {
    const std::lock_guard lock{mutex_};
    auto count{std::size_t{}};
    for (const auto &current : listeners_) {
        if (current->alive.load(std::memory_order_acquire) &&
            current->type == type) {
            ++count;
        }
    }
    return count;
}

auto typed_bus::subscribers() const -> std::size_t {
    const std::lock_guard lock{mutex_};
    return listeners_.size();
}

auto typed_bus::snapshot(event_type type, dispatch_mode mode)
    -> std::vector<std::shared_ptr<entry>> {
    std::vector<std::shared_ptr<entry>> entries{};
    {
        const std::lock_guard lock{mutex_};
        for (const auto &current : listeners_) {
            if (current->alive.load(std::memory_order_acquire) &&
                current->type == type && current->mode == mode) {
                entries.push_back(current);
            }
        }
    }
    // Priority descending, then the registration key `(submod_id,
    // declaration_index)` ascending, with the subscription id as a stable
    // final tie-break for legacy in-order registrations.
    std::sort(entries.begin(), entries.end(),
              [](const std::shared_ptr<entry> &lhs,
                 const std::shared_ptr<entry> &rhs) {
                  if (lhs->priority != rhs->priority) {
                      return static_cast<std::int32_t>(lhs->priority) >
                             static_cast<std::int32_t>(rhs->priority);
                  }
                  if (lhs->submod_id != rhs->submod_id) {
                      return lhs->submod_id < rhs->submod_id;
                  }
                  if (lhs->declaration_index != rhs->declaration_index) {
                      return lhs->declaration_index < rhs->declaration_index;
                  }
                  return lhs->id < rhs->id;
              });
    return entries;
}

auto typed_bus::dispatch_status_erased(event_type type, dispatch_mode expected,
                                       const void *event, bool parallel)
    -> status {
    auto entries{snapshot(type, expected)};
    const auto max_listeners{
        max_listeners_per_dispatch_.load(std::memory_order_relaxed)};
    if (entries.size() > max_listeners) {
        return listener_budget_error(entries.size(), max_listeners);
    }
    if (entries.empty()) {
        return status_ok();
    }
    if (parallel) {
        // Filter removals on the owner thread before handing the immutable
        // snapshot to workers; the merge index is the surviving snapshot
        // order, never worker completion order.
        std::vector<std::shared_ptr<entry>> active{};
        active.reserve(entries.size());
        for (auto &item : entries) {
            if (item->alive.load(std::memory_order_acquire)) {
                active.push_back(std::move(item));
            }
        }
        if (active.empty()) {
            return status_ok();
        }
        std::vector<status> results(active.size(), status_ok());
        auto *const executor{job_executor_.load(std::memory_order_acquire)};
        dispatch_parallel_tasks(
            active.size(), executor, [&](std::size_t index) {
                if (!active[index]->status_fn) {
                    return;
                }
                try {
                    results[index] = active[index]->status_fn(event);
                } catch (...) {
                    // boundary: a parallel listener exception becomes an error
                    // value merged in listener order.
                    results[index] =
                        std::unexpected{listener_exception_error()};
                }
            });
        auto aggregate{status_ok()};
        for (auto &result : results) {
            aggregate =
                aggregate_status(std::move(aggregate), std::move(result));
        }
        return aggregate;
    }
    auto aggregate{status_ok()};
    for (const auto &item : entries) {
        if (!item->alive.load(std::memory_order_acquire) || !item->status_fn) {
            continue;
        }
        status called{status_ok()};
        try {
            called = item->status_fn(event);
        } catch (...) {
            // boundary: a listener exception becomes an error value and later
            // listeners still run.
            called = std::unexpected{listener_exception_error()};
        }
        aggregate = aggregate_status(std::move(aggregate), std::move(called));
    }
    return aggregate;
}

auto typed_bus::dispatch_decide_erased(event_type type, const void *event)
    -> result<contracts::event_decision> {
    auto entries{snapshot(type, dispatch_mode::decide)};
    const auto max_listeners{
        max_listeners_per_dispatch_.load(std::memory_order_relaxed)};
    if (entries.size() > max_listeners) {
        return std::unexpected{
            listener_budget_error(entries.size(), max_listeners).error()};
    }
    for (const auto &item : entries) {
        if (!item->alive.load(std::memory_order_acquire) || !item->decide_fn) {
            continue;
        }
        result<contracts::event_decision> decision{
            std::unexpected{listener_exception_error()}};
        try {
            decision = item->decide_fn(event);
        } catch (...) {
            // boundary: a decide listener exception fails the dispatch closed
            // instead of crossing the dispatch boundary.
            return std::unexpected{listener_exception_error()};
        }
        if (!decision) {
            return std::unexpected{std::move(decision.error())};
        }
        if (decision->decided) {
            return decision;
        }
    }
    return contracts::event_decision{.decided = false};
}

auto typed_bus::dispatch_around_erased(event_type type, void *request,
                                       const std::function<status()> &terminal)
    -> status {
    auto entries{snapshot(type, dispatch_mode::around)};
    const auto max_listeners{
        max_listeners_per_dispatch_.load(std::memory_order_relaxed)};
    const auto max_depth{max_around_depth_.load(std::memory_order_relaxed)};
    if (entries.size() > max_listeners) {
        return listener_budget_error(entries.size(), max_listeners);
    }
    if (entries.size() > max_depth) {
        return std::unexpected{make_error(
            error_code::unsupported,
            fmt::format("event dispatch: around chain depth {} exceeds the "
                        "limit of {}",
                        entries.size(), max_depth))};
    }
    std::function<status(std::size_t, std::size_t)> invoke =
        [&](std::size_t index, std::size_t depth) -> status {
        while (index < entries.size() &&
               !entries[index]->alive.load(std::memory_order_acquire)) {
            ++index;
        }
        if (index >= entries.size()) {
            return terminal ? terminal() : status_ok();
        }
        const next_fn next{[&, index, depth]() -> status {
            if (depth >= max_depth) {
                return std::unexpected{make_error(
                    error_code::unsupported,
                    fmt::format("event dispatch: around nesting exceeds the "
                                "limit of {}",
                                max_depth))};
            }
            return invoke(index + 1, depth + 1);
        }};
        if (!entries[index]->around_fn) {
            return next();
        }
        try {
            return entries[index]->around_fn(request, next);
        } catch (...) {
            // boundary: an around listener exception becomes an error value
            // returned to its caller in the middleware chain.
            return std::unexpected{listener_exception_error()};
        }
    };
    return invoke(0, 0);
}

auto typed_bus::dispatch_pipeline_erased(event_type type, const void *input,
                                         void *output, std::size_t size,
                                         void (*copy)(void *, const void *))
    -> status {
    auto entries{snapshot(type, dispatch_mode::pipeline)};
    const auto max_listeners{
        max_listeners_per_dispatch_.load(std::memory_order_relaxed)};
    if (entries.size() > max_listeners) {
        return listener_budget_error(entries.size(), max_listeners);
    }
    std::vector<std::byte> current(size);
    copy(current.data(), input);
    for (const auto &item : entries) {
        if (!item->alive.load(std::memory_order_acquire) ||
            !item->pipeline_fn) {
            continue;
        }
        std::vector<std::byte> next(size);
        status called{status_ok()};
        try {
            called = item->pipeline_fn(current.data(), next.data());
        } catch (...) {
            // boundary: a pipeline listener exception becomes an error value
            // and stops the value chain without propagating.
            called = std::unexpected{listener_exception_error()};
        }
        if (!called) {
            return called;
        }
        current.swap(next);
    }
    copy(output, current.data());
    return status_ok();
}

} // namespace refrain::core::events
