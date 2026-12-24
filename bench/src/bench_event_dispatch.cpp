// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Hot-path event hook overhead (Google Benchmark 1.10.0).
//
// The tick-path block event stays a batch-only `emit` notification. This
// benchmark models one hot-path batch pass (a 1024-entry block change batch)
// with the event published to no listener and to one no-op listener; the
// listener is the hook boundary and its relative cost is the hook overhead
// gate (<5%). It also reports the new typed dispatch cost for a single event
// with and without one listener, so the typed bus number is visible next to
// the unchanged batch path.
//
// Run with:
//   ./build/Release/bin/refrain-bench --benchmark_filter=event_
//
// A number from a local iteration build (LTO off, baseline architecture) is
// indicative only; benchmark-role numbers come from the benchmark host.

#include <refrain/contracts/services/sim.hpp>
#include <refrain/core/event.hpp>
#include <refrain/sim/world.hpp>

#include <benchmark/benchmark.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace {

namespace ev = refrain::core::events;
namespace sim = refrain::sim;
namespace sim_contract = refrain::services::sim;

constexpr std::size_t batch_size = 1024;

[[nodiscard]] auto make_changes() -> std::array<sim::block_change, batch_size> {
    std::array<sim::block_change, batch_size> changes{};
    for (std::size_t index{0}; index < changes.size(); ++index) {
        changes[index] = sim::block_change{
            .pos = sim::block_pos{.x = static_cast<std::int32_t>(index),
                                  .y = 64,
                                  .z = static_cast<std::int32_t>(index % 16)},
            .old_state = static_cast<std::uint32_t>(index),
            .new_state = static_cast<std::uint32_t>(index + 1),
        };
    }
    return changes;
}

void hot_path_batch(benchmark::State &state, bool with_hook) {
    ev::bus bus{};
    if (with_hook) {
        (void)bus.subscribe<sim::block_batch_event>(
            [](const sim::block_batch_event &event) {
                auto size{event.changes.size()};
                benchmark::DoNotOptimize(size);
            });
    }
    const auto changes{make_changes()};
    for (auto _ : state) {
        std::uint64_t checksum{0};
        for (const auto &change : changes) {
            checksum += static_cast<std::uint64_t>(change.old_state) ^
                        static_cast<std::uint64_t>(change.new_state);
        }
        const sim::block_batch_event event{.changes = changes};
        bus.publish(event);
        benchmark::DoNotOptimize(checksum);
    }
}

void typed_emit(benchmark::State &state, bool with_listener) {
    ev::typed_bus bus{};
    if (with_listener) {
        (void)bus.subscribe<sim_contract::tick_event>(
            [](const sim_contract::tick_event &event) {
                auto tick{event.tick};
                benchmark::DoNotOptimize(tick);
                return refrain::status_ok();
            });
    }
    for (auto _ : state) {
        const sim_contract::tick_event event{.tick = 42};
        auto result{bus.dispatch_emit(event)};
        benchmark::DoNotOptimize(result);
    }
}

} // namespace

BENCHMARK_CAPTURE(hot_path_batch, no_hook, false);
BENCHMARK_CAPTURE(hot_path_batch, one_hook, true);
BENCHMARK_CAPTURE(typed_emit, no_listener, false);
BENCHMARK_CAPTURE(typed_emit, one_listener, true);
