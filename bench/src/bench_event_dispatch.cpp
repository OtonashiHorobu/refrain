// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Event hook overhead at the real integration points (Google Benchmark
// 1.10.0).
//
// The 5% gate applies to changed hot paths with the hook present versus the
// same operation with no hook:
//  - the tick-path batch event: `sim::world::set_blocks` with no subscriber
//    versus one no-op `block_batch_event` subscriber;
//  - command execution: `command_bridge::execute` with no middleware versus
//    one pass-through `command_intercept` around listener;
//  - permission checks: `command_environment::query_permission` through the
//    provider-backed `permission_check` decide dispatch with no extra listener
//    versus one pass-through decide listener.
//
// The remaining benchmarks report the absolute cost of the new typed
// dispatch functions for the migrated packet-filter decide gate and the
// movement/teleport transform pipelines; they are not thresholded as a ratio
// because their baseline operation is the event dispatch itself.
//
// Run with:
//   ./build/Release/bin/refrain-bench --benchmark_filter=event_hook
//
// A number from a local iteration build (LTO off, baseline architecture) is
// indicative only; benchmark-role numbers come from the benchmark host.

#include <refrain/contracts/services/hooks.hpp>
#include <refrain/contracts/services/permissions_abi.h>
#include <refrain/core/event.hpp>
#include <refrain/net/server.hpp>
#include <refrain/permissions/client.hpp>
#include <refrain/server/command_bridge.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/chunk_codec.hpp>
#include <refrain/world/create.hpp>
#include <refrain/world/store.hpp>

#include <benchmark/benchmark.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

namespace ev = refrain::core::events;
namespace hooks = refrain::services::hooks;
namespace sim = refrain::sim;
namespace server = refrain::server;
namespace world_ns = refrain::world;

[[nodiscard]] auto scratch_directory(std::string_view name)
    -> std::filesystem::path {
    const auto stamp{
        std::chrono::steady_clock::now().time_since_epoch().count()};
    auto path{std::filesystem::temp_directory_path() /
              ("refrain-bench-event-" + std::string{name} + "-" +
               std::to_string(stamp))};
    std::error_code error;
    std::filesystem::create_directories(path, error);
    return path;
}

constexpr std::size_t batch_side = 16;
constexpr std::size_t batch_size = batch_side * batch_side;

[[nodiscard]] auto make_chunk() -> world_ns::chunk {
    world_ns::chunk chunk{};
    chunk.format_version = world_ns::chunk_format_version;
    chunk.status = world_ns::chunk_status::full;
    chunk.y_pos = 0;
    world_ns::section_record section{};
    section.y = 0;
    section.kind = world_ns::section_kind::single_value;
    section.bits_per_entry = 0;
    section.block_count = static_cast<std::uint16_t>(world_ns::section_volume);
    section.biome_kind = world_ns::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    section.palette.push_back(world_ns::palette_entry{
        .key = "minecraft:stone",
        .count = static_cast<std::uint16_t>(world_ns::section_volume),
        .state = 0,
    });
    chunk.sections.push_back(std::move(section));
    return chunk;
}

