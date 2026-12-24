// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Deterministic ECS baseline at 1k and 10k runtime entities, plus the player
// adapter path that session and network code uses.
//
// The `ecs_baseline/tick` cases take (entities, players). Each player is
// registered with 36 inventory slots and its `player_state*` pointer is held by
// the fixture before timing, matching the runtime's adapter usage. The
// `ecs_baseline/player_lookup` case walks 100 players by connection, which
// exercises the adapter's per-lookup synchronisation cost. The entity-store
// allocation counters are reported when the private store header is available.
//
// Run with:
//   ./build/Release/bin/refrain-bench --benchmark_filter=ecs_baseline
//
// A number from a local iteration build (LTO off, baseline architecture) is
// indicative only; authoritative baseline numbers come from the benchmark
// host with LTO and x86-64-v3 or v4.

#if __has_include("sim/entity_store.hpp")
#include "sim/entity_store.hpp"
#define REFRAIN_ECS_COUNTERS 1
#endif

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
#include <vector>

namespace {

namespace sim = refrain::sim;
namespace world = refrain::world;

struct baseline_world {
    std::filesystem::path directory{};
    std::optional<sim::world> opened{};
    std::vector<sim::player_state *> held_players{};

    explicit baseline_world(std::size_t entities, std::size_t players)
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
        for (std::size_t index{0}; index < players; ++index) {
            const auto id{opened->add_player(sim::player_table::registration{
                .connection = index + 1,
                .name = "bench-" + std::to_string(index),
                .world = "overworld",
                .y = 64.0,
                .inventory_slots = 36,
            })};
            if (id) {
                held_players.push_back(opened->player(*id));
            }
        }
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

[[nodiscard]] auto ecs_allocations(const baseline_world &fixture)
    -> std::uint64_t {
#if defined(REFRAIN_ECS_COUNTERS)
    return fixture.opened->entity_store().allocation_count();
#else
    static_cast<void>(fixture);
    return 0;
#endif
}

[[nodiscard]] auto query_rebuilds(const baseline_world &fixture)
    -> std::uint64_t {
#if defined(REFRAIN_ECS_COUNTERS)
    return fixture.opened->entity_store().query_rebuilds();
#else
    static_cast<void>(fixture);
    return 0;
#endif
}

void bench_ecs_baseline_tick(benchmark::State &state) {
    const auto entities{static_cast<std::size_t>(state.range(0))};
    const auto players{static_cast<std::size_t>(state.range(1))};
    baseline_world fixture{entities, players};
    if (!fixture.opened.has_value()) {
        state.SkipWithError("the baseline world did not open");
        return;
    }
    // Warm the query caches so steady-state measurements do not include the
    // first structural rebuild.
    fixture.opened->tick();
    static_cast<void>(fixture.opened->state_hash());
    const auto alloc_before{ecs_allocations(fixture)};
    const auto rebuilds_before{query_rebuilds(fixture)};
    for (auto _ : state) {
        fixture.opened->tick();
        benchmark::DoNotOptimize(fixture.held_players.data());
    }
    state.counters["ecs_allocs"] =
        static_cast<double>(ecs_allocations(fixture) - alloc_before);
    state.counters["query_rebuilds"] =
        static_cast<double>(query_rebuilds(fixture) - rebuilds_before);
    state.counters["entities"] = static_cast<double>(entities);
    state.counters["players"] = static_cast<double>(players);
    state.SetItemsProcessed(state.iterations() *
                            static_cast<std::int64_t>(entities + players));
}

void bench_ecs_baseline_player_lookup(benchmark::State &state) {
    const auto players{static_cast<std::size_t>(state.range(0))};
    baseline_world fixture{0, players};
    if (!fixture.opened.has_value()) {
        state.SkipWithError("the baseline world did not open");
        return;
    }
    const auto alloc_before{ecs_allocations(fixture)};
    for (auto _ : state) {
        for (std::size_t index{0}; index < players; ++index) {
            auto *record{
                fixture.opened->players().find_by_connection(index + 1)};
            benchmark::DoNotOptimize(record);
        }
    }
    state.counters["ecs_allocs"] =
        static_cast<double>(ecs_allocations(fixture) - alloc_before);
    state.counters["lookups_per_iteration"] = static_cast<double>(players);
    state.SetItemsProcessed(state.iterations() *
                            static_cast<std::int64_t>(players));
}

void bench_ecs_baseline_state_hash(benchmark::State &state) {
    const auto entities{static_cast<std::size_t>(state.range(0))};
    baseline_world fixture{entities, 0};
    if (!fixture.opened.has_value()) {
        state.SkipWithError("the baseline world did not open");
        return;
    }
    static_cast<void>(fixture.opened->state_hash());
    const auto rebuilds_before{query_rebuilds(fixture)};
    for (auto _ : state) {
        auto digest{fixture.opened->state_hash()};
        benchmark::DoNotOptimize(digest);
    }
    state.counters["query_rebuilds"] =
        static_cast<double>(query_rebuilds(fixture) - rebuilds_before);
    state.counters["entities"] = static_cast<double>(entities);
    state.SetItemsProcessed(state.iterations() *
                            static_cast<std::int64_t>(entities));
}

/// Cost of one deterministic query walk over the point-physics component set.
/// This is the inner loop shared by the player and point-physics systems.
#if defined(REFRAIN_ECS_COUNTERS)
void bench_ecs_baseline_query(benchmark::State &state) {
    const auto entities{static_cast<std::size_t>(state.range(0))};
    baseline_world fixture{entities, 0};
    if (!fixture.opened.has_value()) {
        state.SkipWithError("the baseline world did not open");
        return;
    }
    auto &store{fixture.opened->entity_store()};
    static_cast<void>(store.select<sim::detail::component::point_physics,
                                   sim::detail::component::transform,
                                   sim::detail::component::movement>());
    const auto alloc_before{ecs_allocations(fixture)};
    const auto rebuilds_before{query_rebuilds(fixture)};
    for (auto _ : state) {
        store.for_each<sim::detail::component::point_physics,
                       sim::detail::component::transform,
                       sim::detail::component::movement>(
            [](sim::entity_id, sim::detail::component::transform &position,
               sim::detail::component::movement &motion) {
                motion.vy = (motion.vy - 0.08) * 0.98;
                motion.vx *= 0.91;
                motion.vz *= 0.91;
                position.x += motion.vx;
                auto sink{position.x};
                benchmark::DoNotOptimize(sink);
            });
    }
    state.counters["ecs_allocs"] =
        static_cast<double>(ecs_allocations(fixture) - alloc_before);
    state.counters["query_rebuilds"] =
        static_cast<double>(query_rebuilds(fixture) - rebuilds_before);
    state.counters["entities"] = static_cast<double>(entities);
    state.SetItemsProcessed(state.iterations() *
                            static_cast<std::int64_t>(entities));
}
#endif

BENCHMARK(bench_ecs_baseline_tick)
    ->Args({1000, 0})
    ->Args({10000, 0})
    ->Args({1000, 100})
    ->Args({10000, 100})
    ->MinTime(1.0)
    ->Unit(benchmark::kMicrosecond);

BENCHMARK(bench_ecs_baseline_player_lookup)
    ->Arg(100)
    ->Arg(1000)
    ->MinTime(1.0)
    ->Unit(benchmark::kMicrosecond);

BENCHMARK(bench_ecs_baseline_state_hash)
    ->Arg(1000)
    ->Arg(10000)
    ->MinTime(1.0)
    ->Unit(benchmark::kMicrosecond);

#if defined(REFRAIN_ECS_COUNTERS)
BENCHMARK(bench_ecs_baseline_query)
    ->Arg(1000)
    ->Arg(10000)
    ->MinTime(1.0)
    ->Unit(benchmark::kMicrosecond);
#endif

} // namespace
