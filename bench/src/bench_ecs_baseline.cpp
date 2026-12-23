// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Deterministic ECS baseline at 1k and 10k runtime entities.
//
// Reports the cost of one `world::tick()`, the cost of one `state_hash()` and
// the number of allocations made by the entity store and its query cache over
// the measured iterations. The allocation counter is deterministic: it counts
// order insertions, query-cache rebuilds and player entity creations inside
// the sim, so it is comparable across machines and builds.
//
// Run with:
//   ./build/Release/bin/refrain-bench --benchmark_filter=ecs_baseline
//
// A number from a local iteration build (LTO off, baseline architecture) is
// indicative only; authoritative baseline numbers come from the benchmark
// host with LTO and x86-64-v3 or v4.

#include "sim/entity_store.hpp"

#include <refrain/sim/player.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/create.hpp>
#include <refrain/world/store.hpp>

#include <benchmark/benchmark.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

namespace {

namespace sim = refrain::sim;
namespace world = refrain::world;

struct baseline_world {
    std::filesystem::path directory{};
    std::optional<sim::world> opened{};

    explicit baseline_world(std::size_t entities)
        : directory{[] {
              const auto stamp{
                  std::chrono::steady_clock::now().time_since_epoch().count()};
              return std::filesystem::temp_directory_path() /
                     ("refrain-ecs-baseline-" + std::to_string(stamp));
          }()} {
        static_cast<void>(world::create_world(directory.string(), 42, "world"));
        auto created{sim::world::open(directory.string())};
        if (!created) {
            return;
        }
        opened.emplace(std::move(*created));
        static_cast<void>(opened->add_player(sim::player_table::registration{
            .connection = 1,
            .name = "bench",
            .world = "overworld",
            .y = 64.0,
            .inventory_slots = 36,
        }));
        for (std::size_t index{0}; index < entities; ++index) {
            static_cast<void>(opened->spawn_entity(
                "minecraft:pig", static_cast<double>(index) * 0.25, 64.0,
                static_cast<double>(index) * 0.5));
        }
    }

    ~baseline_world() {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }

    baseline_world(const baseline_world &) = delete;
    auto operator=(const baseline_world &) -> baseline_world & = delete;
    baseline_world(baseline_world &&) = delete;
    auto operator=(baseline_world &&) -> baseline_world & = delete;
};

void bench_ecs_baseline_tick(benchmark::State &state) {
    const auto entities{static_cast<std::size_t>(state.range(0))};
    baseline_world fixture{entities};
    if (!fixture.opened.has_value()) {
        state.SkipWithError("the baseline world did not open");
        return;
    }
    // Warm the query caches so steady-state measurements do not include the
    // first structural rebuild.
    fixture.opened->tick();
    static_cast<void>(fixture.opened->state_hash());
    const auto &store{fixture.opened->entity_store()};
    const auto alloc_before{store.allocation_count()};
    const auto rebuilds_before{store.query_rebuilds()};
    for (auto _ : state) {
        fixture.opened->tick();
        benchmark::DoNotOptimize(store.total_count());
    }
    state.counters["ecs_allocs"] =
        static_cast<double>(store.allocation_count() - alloc_before);
    state.counters["query_rebuilds"] =
        static_cast<double>(store.query_rebuilds() - rebuilds_before);
    state.counters["entities"] = static_cast<double>(entities);
    state.SetItemsProcessed(state.iterations() *
                            static_cast<std::int64_t>(entities));
}

void bench_ecs_baseline_state_hash(benchmark::State &state) {
    const auto entities{static_cast<std::size_t>(state.range(0))};
    baseline_world fixture{entities};
    if (!fixture.opened.has_value()) {
        state.SkipWithError("the baseline world did not open");
        return;
    }
    static_cast<void>(fixture.opened->state_hash());
    const auto &store{fixture.opened->entity_store()};
    const auto rebuilds_before{store.query_rebuilds()};
    for (auto _ : state) {
        auto digest{fixture.opened->state_hash()};
        benchmark::DoNotOptimize(digest);
    }
    state.counters["query_rebuilds"] =
        static_cast<double>(store.query_rebuilds() - rebuilds_before);
    state.counters["entities"] = static_cast<double>(entities);
    state.SetItemsProcessed(state.iterations() *
                            static_cast<std::int64_t>(entities));
}

BENCHMARK(bench_ecs_baseline_tick)
    ->Arg(1000)
    ->Arg(10000)
    ->MinTime(1.0)
    ->Unit(benchmark::kMicrosecond);

BENCHMARK(bench_ecs_baseline_state_hash)
    ->Arg(1000)
    ->Arg(10000)
    ->MinTime(1.0)
    ->Unit(benchmark::kMicrosecond);

} // namespace