/// One hot-path batch pass: apply 256 real block mutations through
/// `sim::world::set_blocks`, toggling between two states so every call
/// publishes the batch event. The baseline still publishes to the empty bus;
/// the hook variant adds one no-op subscriber.
void hot_path_batch(benchmark::State &state, bool with_hook) {
    const auto directory{scratch_directory(with_hook ? "batch-hook" : "batch")};
    struct cleanup {
        std::filesystem::path path;
        ~cleanup() {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    } remove{directory};

    auto store{world_ns::world_store::create(directory.string())};
    if (!store) {
        state.SkipWithError("cannot create synthetic world store");
        return;
    }
    if (!store->write_chunk({0, 0}, make_chunk())) {
        state.SkipWithError("cannot write synthetic chunk");
        return;
    }
    if (!store->commit()) {
        state.SkipWithError("cannot commit synthetic world");
        return;
    }
    auto opened{sim::world::open(directory.string())};
    if (!opened) {
        state.SkipWithError("cannot open synthetic world");
        return;
    }
    auto &runtime{*opened};
    if (!runtime.ensure_chunk({0, 0})) {
        state.SkipWithError("cannot load the synthetic chunk");
        return;
    }
    const auto stone{runtime.registry().intern("minecraft:stone")};
    const auto dirt{runtime.registry().intern("minecraft:dirt")};
    std::vector<sim::block_change> changes{};
    changes.reserve(batch_size);
    for (std::size_t x{0}; x < batch_side; ++x) {
        for (std::size_t z{0}; z < batch_side; ++z) {
            changes.push_back(sim::block_change{
                .pos = {static_cast<std::int32_t>(x), 2,
                        static_cast<std::int32_t>(z)},
                .old_state = 0,
                .new_state = stone,
            });
        }
    }
    ev::subscription_id subscription{0};
    if (with_hook) {
        subscription = runtime.events().subscribe<sim::block_batch_event>(
            [](const sim::block_batch_event &event) {
                auto size{event.changes.size()};
                benchmark::DoNotOptimize(size);
            });
    }
    bool toggle{false};
    for (auto _ : state) {
        const auto next_state{toggle ? dirt : stone};
        toggle = !toggle;
        for (auto &change : changes) {
            change.new_state = next_state;
        }
        auto applied{runtime.set_blocks(changes)};
        benchmark::DoNotOptimize(applied);
    }
    if (with_hook) {
        runtime.events().unsubscribe(subscription);
    }
}

/// One command execution through the command bridge. The hook variant adds a
/// pass-through around listener; both run the real dispatcher path.
void command_path(benchmark::State &state, bool with_middleware) {
    auto environment{std::make_shared<server::command_environment>()};
    server::register_runtime_commands(environment);
    auto bridge{server::make_command_bridge(environment)};
    const refrain::net::player_identity identity{
        .connection = 7,
        .id = {},
        .name = "Bench",
        .world = "world",
    };
    ev::subscription_id subscription{0};
    if (with_middleware) {
        subscription = environment->hooks.subscribe<hooks::command_intercept>(
            [](hooks::command_intercept &event,
               ev::typed_bus::next_fn next) -> refrain::status {
                static_cast<void>(event);
                return next();
            },
            ev::event_priority::normal, "bench.mod", 0);
    }
    for (auto _ : state) {
        auto feedback{bridge.execute(identity, "help")};
        benchmark::DoNotOptimize(feedback);
    }
    if (with_middleware) {
        environment->hooks.unsubscribe(subscription);
    }
}

refrain_services_permissions_permission_result
allow_query(void *, const refrain_services_permissions_permission_query *) {
    return REFRAIN_SERVICES_PERMISSIONS_PERMISSION_RESULT_ALLOWED;
}

std::uint64_t allow_revision(void *) { return 1; }

const refrain_services_permissions_vtable provider_vtable{
    .struct_size = REFRAIN_SERVICES_PERMISSIONS_VTABLE_SIZE,
    .abi_major = REFRAIN_SERVICES_PERMISSIONS_ABI_MAJOR,
    .abi_minor = REFRAIN_SERVICES_PERMISSIONS_ABI_MINOR,
    .abi_patch = REFRAIN_SERVICES_PERMISSIONS_ABI_PATCH,
    .query = &allow_query,
    .default_result = nullptr,
    .has = nullptr,
    .revision = &allow_revision,
    .reload = nullptr,
};

/// One provider-backed permission query through the permission_check decide
/// dispatch. The hook variant adds one pass-through decide listener.
void permission_path(benchmark::State &state, bool with_listener) {
    auto environment{std::make_shared<server::command_environment>()};
    environment->remember_key(
        42U, 7U, std::string{"11111111-1111-1111-1111-111111111111"}, "Alice",
        "minecraft:overworld");
    environment->modes[7U] = refrain::net::game_mode::creative;
    server::bind_permissions(environment, provider_vtable, nullptr);
    refrain::command::player_source source{
        "Alice", 42U, refrain::command::level::admin,
        [](const refrain::command::message &) {},
        [] -> std::vector<std::string> { return {"Alice"}; }};
    ev::subscription_id subscription{0};
    if (with_listener) {
        subscription = environment->hooks.subscribe<hooks::permission_check>(
            [](const hooks::permission_check &) {
                return refrain::contracts::event_decision{.decided = false};
            },
            ev::event_priority::high, "bench.mod", 0);
    }
    for (auto _ : state) {
        auto decision{
            environment->query_permission(source, "refrain.command.gamemode")};
        benchmark::DoNotOptimize(decision);
    }
    if (with_listener) {
        environment->hooks.unsubscribe(subscription);
    }
}

/// Absolute cost of the packet-filter decide dispatch for a fixed event.
void packet_filter_dispatch(benchmark::State &state, bool with_listener) {
    ev::typed_bus bus{};
    if (with_listener) {
        (void)bus.subscribe<hooks::packet_filter>(
            [](const hooks::packet_filter &) {
                return refrain::contracts::event_decision{.decided = false};
            },
            ev::event_priority::normal, "bench.mod", 0);
    }
    hooks::packet_filter event{};
    event.connection = 1;
    event.packet_id = 0;
    event.payload_size = 24;
    for (auto _ : state) {
        auto decision{hooks::event_dispatch::decide(event, bus)};
        benchmark::DoNotOptimize(decision);
    }
}

/// Absolute cost of the movement transform pipeline for one pose.
void movement_pipeline_dispatch(benchmark::State &state, bool with_listener) {
    ev::typed_bus bus{};
    if (with_listener) {
        (void)bus.subscribe<hooks::movement_transform>(
            [](const hooks::movement_transform &event) { return event; },
            ev::event_priority::normal, "bench.mod", 0);
    }
    hooks::movement_transform event{};
    event.connection = 1;
    event.x = 4.0;
    event.y = 65.0;
    event.z = 2.0;
    event.on_ground = true;
    for (auto _ : state) {
        auto transformed{hooks::event_dispatch::pipeline(event, bus)};
        benchmark::DoNotOptimize(transformed);
    }
}

/// Absolute cost of the teleport transform pipeline for one confirmation.
void teleport_pipeline_dispatch(benchmark::State &state, bool with_listener) {
    ev::typed_bus bus{};
    if (with_listener) {
        (void)bus.subscribe<hooks::teleport_transform>(
            [](const hooks::teleport_transform &event) { return event; },
            ev::event_priority::normal, "bench.mod", 0);
    }
    hooks::teleport_transform event{};
    event.connection = 1;
    event.x = 0.0;
    event.y = 64.0;
    event.z = 0.0;
    event.reported_x = 4.0;
    event.reported_y = 65.0;
    event.reported_z = 2.0;
    for (auto _ : state) {
        auto transformed{hooks::event_dispatch::pipeline(event, bus)};
        benchmark::DoNotOptimize(transformed);
    }
}

} // namespace

BENCHMARK_CAPTURE(hot_path_batch, no_hook, false);
BENCHMARK_CAPTURE(hot_path_batch, one_hook, true);
BENCHMARK_CAPTURE(command_path, no_middleware, false);
BENCHMARK_CAPTURE(command_path, one_middleware, true);
BENCHMARK_CAPTURE(permission_path, no_extra_listener, false);
BENCHMARK_CAPTURE(permission_path, one_extra_listener, true);
BENCHMARK_CAPTURE(packet_filter_dispatch, no_listener, false);
BENCHMARK_CAPTURE(packet_filter_dispatch, one_listener, true);
BENCHMARK_CAPTURE(movement_pipeline_dispatch, no_listener, false);
BENCHMARK_CAPTURE(movement_pipeline_dispatch, one_listener, true);
BENCHMARK_CAPTURE(teleport_pipeline_dispatch, no_listener, false);
BENCHMARK_CAPTURE(teleport_pipeline_dispatch, one_listener, true);
