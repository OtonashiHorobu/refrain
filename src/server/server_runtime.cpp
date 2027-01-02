// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/services/net_session.hpp>
#include <refrain/contracts/services/sim.hpp>
#include <refrain/permissions/client.hpp>
#include <refrain/protocol/current.hpp>
#include <refrain/server/resource_pack_delivery.hpp>
#include <refrain/server/server_runtime.hpp>

#include <refrain/session/chunk_tracker.hpp>
#include <refrain/session/play_session.hpp>
#include <refrain/session/player_store.hpp>

#include <refrain/app/composition_scope.hpp>
#include <refrain/app/content_reload.hpp>
#include <refrain/app/mod_lifecycle.hpp>
#include <refrain/app/mod_management.hpp>
#include <refrain/app/services.hpp>
#include <refrain/core/io.hpp>
#include <refrain/core/log.hpp>
#include <refrain/core/time.hpp>
#include <refrain/data/mining.hpp>
#include <refrain/data/vanilla.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/mod/rfmod.hpp>
#include <refrain/net/base.hpp>
#include <refrain/net/registry.hpp>
#include <refrain/net/server.hpp>
#include <refrain/server/chunk_generation.hpp>
#include <refrain/server/chunk_packet.hpp>
#include <refrain/server/chunk_service.hpp>
#include <refrain/server/command_bridge.hpp>
#include <refrain/server/console_commands.hpp>
#include <refrain/server/console_service.hpp>
#include <refrain/server/content_reload_inputs.hpp>
#include <refrain/server/entity_broadcast.hpp>
#include <refrain/server/entity_broadcaster.hpp>
#include <refrain/server/entity_metadata_sync.hpp>
#include <refrain/server/entity_type_table.hpp>
#include <refrain/server/inventory_sync.hpp>
#include <refrain/server/maintenance_service.hpp>
#include <refrain/server/mining_service.hpp>
#include <refrain/server/mod_lifecycle_inputs.hpp>
#include <refrain/server/mod_management_settings.hpp>
#include <refrain/server/play_gateway.hpp>
#include <refrain/server/player_store.hpp>
#include <refrain/server/server_wiring.hpp>
#include <refrain/server/world_bootstrap.hpp>
#include <refrain/server/world_preflight.hpp>
#include <refrain/sim/replay.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/store.hpp>

#include <montage/scope.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr refrain::log::logger log_config{"config"};
constexpr refrain::log::logger log_content{"content"};
constexpr refrain::log::logger log_mods{"mods"};
constexpr refrain::log::logger log_net{"net"};
constexpr refrain::log::logger log_permissions{"permissions"};
constexpr refrain::log::logger log_resource_pack{"resource-pack"};
constexpr refrain::log::logger log_server{"server"};
constexpr refrain::log::logger log_sim{"sim"};
constexpr refrain::log::logger log_world{"world"};

} // namespace

namespace refrain::server {

using app::report_error;

/// Clamp a client-requested view distance into the range the server supports.
///
/// The client controls `requested`; `configured` comes from the validated
/// network configuration, which the loader already limits to 2..32. Taking
/// `std::max(2, configured)` keeps the upper bound at least the lower bound, so
/// this function has defined behavior even when a caller bypasses the loader
/// and hands in an out-of-range configuration: the result then collapses to the
/// minimum renderable distance instead of forming an invalid `std::clamp`
/// range. Defined here without a header declaration so the regression test can
/// pin the defensive branch; production code only calls it from this file.
[[nodiscard]] auto clamp_view_distance(std::int32_t requested,
                                       std::int32_t configured) noexcept
    -> std::int32_t {
    const auto upper{std::max(configured, std::int32_t{2})};
    return std::clamp(requested, std::int32_t{2}, upper);
}

/// Dispatch one server tick hook and carry its failure with the phase name so
/// the caller can report which stage failed. The scope still runs every hook
/// registered for the phase and aggregates their statuses.
[[nodiscard]] auto
dispatch_server_tick_hook(montage::scope &scope, std::string_view phase,
                          montage::dispatch_payload payload = {}) -> status {
    auto dispatched{scope.dispatch_tick_hook(phase, std::move(payload))};
    if (!dispatched) {
        return std::unexpected{refrain::make_error(
            dispatched.error().code,
            fmt::format("failed to dispatch the {} tick hook: {}", phase,
                        dispatched.error().message))};
    }
    return status_ok();
}

namespace {
constexpr std::uint64_t max_console_file_bytes = 1ULL * 1024ULL * 1024ULL;

/// The death message a player reads, as a message key with the English template
/// and the names as arguments. Each case uses the vanilla death key for that
/// cause, so a client renders the sentence its own language table holds; the
/// victim and killer names stay dynamic arguments because they are player data.
[[nodiscard]] auto death_message(const std::vector<player_projection> &players,
                                 const player_projection &record)
    -> refrain::result<net::player_message> {
    const auto name{record.name.empty() ? std::string{"A player"}
                                        : record.name};
    using source = refrain::sim::damage_source;
    switch (static_cast<source>(record.last_damage)) {
    case source::fall:
        return net::make_message(net::messages::death_fall, {name});
    case source::drown:
        return net::make_message(net::messages::death_drown, {name});
    case source::starve:
        return net::make_message(net::messages::death_starve, {name});
    case source::out_of_world:
        return net::make_message(net::messages::death_out_of_world, {name});
    case source::in_wall:
        return net::make_message(net::messages::death_in_wall, {name});
    case source::player_attack: {
        const player_projection *killer{nullptr};
        if (record.last_attacker != 0) {
            for (const auto &other : players) {
                if (other.connection == record.last_attacker) {
                    killer = &other;
                    break;
                }
            }
        }
        if (killer == nullptr || killer->name.empty()) {
            return net::make_message(net::messages::death_generic,
                                     {std::move(name)});
        }
        return net::make_message(net::messages::death_slayer,
                                 {std::move(name), killer->name});
    }
    case source::mob_attack:
        // The attacking mob's own name is not part of the projection the
        // runtime sees here, so the vanilla mob-death key carries the victim
        // and a generic killer description.
        return net::make_message(net::messages::death_mob,
                                 {std::move(name), std::string{"a mob"}});
    case source::generic:
        break;
    }
    return net::make_message(net::messages::death_generic, {std::move(name)});
}

/// Chunk coordinate of a player position for the chunk tracker.
///
/// A finite position can still lie outside the addressable world; the clamp
/// keeps the cast inside its integer range. The movement and teleport
/// boundaries reject such a report, so this only protects a record a console
/// command or a provider placed outside the envelope.
[[nodiscard]] auto view_chunk(double value) -> std::int32_t {
    const auto clamped{
        std::clamp(value, -world_horizontal_limit, world_horizontal_limit)};
    return static_cast<std::int32_t>(std::floor(clamped / 16.0));
}

/// Process-wide lifecycle flags shared with the console and watchdog threads.
struct runtime_state {
    /// The stdin thread outlives the runtime, so the flag is shared.
    std::shared_ptr<std::atomic<bool>> stop{
        std::make_shared<std::atomic<bool>>(false)};
    std::atomic<std::int64_t> heartbeat_ns{0};
};

/// Snapshot the running composition for the mod management service: identity,
/// loader, whether code runs, where it came from and which services it
/// currently provides.
[[nodiscard]] auto
loaded_composition_snapshot(const server_run_options &options)
    -> std::vector<refrain::app::mod_management_mod> {
    std::vector<refrain::app::mod_management_mod> snapshot{};
    if (options.mod_host == nullptr) {
        return snapshot;
    }
    const auto &host{*options.mod_host};
    const auto &services{host.services()};
    for (const auto &mod : host.mods()) {
        refrain::app::mod_management_mod entry{};
        entry.id = mod.id;
        entry.version = mod.version;
        entry.loader = mod.loader;
        entry.has_code = mod.has_code;
        entry.source = "builtin";
        if (!options.content_store.empty()) {
            auto receipts{refrain::mod::list_receipt_paths_for(
                options.content_store, mod.id)};
            if (receipts) {
                for (const auto &path : *receipts) {
                    auto receipt{refrain::mod::read_receipt(path)};
                    if (!receipt) {
                        continue;
                    }
                    if (receipt->version == mod.version) {
                        entry.source = "installed";
                        break;
                    }
                }
            }
        }
        for (const auto &service : services.active_services()) {
            for (const auto &instance : services.active_instances(service)) {
                const auto provider{
                    services.active_provider(service, instance)};
                if (provider && provider->id == mod.id) {
                    entry.services.push_back(service);
                    break;
                }
            }
        }
        snapshot.push_back(std::move(entry));
    }
    return snapshot;
}

} // namespace
/// Last survival values sent to each connection, keyed by connection so
/// the emission order is deterministic. The health, food and experience
/// packets are only sent when a value changed, which is why the runtime
/// keeps this mirror instead of resending every tick.
struct survival_sent_record {
    float health{20.0F};
    std::int32_t food{20};
    float saturation{5.0F};
    float progress{0.0F};
    std::int32_t level{0};
    std::int32_t total{0};
    bool death_sent{false};
};

/// State owned by one run_server invocation, in base declaration order.
/// Every callback and helper refers to these members, which outlive all phases.
struct runtime_context {
    std::optional<refrain::server::mod_management_settings>
        management_settings{};
    std::string level_name{};
    std::int32_t view_distance{};
    std::int32_t simulation_distance{};
    std::int64_t max_players{};
    bool online_mode{};
    int zstd_level{};
    int zstd_near_level{};
    int zstd_mid_level{};
    int zstd_far_level{};
    std::int32_t zstd_near_radius{};
    std::int32_t zstd_mid_radius{};
    std::uint64_t autosave_interval{};
    std::uint64_t compact_interval{};
    std::uint64_t store_compact_interval{};
    std::uint64_t compact_min_bytes{};
    std::uint32_t compact_garbage_percent{};
    std::uint32_t watchdog_timeout{};
    server_run_options effective{};
    std::string data_root{};
    std::string datapack_root{};
    std::string templates_root{};
    std::string tables_path{};
    std::string protocol_registry_path{};
    std::vector<std::byte> table_bytes{};
    std::optional<refrain::data::vanilla_tables> tables{};
    std::optional<refrain::data::block_mining_table> block_mining{};
    std::optional<refrain::data::item_tool_table> item_tools{};
    std::optional<refrain::world::level_projection> boot_projection{};
    refrain::server::chunk_service chunks{};
    /// Shared packet encoding inputs for this run, including the dense
    /// state-id table precomputed at content load and shared by chunk sends,
    /// block updates and the chunk streamer.
    refrain::server::chunk_packet_source packet_source{};
    std::optional<refrain::world::level_projection> projection{};
    refrain::net::game_mode initial_mode{};
    double spawn_x{};
    double spawn_y{};
    double spawn_z{};
    std::optional<refrain::net::registry_catalog> registries{};
    refrain::server::entity_type_table entity_types{};
    std::optional<refrain::app::mod_lifecycle> mod_lifecycle_service{};
    std::string lifecycle_unavailable_reason{};
    std::optional<refrain::app::content_reload> content_reload_service{};
    std::string content_reload_unavailable_reason{};
    /// Built-in plus mod resource-pack delivery. Kept beside the content view
    /// it composes from, because a reload of one is a reload of the other.
    std::optional<refrain::server::resource_pack_delivery> resource_pack{};
    std::optional<refrain::app::mod_management> mods_management{};
    std::shared_ptr<refrain::server::command_environment> command_environment{};
    std::uint64_t initial_permission_revision{};
    std::uint64_t published_permission_revision{};
    std::unique_ptr<refrain::session::player_store> player_store{};
    std::optional<refrain::session::play_session> players{};
    refrain::session::chunk_tracker views{};
    std::int32_t tracking_chunks{};
    refrain::server::entity_broadcaster::budgets broadcast_limits{};
    refrain::server::server_gateway gateway{};
    std::optional<refrain::server::entity_broadcaster> broadcaster{};
    std::optional<refrain::server::entity_metadata_sync> metadata_sync{};
    std::map<std::uint64_t, survival_sent_record> survival_sent{};
    bool join_accepted{};
    std::optional<refrain::session::player> last_left{};
    refrain::net::server *active_listener{};
    std::unique_ptr<refrain::server::mining_service> mining{};
    refrain::net::server_inputs network_inputs{};
    refrain::net::command_bridge network_bridge{};
    refrain::server::server_wiring wiring{};
    std::int32_t spawn_chunk_x{};
    std::int32_t spawn_chunk_z{};
    net::world_state_snapshot published_world_state{};
    bool have_published_weather{};
    std::optional<refrain::server::inventory_sync> inventory{};
    maintenance_service maintenance{};
    std::shared_ptr<runtime_state> state{};
    tick_metrics metrics{};
    std::optional<console_commands> commands{};
    refrain::core::tick_info composed_tick{};
    refrain::kernel::service_registry standalone_services{};
    std::optional<refrain::app::composition_scope> composed{};
    std::optional<console_service> console{};
    std::thread watchdog{};
    refrain::core::tick_clock clock{};
    std::int64_t ticks_run{};
    bool player_projection_failed{};
    bool provider_validation_failed{};
    bool tick_hook_failed{};
    // Declared last so a destruction path that skipped the explicit shutdown
    // still stops the network listener and drains its lifecycle events before
    // the composition scope that owns the session observers goes away.
    std::unique_ptr<refrain::net::server> listener{};
};

[[nodiscard]] auto resolve_startup_configuration(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) -> int {
    if (options.world_path.empty()) {
        return report_error(refrain::make_error(
            refrain::error_code::invalid_argument,
            "refrain-server: --world is required to start the tick loop"));
    }
    // Mod management configuration: the install/trust policy and the hot
    // lifecycle gates. A malformed file aborts the start instead of running
    // with a weaker policy than the operator wrote.
    auto loaded_management_settings{
        refrain::server::load_mod_management_settings(options.config_dir)};
    if (!loaded_management_settings) {
        return report_error(loaded_management_settings.error());
    }
    rt.management_settings = std::move(*loaded_management_settings);
    // The world is opened below; upgrade a save recorded with an older data
    // version first, or refuse it when no migration provider is active. A
    // current world is untouched by this call.
    if (auto prepared{refrain::server::prepare_world_open(
            options.world_path,
            refrain::server::world_migration_handle{
                .vtable = services.migration,
                .self = services.migration_self,
                .provider = services.migration_provider})};
        !prepared) {
        return report_error(prepared.error());
    }

    rt.level_name = options.world.get_string("level_name", "world");
    rt.view_distance = static_cast<std::int32_t>(
        options.network.get_int64("view_distance", 10));
    rt.simulation_distance = static_cast<std::int32_t>(
        options.network.get_int64("simulation_distance", 10));
    rt.max_players = options.network.get_int64("status.max_players", 20);
    rt.online_mode = options.network.get_bool("online_mode", true);
    log_config.info(
        "configured level name '{}', view distance {}, simulation distance {}, "
        "{} max players, online mode {}",
        rt.level_name, rt.view_distance, rt.simulation_distance, rt.max_players,
        rt.online_mode);
    rt.zstd_level = static_cast<int>(
        options.storage.get_int64("zstd_level", options.world_zstd_level));
    rt.zstd_near_level = static_cast<int>(
        options.storage.get_int64("zstd_near_level", options.zstd_near_level));
    rt.zstd_mid_level = static_cast<int>(
        options.storage.get_int64("zstd_mid_level", options.zstd_mid_level));
    rt.zstd_far_level = static_cast<int>(
        options.storage.get_int64("zstd_far_level", options.zstd_far_level));
    rt.zstd_near_radius = static_cast<std::int32_t>(options.storage.get_int64(
        "zstd_near_radius", options.zstd_near_radius));
    rt.zstd_mid_radius = static_cast<std::int32_t>(
        options.storage.get_int64("zstd_mid_radius", options.zstd_mid_radius));
    rt.autosave_interval = static_cast<std::uint64_t>(options.storage.get_int64(
        "autosave_interval_ticks",
        static_cast<std::int64_t>(options.autosave_interval_ticks)));
    rt.compact_interval = static_cast<std::uint64_t>(options.storage.get_int64(
        "compact_interval_ticks",
        static_cast<std::int64_t>(options.compact_interval_ticks)));
    rt.store_compact_interval =
        static_cast<std::uint64_t>(options.storage.get_int64(
            "store_compact_interval_ticks",
            static_cast<std::int64_t>(options.store_compact_interval_ticks)));
    rt.compact_min_bytes = static_cast<std::uint64_t>(options.storage.get_int64(
        "compact_min_bytes",
        static_cast<std::int64_t>(options.compact_min_bytes)));
    rt.compact_garbage_percent =
        static_cast<std::uint32_t>(options.storage.get_int64(
            "compact_garbage_percent", options.compact_garbage_percent));
    rt.watchdog_timeout = static_cast<std::uint32_t>(options.runtime.get_int64(
        "watchdog_timeout_ms", options.watchdog_timeout_ms));
    log_config.info(
        "using zstd level {}, watchdog timeout {}ms, autosave every {} ticks",
        rt.zstd_level, rt.watchdog_timeout, rt.autosave_interval);

    // Keep the maintenance worker's option view consistent with the resolved
    // configuration values.
    rt.effective = options;
    rt.effective.world_zstd_level = rt.zstd_level;
    rt.effective.zstd_near_level = rt.zstd_near_level;
    rt.effective.zstd_mid_level = rt.zstd_mid_level;
    rt.effective.zstd_far_level = rt.zstd_far_level;
    rt.effective.zstd_near_radius = rt.zstd_near_radius;
    rt.effective.zstd_mid_radius = rt.zstd_mid_radius;
    rt.effective.watchdog_timeout_ms = rt.watchdog_timeout;
    rt.effective.autosave_interval_ticks = rt.autosave_interval;
    rt.effective.compact_interval_ticks = rt.compact_interval;
    rt.effective.store_compact_interval_ticks = rt.store_compact_interval;
    rt.effective.compact_min_bytes = rt.compact_min_bytes;
    rt.effective.compact_garbage_percent = rt.compact_garbage_percent;
    return 0;
}

[[nodiscard]] auto
open_world_and_tables([[maybe_unused]] runtime_context &rt,
                      [[maybe_unused]] const server_run_options &options,
                      [[maybe_unused]] const server_service_handles &services,
                      [[maybe_unused]] world_port &world) -> int {
    if (auto opened{world.open(options.world_path)}; !opened) {
        return report_error(opened.error());
    }
    // Resolved game data paths. The defaults keep a checkout usable for tests
    // and embedders that only set `world_path`; the composition root passes the
    // paths the first-run data directory actually resolved.
    rt.data_root = options.data_dir.empty()
                       ? std::string{"content/vanilla/26.3"}
                       : options.data_dir;
    rt.datapack_root = options.datapack_root.empty() ? rt.data_root + "/data"
                                                     : options.datapack_root;
    rt.templates_root = options.templates_root.empty()
                            ? rt.datapack_root + "/../templates"
                            : options.templates_root;
    rt.tables_path = options.tables_path.empty() ? rt.data_root + "/tables.rvtb"
                                                 : options.tables_path;
    rt.protocol_registry_path = options.protocol_registry_path.empty()
                                    ? rt.data_root + "/protocol_registry.json"
                                    : options.protocol_registry_path;
    // The content tables are read before the first column loads: the light
    // engine derives every stored light array from them, so a table installed
    // after the spawn area was lit would leave those columns on the fallback.
    auto read_tables{refrain::core::io::read_file(rt.tables_path)};
    if (!read_tables) {
        log_net.warn("vanilla tables are unavailable: {}",
                     read_tables.error().message);
    } else {
        rt.table_bytes = std::move(*read_tables);
        auto opened{refrain::data::vanilla_tables::open(rt.table_bytes)};
        if (!opened) {
            log_net.warn("vanilla tables are invalid: {}",
                         opened.error().message);
        } else {
            rt.tables = std::move(*opened);
        }
    }
    if (rt.tables) {
        world.set_item_table(refrain::sim::item_table::from_tables(*rt.tables));
        auto light_table{
            refrain::sim::block_light_table::from_tables(*rt.tables)};
        if (light_table.empty()) {
            log_world.warn(
                "vanilla tables carry no block light data: every block "
                "state falls back to opaque and emits nothing");
        }
        if (auto configured{
                world.set_block_light_table(std::move(light_table))};
            !configured) {
            return report_error(configured.error());
        }
    }
    rt.packet_source = refrain::server::chunk_packet_source{
        .world = &world,
        .tables = rt.tables ? &*rt.tables : nullptr,
    };
    (void)refrain::server::prepare_chunk_encode_tables(rt.packet_source);
    // Block breaking reads the mining and tool records of the same content
    // container: the destroy time and tool rules of every block, and the
    // family, harvest level and durability of every tool item.
    if (rt.tables) {
        rt.block_mining =
            refrain::data::block_mining_table::from_tables(*rt.tables);
        rt.item_tools = refrain::data::item_tool_table::from_tables(*rt.tables);
        if (rt.block_mining->empty()) {
            log_world.warn(
                "vanilla tables carry no block mining data: survival cannot "
                "break any block");
        }
        if (rt.item_tools->empty()) {
            log_world.warn(
                "vanilla tables carry no tool data: every item mines at the "
                "bare-hand speed");
        }
    }
    return 0;
}

namespace {

[[nodiscard]] auto block_to_column(std::int32_t value) noexcept
    -> std::int32_t {
    return value >= 0 ? value / 16 : (value - 15) / 16;
}

[[nodiscard]] auto spawn_chunk_of(const refrain::world::level_info &level)
    -> refrain::sim::chunk_pos {
    return refrain::sim::chunk_pos{block_to_column(level.spawn_x),
                                   block_to_column(level.spawn_z)};
}

constexpr std::int32_t spawn_search_radius{3};
constexpr std::int32_t spawn_wide_search_radius{5};

[[nodiscard]] auto search_square_stored(world_port &world,
                                        const refrain::sim::chunk_pos &center,
                                        std::int32_t radius) -> result<bool> {
    for (std::int32_t dz{-radius}; dz <= radius; ++dz) {
        for (std::int32_t dx{-radius}; dx <= radius; ++dx) {
            auto stored{world.chunk_stored(
                refrain::sim::chunk_pos{center.x + dx, center.z + dz})};
            if (!stored) {
                return std::unexpected{std::move(stored.error())};
            }
            if (!*stored) {
                return false;
            }
        }
    }
    return true;
}

/// Replace the persisted or placeholder spawn with a safe surface position.
/// A fresh world always selects one from the generated columns; an existing
/// world keeps its spawn unless the player body there overlaps solid blocks or
/// liquid. Returns the resolved spawn or the store error.
[[nodiscard]] auto resolve_world_spawn(runtime_context &rt, world_port &world,
                                       bool fresh_world) -> status {
    const auto &level{rt.boot_projection->level};
    const auto center{spawn_chunk_of(level)};
    auto chosen{std::optional<refrain::sim::world::surface_spawn>{}};
    if (fresh_world) {
        if (!rt.boot_projection->has_chunks) {
            auto located{
                world.locate_surface_spawn(center, spawn_search_radius)};
            if (!located) {
                return std::unexpected{located.error()};
            }
            chosen = *located;
        }
        if (!chosen.has_value()) {
            // Seven by seven chunks held no supported free surface; widen to
            // the reference eleven by eleven search square before giving up.
            auto stored{
                search_square_stored(world, center, spawn_wide_search_radius)};
            if (!stored) {
                return std::unexpected{stored.error()};
            }
            if (!*stored) {
                auto widened{refrain::server::generate_spawn_area(
                    world,
                    refrain::server::world_bootstrap_config{
                        .data_root = rt.datapack_root,
                        .templates_root = rt.templates_root,
                        .seed = level.seed,
                        .radius = spawn_wide_search_radius,
                    },
                    center)};
                if (!widened) {
                    return std::unexpected{make_error(
                        widened.error().code,
                        fmt::format("failed to widen the spawn search around "
                                    "chunk {},{}: {}",
                                    center.x, center.z,
                                    widened.error().message))};
                }
                log_world.info("generated {} spawn chunks for a wider spawn "
                               "search around chunk {},{}",
                               *widened, center.x, center.z);
            }
            auto resized{
                world.locate_surface_spawn(center, spawn_wide_search_radius)};
            if (!resized) {
                return std::unexpected{resized.error()};
            }
            chosen = *resized;
        }
        if (!chosen.has_value()) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("no safe surface spawn with solid support was "
                            "found in the 11 by 11 chunks around chunk {},{}",
                            center.x, center.z))};
        }
    } else {
        auto stored{world.chunk_stored(center)};
        if (!stored) {
            return std::unexpected{stored.error()};
        }
        if (!*stored) {
            auto generated{refrain::server::generate_spawn_area(
                world,
                refrain::server::world_bootstrap_config{
                    .data_root = rt.datapack_root,
                    .templates_root = rt.templates_root,
                    .seed = level.seed,
                    .radius = 0,
                },
                center)};
            if (!generated) {
                return std::unexpected{make_error(
                    generated.error().code,
                    fmt::format("failed to generate the missing spawn chunk "
                                "around chunk {},{} needed to verify the "
                                "persisted spawn: {}",
                                center.x, center.z,
                                generated.error().message))};
            }
            log_world.info("generated {} spawn chunks around the missing "
                           "spawn chunk at {},{}",
                           *generated, center.x, center.z);
        }
        auto obstructed{level.spawn_y < refrain::sim::world::build_min_y() ||
                        level.spawn_y > refrain::sim::world::build_max_y()};
        if (!obstructed) {
            auto free{world.stored_spawn_free(refrain::sim::block_pos{
                level.spawn_x, static_cast<std::int16_t>(level.spawn_y),
                level.spawn_z})};
            if (!free) {
                return std::unexpected{free.error()};
            }
            if (!free->has_value()) {
                return std::unexpected{make_error(
                    error_code::io_error,
                    fmt::format("could not verify the persisted spawn at ({}, "
                                "{}, {}): chunk {},{} is not stored",
                                level.spawn_x, level.spawn_y, level.spawn_z,
                                center.x, center.z))};
            }
            obstructed = !**free;
        }
        if (obstructed) {
            auto located{
                world.locate_surface_spawn(center, spawn_wide_search_radius)};
            if (!located) {
                return std::unexpected{located.error()};
            }
            chosen = *located;
            if (!chosen.has_value()) {
                return std::unexpected{make_error(
                    error_code::not_found,
                    fmt::format("the persisted spawn at ({}, {}, {}) is "
                                "obstructed and no safe surface spawn with "
                                "solid support was found around chunk {},{}",
                                level.spawn_x, level.spawn_y, level.spawn_z,
                                center.x, center.z))};
            }
        }
    }
    if (fresh_world) {
        if (auto written{
                world.write_resolved_spawn(chosen->x, chosen->y, chosen->z)};
            !written) {
            return written;
        }
        log_world.info("selected spawn at {}, {}, {}", chosen->x, chosen->y,
                       chosen->z);
        return status_ok();
    }
    if (!chosen.has_value()) {
        return status_ok();
    }
    if (chosen->x == level.spawn_x && chosen->y == level.spawn_y &&
        chosen->z == level.spawn_z) {
        return status_ok();
    }
    if (auto written{world.write_spawn(chosen->x, chosen->y, chosen->z)};
        !written) {
        return written;
    }
    log_world.info("relocated obstructed spawn at {}, {}, {} to {}, {}, {}",
                   level.spawn_x, level.spawn_y, level.spawn_z, chosen->x,
                   chosen->y, chosen->z);
    return status_ok();
}

} // namespace

[[nodiscard]] auto bootstrap_spawn_and_chunks(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) -> int {
    auto loaded_boot_projection{world.level()};
    if (!loaded_boot_projection) {
        return report_error(loaded_boot_projection.error());
    }
    rt.boot_projection = std::move(*loaded_boot_projection);
    const auto fresh_chunks{!rt.boot_projection->has_chunks};
    auto pending_spawn{false};
    auto pending{world.spawn_resolution_pending()};
    if (!pending) {
        return report_error(pending.error());
    }
    pending_spawn = *pending;
    if (fresh_chunks && !pending_spawn) {
        if (auto marked{world.set_spawn_resolution_pending(true)}; !marked) {
            return report_error(marked.error());
        }
        pending_spawn = true;
    }
    if (fresh_chunks) {
        // The store holds no chunk yet, so this is a fresh world: fill the
        // spawn area before the listener accepts joins.
        const auto seed{rt.boot_projection->level.seed};
        const auto spawn{spawn_chunk_of(rt.boot_projection->level)};
        auto generated{refrain::server::generate_spawn_area(
            world,
            refrain::server::world_bootstrap_config{
                .data_root = rt.datapack_root,
                .templates_root = rt.templates_root,
                .seed = seed,
                .radius = spawn_search_radius,
            },
            spawn)};
        if (!generated) {
            return report_error(generated.error());
        }
        log_world.info("generated {} spawn chunks", *generated);
    }
    if (auto resolved{
            resolve_world_spawn(rt, world, fresh_chunks || pending_spawn)};
        !resolved) {
        return report_error(resolved.error());
    }
    // Columns the viewport needs but the store does not hold are generated on
    // a fixed worker pool, so walking past the spawn area keeps streaming
    // terrain. The credit level adapts until an operator pins it.
    refrain::server::chunk_generation::config generation_config{
        .data_root = rt.datapack_root,
        .templates_root = rt.templates_root,
        .seed = rt.boot_projection->level.seed,
    };
    generation_config.admission.min_credits =
        static_cast<std::size_t>(std::max<std::int64_t>(
            options.runtime.get_int64("generation_min_credits", 1), 1));
    generation_config.admission.max_credits =
        static_cast<std::size_t>(std::max<std::int64_t>(
            options.runtime.get_int64("generation_max_credits", 8), 1));
    if (auto started{rt.chunks.start_generation(generation_config)}; !started) {
        log_world.warn("chunk generation is unavailable: {}",
                       started.error().message);
    }
    if (auto configured{world.set_zstd_level(rt.zstd_level)}; !configured) {
        return report_error(configured.error());
    }
    if (auto configured{world.set_zstd_policy(
            refrain::sim::zstd_policy{.near_level = rt.zstd_near_level,
                                      .mid_level = rt.zstd_mid_level,
                                      .far_level = rt.zstd_far_level,
                                      .near_radius = rt.zstd_near_radius,
                                      .mid_radius = rt.zstd_mid_radius})};
        !configured) {
        return report_error(configured.error());
    }
    auto loaded_projection{world.level()};
    if (!loaded_projection) {
        return report_error(loaded_projection.error());
    }
    rt.projection = std::move(*loaded_projection);
    log_world.info("opened world '{}' with data version {} and seed {}",
                   options.world_path, rt.projection->level.data_version,
                   rt.projection->level.seed);
    rt.initial_mode = rt.projection->level.game_mode >= 0 &&
                              rt.projection->level.game_mode <= 3
                          ? static_cast<refrain::net::game_mode>(
                                rt.projection->level.game_mode)
                          : refrain::net::game_mode::creative;
    world.seed(static_cast<std::uint64_t>(rt.projection->level.seed));
    return 0;
}

[[nodiscard]] auto configure_sim_and_console_player(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) -> int {
    // Survival and physics state live in the simulation. The level record is
    // the authority for the spawn point, difficulty and hardcore flag; a
    // provider-owned simulation has no in-process world to configure and
    // keeps them itself.
    rt.spawn_x = static_cast<double>(rt.projection->level.spawn_x) + 0.5;
    rt.spawn_y = static_cast<double>(rt.projection->level.spawn_y);
    rt.spawn_z = static_cast<double>(rt.projection->level.spawn_z) + 0.5;
    if (auto configured{world.set_spawn_point(refrain::sim::world::spawn_point{
            .x = rt.spawn_x,
            .y = rt.spawn_y,
            .z = rt.spawn_z,
            .yaw = 0.0F,
            .pitch = 0.0F,
        })};
        !configured) {
        return report_error(configured.error());
    }
    if (auto configured{world.set_difficulty(
            rt.projection->level.difficulty >= 0 &&
                    rt.projection->level.difficulty <= 3
                ? static_cast<std::uint32_t>(rt.projection->level.difficulty)
                : 2U)};
        !configured) {
        return report_error(configured.error());
    }
    if (auto configured{world.set_hardcore(rt.projection->level.hardcore)};
        !configured) {
        return report_error(configured.error());
    }
    // The console and replay scripts drive one synthetic player; it is created
    // before the listener starts, so it is always the first player by entity id
    // and commands that omit a name keep addressing it.
    auto console_player{
        world.add_player(refrain::sim::player_table::registration{
            .connection = refrain::sim::synthetic_connection,
            .name = std::string{"@console"},
            .world = std::string{rt.level_name},
            .x = static_cast<double>(rt.projection->level.spawn_x) + 0.5,
            .y = static_cast<double>(rt.projection->level.spawn_y),
            .z = static_cast<double>(rt.projection->level.spawn_z) + 0.5,
            .game_mode = static_cast<std::uint32_t>(rt.initial_mode),
        })};
    if (!console_player) {
        return report_error(console_player.error());
    }
    return 0;
}

void seed_spawn_tickets([[maybe_unused]] runtime_context &rt,
                        [[maybe_unused]] const server_run_options &options,
                        [[maybe_unused]] const server_service_handles &services,
                        [[maybe_unused]] world_port &world) {
    // Ticket seeding: the spawn column plus its 3x3 neighbourhood. The
    // tick loop keeps them loaded; a missing chunk in a sparse imported world
    // is a warning, not a fatal startup error.
    const auto spawn_chunk{spawn_chunk_of(rt.projection->level)};
    for (std::int32_t dx{-1}; dx <= 1; ++dx) {
        for (std::int32_t dz{-1}; dz <= 1; ++dz) {
            const refrain::sim::chunk_pos pos{spawn_chunk.x + dx,
                                              spawn_chunk.z + dz};
            auto ticketed{
                world.add_ticket(pos, refrain::sim::ticket_kind::spawn)};
            if (!ticketed) {
                log_server.warn(
                    "failed to add a spawn ticket for chunk {},{}: {}", pos.x,
                    pos.z, ticketed.error().message);
            }
        }
    }
    const auto tickets{world.ticket_count(spawn_chunk)};
    log_server.info("loaded {} chunks with {} spawn {}", world.loaded_chunks(),
                    tickets, tickets == 1 ? "ticket" : "tickets");
    // Residency baseline for an operator: the set starts at the pinned spawn
    // columns and is bounded from here by the viewports plus the ticket set.
    log_world.info("resident memory is {}MiB across {} chunks",
                   chunk_service::process_resident_bytes() /
                       (1024ULL * 1024ULL),
                   world.loaded_chunks());
}

[[nodiscard]] auto load_registries(runtime_context &rt,
                                   const server_run_options &options,
                                   const server_service_handles &services,
                                   world_port &world) -> int {
    (void)services;
    (void)world;
    auto loaded_registries{
        refrain::net::registry_catalog::load(rt.protocol_registry_path)};
    if (!loaded_registries) {
        log_net.warn("registry catalog is unavailable: {}",
                     loaded_registries.error().message);
    } else {
        rt.registries = std::move(*loaded_registries);
        rt.packet_source.registries = &*rt.registries;
    }
    (void)refrain::server::prepare_chunk_encode_tables(rt.packet_source);
    if (!rt.tables.has_value()) {
        if (!options.entity_types.empty()) {
            return report_error(make_error(
                error_code::not_initialized,
                "entity types cannot be validated because the vanilla tables "
                "are unavailable"));
        }
        log_net.warn("entity types are unavailable because the vanilla tables "
                     "are unavailable");
        return 0;
    }
    if (!rt.tables->find_registry("minecraft:entity_type").has_value()) {
        if (!options.entity_types.empty()) {
            return report_error(make_error(
                error_code::not_found,
                "entity types cannot be validated because the vanilla tables "
                "do not contain the entity type registry"));
        }
        log_net.warn("entity types are unavailable because the vanilla tables "
                     "do not contain the entity type registry");
        return 0;
    }
    auto entity_types{
        entity_type_table::build(*rt.tables, options.entity_types)};
    if (!entity_types) {
        return report_error(entity_types.error());
    }
    rt.entity_types = std::move(*entity_types);
    return 0;
}

void initialize_mod_lifecycle(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    // Hot mod lifecycle: the one service allowed to stage a change of the
    // running composition. It is built from the host the composition root
    // loaded and the catalog inputs that root resolved (content-store roots
    // and the effective auto-scan policy), so a staged catalog resolves
    // exactly like the next server start would. The staging half runs on the
    // command path; the publish is the tick-boundary commit at the top of the
    // loop below and performs no package or store IO.
    const auto lifecycle_inputs{refrain::server::take_mod_lifecycle_inputs()};
    if (options.mod_host == nullptr) {
        rt.lifecycle_unavailable_reason =
            "the runtime was started without a loaded mod host, so the "
            "running composition cannot be changed";
    } else if (!options.mod_host->loaded()) {
        rt.lifecycle_unavailable_reason =
            "the mod host has not loaded a composition, so the running "
            "composition cannot be changed";
    } else if (lifecycle_inputs.has_value() || !options.content_store.empty()) {
        refrain::app::mod_lifecycle_options lifecycle_options{};
        if (lifecycle_inputs.has_value()) {
            lifecycle_options.store_roots = lifecycle_inputs->store_roots;
            lifecycle_options.auto_scan = lifecycle_inputs->auto_scan;
        }
        lifecycle_options.store_root = options.content_store;
        if (lifecycle_options.store_roots.empty() &&
            !options.content_store.empty()) {
            // Embedders and tests that build the options directly do not go
            // through the composition-root handoff; the content store is then
            // the whole catalog.
            lifecycle_options.store_roots.push_back(options.content_store);
        }
        lifecycle_options.side = "server";
        // A staged change must keep every provider key the running
        // composition resolved through a service contract: the tick loop and
        // the other mods depend on them, so a catalog that drops one is
        // refused instead of staged. Fixture bindings are loaded by version
        // but never satisfy a required service, so requiring one would make
        // every catalog change fail on a fixture-only composition.
        for (const auto &provider :
             options.mod_host->active_composition().providers) {
            if (provider.mode == refrain::mod::provider_mode::fixture) {
                continue;
            }
            lifecycle_options.required_services.push_back(provider.service);
        }
        lifecycle_options.discovery =
            refrain::mod::discover_options{.require_mods_dir = false};
        rt.mod_lifecycle_service.emplace(*options.mod_host,
                                         std::move(lifecycle_options));
    } else {
        rt.lifecycle_unavailable_reason =
            "the server was started without a mod content store, so the "
            "running composition cannot be re-resolved from installed "
            "receipts";
    }
}

void initialize_content_reload(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    // Content view epoch: the composition root built and validated the view
    // the server starts with and published the layer list it was built from.
    // The service rebuilds the same stack off the tick, validates it and
    // publishes it at the tick boundary; `publish_content_view()` exposes the
    // live per-tick snapshot so consumers never hold a view across a tick.
    if (auto content_inputs{refrain::server::take_content_reload_inputs()};
        content_inputs.has_value()) {
        refrain::app::content_reload_options reload_options{};
        reload_options.enabled = rt.management_settings->hot_reload_data;
        reload_options.gate_source = rt.management_settings->admin_source;
        auto sources{std::move(content_inputs->sources)};
        rt.content_reload_service.emplace(
            refrain::app::content_view_snapshot{
                .generation = 1,
                .view = std::move(content_inputs->initial),
            },
            std::move(reload_options),
            [sources = std::move(sources)]()
                -> refrain::result<
                    std::shared_ptr<const refrain::data::content_view>> {
                auto built{refrain::data::content_view::build(sources)};
                if (!built) {
                    return std::unexpected{std::move(built.error())};
                }
                return std::make_shared<const refrain::data::content_view>(
                    std::move(*built));
            });
        refrain::server::publish_content_view(
            rt.content_reload_service->snapshot());
    } else {
        rt.content_reload_unavailable_reason =
            "the composition root did not publish the content layers this "
            "server reads";
    }
}

void initialize_mod_management(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    // One mod management service behind the console `mods ...` command and
    // the in-game `/mods` tree, so both frontends report the same results.
    // The hot lifecycle and content reload ports are the only places that may
    // change the running composition or the content view; the command layer
    // keeps its gates, durable store transactions and audit.
    refrain::app::mod_management_context management{};
    management.store = options.content_store;
    management.policy = rt.management_settings->policy;
    management.policy_source = rt.management_settings->policy_source;
    management.admin_source = rt.management_settings->admin_source;
    management.hot_install = rt.management_settings->hot_install;
    management.hot_reload = rt.management_settings->hot_reload;
    management.hot_reload_data = rt.management_settings->hot_reload_data;
    management.loaded = loaded_composition_snapshot(options);
    if (rt.mod_lifecycle_service) {
        management.lifecycle =
            refrain::app::make_mod_lifecycle_port(*rt.mod_lifecycle_service);
    } else {
        management.lifecycle.unavailable_reason =
            rt.lifecycle_unavailable_reason;
    }
    if (rt.content_reload_service) {
        management.content_reload =
            refrain::app::make_content_reload_port(*rt.content_reload_service);
    } else {
        management.content_reload.unavailable_reason =
            rt.content_reload_unavailable_reason;
    }
    rt.mods_management.emplace(std::move(management));
    log_mods.info(
        "mod management is available with hot install {}, hot reload {}, "
        "targeting {}; the in-game command requires the 'refrain.mods.admin' "
        "permission node",
        rt.management_settings->hot_install ? "on" : "off",
        rt.management_settings->hot_reload ? "on" : "off",
        options.content_store.empty() ? std::string{"no content store"}
                                      : options.content_store);
    if (rt.mod_lifecycle_service) {
        log_mods.info(
            "the hot lifecycle is wired to {} catalog root(s) with auto-scan "
            "{}",
            rt.mod_lifecycle_service->options().store_roots.size(),
            rt.mod_lifecycle_service->options().auto_scan.value_or(
                options.mod_host->active_composition().spec.auto_scan)
                ? "on"
                : "off");
    } else {
        log_mods.info("the hot lifecycle is unavailable: {}",
                      rt.lifecycle_unavailable_reason);
    }
    if (rt.content_reload_service) {
        const auto live{rt.content_reload_service->snapshot()};
        log_content.info(
            "content reload is {} with generation {} live over {} layer(s)",
            rt.management_settings->hot_reload_data ? "enabled" : "disabled",
            live.generation,
            live.view ? live.view->layer_count() : std::size_t{0});
    } else {
        log_content.info("content reload is unavailable: {}",
                         rt.content_reload_unavailable_reason);
    }
}

[[nodiscard]] auto build_command_environment(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) -> int {
    rt.command_environment =
        std::make_shared<refrain::server::command_environment>();
    rt.command_environment->world = &world;
    rt.command_environment->default_mode = rt.initial_mode;
    rt.command_environment->mods = &(*rt.mods_management);
    // The permission service is authoritative when the composition provides
    // it: the command filter, the explicit denial path and the tree cache all
    // read through this binding. Without a provider every player gets the
    // everyone fallback, so only everyone-level nodes are available.
    if (services.permissions != nullptr &&
        services.permissions_self != nullptr) {
        refrain::server::bind_permissions(rt.command_environment,
                                          *services.permissions,
                                          services.permissions_self);
        // `/permissions check` asks the active provider itself, so a node a
        // chain wrapper decided is not reported with the base resolver's
        // answer.
        const refrain::permissions::client permission_client{
            *services.permissions, services.permissions_self};
        rt.command_environment->permissions.query =
            [permission_client](
                const refrain::permissions::subject_view &subject,
                std::string_view node, std::uint32_t op_level,
                const refrain::permissions::context_view &context)
            -> refrain::services::permissions::permission_result {
            const std::string id{subject.id};
            const std::string profile_name{subject.profile_name};
            std::vector<refrain::permissions::context_entry> extra{};
            extra.reserve(context.extra.size());
            for (const auto &entry : context.extra) {
                extra.push_back(refrain::permissions::context_entry{
                    .key = entry.key, .value = entry.value});
            }
            const refrain::permissions::subject who{.kind = subject.kind,
                                                    .id = id,
                                                    .profile_name =
                                                        profile_name,
                                                    .op_level = op_level};
            const refrain::permissions::context query_context{
                .world = context.world,
                .gamemode = context.gamemode,
                .extra = extra};
            return permission_client.query(who, node, query_context);
        };
        log_permissions.info(
            "command permissions are served by {}, policy revision {}",
            services.permissions_provider.empty()
                ? std::string{"the built-in policy"}
                : services.permissions_provider,
            rt.command_environment->permission_revision());
    } else {
        log_permissions.warn(
            "no permission provider is active, every player is limited to "
            "everyone fallback nodes");
    }
    if (services.permissions_admin != nullptr) {
        rt.command_environment->permissions.admin = services.permissions_admin;
        // The command layer resolves the subject of a `/permissions` command
        // against the live player identities the bridge already tracks.
        auto *const raw{rt.command_environment.get()};
        rt.command_environment->permissions.find_player =
            [raw](std::string_view name) {
                return raw->find_online_player(name);
            };
        // An offline-mode server can resolve a name that is not connected with
        // the same deterministic profile its login creates, through the session
        // provider. An online-mode server has no way to map a name to an
        // account, so an offline subject stays addressable by its uuid only.
        // The gate owns the mode decision so it is exercised by the command
        // tests independently of this startup function.
        refrain::server::session_profile_resolver offline_profiles{};
        if (options.mod_host != nullptr) {
            auto *const host{options.mod_host};
            offline_profiles = [host](std::string_view name)
                -> std::optional<refrain::server::permissions_player_profile> {
                if (name.empty()) {
                    return std::nullopt;
                }
                const auto session{
                    host->services().active_provider("refrain:net.session")};
                if (!session || session->instance == nullptr) {
                    return std::nullopt;
                }
                const auto *api{static_cast<const refrain::mod::provider_api *>(
                    session->instance)};
                if (api == nullptr || api->vtable == nullptr ||
                    api->self == nullptr) {
                    return std::nullopt;
                }
                const auto *table{
                    static_cast<const refrain_services_net_session_vtable *>(
                        api->vtable)};
                if (table->offline_profile == nullptr) {
                    return std::nullopt;
                }
                auto profile{
                    refrain::services::net_session::make_session_profile()};
                if (table->offline_profile(
                        api->self, refrain::contracts::to_borrowed(name),
                        &profile) != REFRAIN_STATUS_OK) {
                    return std::nullopt;
                }
                return refrain::server::permissions_player_profile{
                    .uuid = std::string{refrain::contracts::as_string_view(
                        profile.id)},
                    .name = std::string{
                        refrain::contracts::as_string_view(profile.name)}};
            };
        }
        static_cast<void>(refrain::server::install_offline_profile_lookup(
            rt.command_environment->permissions, rt.online_mode,
            std::move(offline_profiles)));
        log_permissions.info("permission administration is available to the "
                             "'refrain.permissions.admin' node");
    }
    rt.initial_permission_revision =
        rt.command_environment->permission_revision
            ? rt.command_environment->permission_revision()
            : 0U;
    rt.published_permission_revision = rt.initial_permission_revision;
    return 0;
}

[[nodiscard]] auto
create_session_services([[maybe_unused]] runtime_context &rt,
                        [[maybe_unused]] const server_run_options &options,
                        [[maybe_unused]] const server_service_handles &services,
                        [[maybe_unused]] world_port &world) -> int {
    // The first-party port owns the simulation table in this process, so the
    // session forwards to it without a copy. A contract port owns no such
    // table: the provider keeps it and hands the runtime a projection, so the
    // session reads a store that refreshes that projection once per tick.
    if (auto *table = world.players(); table != nullptr) {
        rt.player_store =
            std::make_unique<refrain::session::table_player_store>(*table);
    } else {
        rt.player_store = refrain::server::make_world_port_player_store(world);
    }
    rt.players.emplace(*rt.player_store);
    // Read the projection once before the listener starts: a provider without
    // a player table fails the boot here, naming the operation, instead of
    // ticking over an empty view.
    if (auto refreshed{(*rt.players).refresh()}; !refreshed) {
        return report_error(refreshed.error());
    }
    rt.tracking_chunks = static_cast<std::int32_t>(std::max<std::int64_t>(
        1, options.network.get_int64("entity_tracking_range", 512) / 16));
    using broadcast_budgets = refrain::server::entity_broadcaster::budgets;
    constexpr broadcast_budgets default_broadcast_budgets{};
    rt.broadcast_limits = broadcast_budgets::from_config(
        options.network.get_int64(
            "broadcast.info_bytes_per_tick",
            static_cast<std::int64_t>(
                default_broadcast_budgets.max_info_bytes_per_tick)),
        options.network.get_int64(
            "broadcast.queued_info_bytes",
            static_cast<std::int64_t>(
                default_broadcast_budgets.max_queued_info_bytes)),
        options.network.get_int64(
            "broadcast.visibility_pairs_per_tick",
            static_cast<std::int64_t>(
                default_broadcast_budgets.max_visibility_pairs_per_tick)),
        options.network.get_int64(
            "broadcast.spawns_per_tick",
            static_cast<std::int64_t>(
                default_broadcast_budgets.max_spawns_per_tick)));
    log_config.info(
        "broadcast is limited to {} info bytes per tick, {} queued info bytes, "
        "{} visibility pairs per tick and {} spawns per tick",
        rt.broadcast_limits.max_info_bytes_per_tick,
        rt.broadcast_limits.max_queued_info_bytes,
        rt.broadcast_limits.max_visibility_pairs_per_tick,
        rt.broadcast_limits.max_spawns_per_tick);
    rt.metadata_sync.emplace(rt.gateway, rt.entity_types, rt.tracking_chunks);
    rt.broadcaster.emplace(rt.gateway, rt.entity_types, rt.tracking_chunks,
                           rt.broadcast_limits);
    return 0;
}

void configure_mining_service(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    (*rt.broadcaster)
        .set_damage_handler([&world](std::uint64_t attacker,
                                     std::uint64_t target, float damage) {
            auto damaged{world.damage_player(
                target,
                static_cast<std::uint32_t>(sim::damage_source::player_attack),
                damage, attacker)};
            return damaged.has_value() && *damaged;
        });

    // Server-authoritative block breaking. The service owns one break record
    // per connection and reads the destroy time, the correct-tool rule and the
    // held tool from the content tables; the listener carries its stage
    // animations to the observers and the block-update corrections back to the
    // client whose prediction the server rejected.
    if (rt.block_mining && rt.item_tools) {
        rt.mining = std::make_unique<refrain::server::mining_service>(
            *rt.block_mining, *rt.item_tools, world,
            refrain::server::mining_service::outbound{
                .destroy_stage =
                    [&rt](std::uint64_t connection, std::int32_t entity_id,
                          const refrain::sim::block_pos &pos,
                          std::int32_t stage) {
                        if (rt.active_listener != nullptr) {
                            rt.active_listener->send_block_destroy_stage(
                                connection, entity_id, pos.x,
                                static_cast<std::int32_t>(pos.y), pos.z, stage);
                        }
                    },
                .block_state =
                    [&rt, &world](std::uint64_t connection,
                                  const refrain::sim::block_pos &pos,
                                  refrain::sim::block_state_id state) {
                        if (rt.active_listener == nullptr || !rt.tables ||
                            !rt.registries) {
                            return;
                        }
                        auto body{refrain::server::encode_block_update(
                            rt.packet_source,
                            refrain::sim::block_change{.pos = pos,
                                                       .old_state = state,
                                                       .new_state = state})};
                        if (!body) {
                            log_net.warn(
                                "failed to encode the block update for "
                                "connection {}: {}",
                                connection, body.error().message);
                            return;
                        }
                        rt.active_listener->send_raw(connection, *body);
                    },
            });
    }
}

void configure_network_base(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    rt.network_bridge =
        refrain::server::make_command_bridge(rt.command_environment);
    rt.network_inputs.hook_events = &rt.command_environment->hooks;
    auto &wiring{rt.wiring};
    rt.network_inputs.commands.tree =
        [&wiring](const net::player_identity &identity)
        -> std::shared_ptr<const net::command_tree> {
        const auto bridge{wiring.commands.load()};
        if (bridge == nullptr || !bridge->tree) {
            return nullptr;
        }
        return bridge->tree(identity);
    };
    rt.network_inputs.commands.execute =
        [&wiring](const net::player_identity &identity,
                  std::string_view input) -> net::command_feedback {
        const auto bridge{wiring.commands.load()};
        if (bridge == nullptr || !bridge->execute) {
            return {};
        }
        return bridge->execute(identity, input);
    };
    rt.network_inputs.commands.suggest =
        [&wiring](const net::player_identity &identity, std::string_view input,
                  std::int32_t cursor) -> net::suggestion_result {
        const auto bridge{wiring.commands.load()};
        if (bridge == nullptr || !bridge->suggest) {
            return {};
        }
        return bridge->suggest(identity, input, cursor);
    };
    rt.network_inputs.commands.revision = [&wiring]() -> std::uint64_t {
        const auto bridge{wiring.commands.load()};
        return bridge != nullptr && bridge->revision ? bridge->revision()
                                                     : std::uint64_t{0};
    };
    rt.network_inputs.policy.hardcore = rt.projection->level.hardcore;
    rt.network_inputs.policy.difficulty =
        rt.projection->level.difficulty >= 0 &&
                rt.projection->level.difficulty <= 3
            ? static_cast<std::uint32_t>(rt.projection->level.difficulty)
            : 2U;
    rt.network_inputs.policy.difficulty_locked =
        rt.projection->level.difficulty_locked;
    rt.network_inputs.join_state =
        [&rt](const refrain::net::player_identity &identity) {
            return rt.command_environment->join_state(identity.connection);
        };
    rt.network_inputs.fallback_bind_host =
        options.network.get_string("bind_host", "0.0.0.0");
    rt.network_inputs.fallback_port =
        static_cast<std::uint16_t>(options.network.get_int64("port", 25565));
    rt.network_inputs.fallback_compression = static_cast<std::int32_t>(
        options.network.get_int64("compression_threshold", 256));
    rt.network_inputs.fallback_view_distance = static_cast<std::int32_t>(
        options.network.get_int64("view_distance", 10));
    rt.network_inputs.fallback_simulation_distance = static_cast<std::int32_t>(
        options.network.get_int64("simulation_distance", 10));
    rt.network_inputs.fallback_max_players = static_cast<std::int32_t>(
        options.network.get_int64("status.max_players", 20));
    rt.network_inputs.fallback_online_mode =
        options.network.get_bool("online_mode", true);
    rt.network_inputs.fallback_secure_chat =
        options.network.get_bool("enforce_secure_profile", false);
    rt.network_inputs.fallback_motd =
        options.network.get_string("status.motd", "A Refrain Server");
    rt.network_inputs.make_transport = options.make_transport;
    rt.network_inputs.protocol = options.protocol;
    // The status and tab providers are installed by their submods; the
    // network callbacks stay installed and read the reversible wiring slots so
    // a stopped activation leaves no provider reachable. The status fallback
    // reproduces the network server's static config status when no dynamic
    // provider is active.
    const auto network_view{options.network};
    rt.network_inputs.status =
        [&wiring, network_view](
            const net::status_request_context &context) -> net::status_info {
        if (const auto provider{wiring.status.load()}; provider != nullptr) {
            return (*provider)(context);
        }
        net::status_info info{};
        info.description =
            network_view.get_string("status.motd", "A Refrain Server");
        info.max_players = static_cast<std::int32_t>(
            network_view.get_int64("status.max_players", 20));
        // Refrain delivers player chat as unsigned system_chat and never
        // validates chat signatures, so advertising secure-chat enforcement
        // would be untrue even when the compatibility setting is true.
        info.enforces_secure_chat = false;
        return info;
    };
    if (options.tab) {
        rt.network_inputs.tab =
            [&wiring](const net::player_identity &identity) -> net::tab_view {
            const auto provider{wiring.tab.load()};
            if (provider == nullptr) {
                return {};
            }
            return (*provider)(identity);
        };
    }
    if (options.encode_tab) {
        rt.network_inputs.encode_tab = [&wiring](std::string_view header,
                                                 std::string_view footer)
            -> refrain::result<std::vector<std::byte>> {
            const auto encoder{wiring.encode_tab.load()};
            if (encoder == nullptr) {
                return std::unexpected{
                    refrain::make_error(refrain::error_code::not_initialized,
                                        "tab encoder is not mounted")};
            }
            return (*encoder)(header, footer);
        };
    }
    rt.spawn_chunk_x = block_to_column(rt.projection->level.spawn_x);
    rt.spawn_chunk_z = block_to_column(rt.projection->level.spawn_z);
}

void install_join_leave_callbacks(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    // The network shell queues this event from its I/O thread and delivers it
    // from `listener->tick()`, so the session table stays simulation-owned.
    rt.wiring.session_join = [&rt](const net::player_identity &identity) {
        const auto mode{
            rt.command_environment->join_state(identity.connection).mode};
        const auto added{(*rt.players)
                             .add_player(identity.connection, identity.id,
                                         std::string{identity.name},
                                         std::string{identity.world},
                                         rt.spawn_x, rt.spawn_y, rt.spawn_z,
                                         static_cast<std::uint32_t>(mode))};
        if (added) {
            static_cast<void>(
                rt.views.update(identity.connection, rt.spawn_chunk_x,
                                rt.spawn_chunk_z, rt.view_distance));
            rt.join_accepted = true;
        }
    };
    rt.wiring.broadcast_join = [&rt](const net::player_identity &identity) {
        if (rt.join_accepted) {
            (*rt.broadcaster).joined(identity.connection);
        }
    };
    rt.wiring.external_join = options.player_join;
    rt.wiring.session_leave = [&rt](const net::player_identity &identity) {
        if (rt.mining) {
            rt.mining->reset(identity.connection);
        }
        const auto leaving{(*rt.players).player_of(identity.connection)};
        rt.last_left = leaving == nullptr
                           ? std::nullopt
                           : std::optional<refrain::session::player>{*leaving};
        static_cast<void>((*rt.players).remove_player(identity.connection));
        static_cast<void>(rt.views.remove(identity.connection));
        if (rt.metadata_sync) {
            rt.metadata_sync->left(identity.connection);
        }
        rt.survival_sent.erase(identity.connection);
    };
    rt.wiring.broadcast_leave = [&rt](const net::player_identity &) {
        if (rt.last_left) {
            (*rt.broadcaster).left(*rt.last_left);
        }
    };
    rt.wiring.external_leave = options.player_leave;
    rt.network_inputs.player_join =
        [&rt](const refrain::net::player_identity &identity) {
            rt.join_accepted = false;
            montage::dispatch_payload payload{
                .number = static_cast<std::int64_t>(identity.connection),
                .context = &identity,
            };
            (void)(*rt.composed)
                .root()
                .dispatch_session_observer(server_wiring_events::session_join,
                                           payload);
        };
    rt.network_inputs.player_leave =
        [&rt](const refrain::net::player_identity &identity) {
            rt.last_left.reset();
            montage::dispatch_payload payload{
                .number = static_cast<std::int64_t>(identity.connection),
                .context = &identity,
            };
            (void)(*rt.composed)
                .root()
                .dispatch_session_observer(server_wiring_events::session_leave,
                                           payload);
        };
}

void install_movement_callbacks(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    rt.network_inputs
        .movement = [&rt, &world](const refrain::net::movement_event &event) {
        auto moved{world.submit_player_move(event.connection, event.x, event.y,
                                            event.z, event.yaw, event.pitch,
                                            event.on_ground)};
        if (!moved) {
            log_net.warn("failed to validate the movement report of connection "
                         "{}: {}",
                         event.connection, moved.error().message);
            return;
        }
        if (moved->corrected && rt.active_listener != nullptr) {
            // The client reported a position the world does not allow.
            // Send the authoritative position and keep the teleport
            // confirmation handshake, so the client's next packets are
            // not validated against the stale position. A break in flight
            // must not finish from the old position.
            log_net.debug("rejected the movement report of connection {} at "
                          "({:.3f}, {:.3f}, {:.3f}) and sent the position "
                          "({:.3f}, {:.3f}, {:.3f}) back",
                          event.connection, event.x, event.y, event.z, moved->x,
                          moved->y, moved->z);
            if (rt.mining) {
                rt.mining->reset(event.connection);
            }
            rt.active_listener->teleport_player(event.connection, moved->x,
                                                moved->y, moved->z, moved->yaw,
                                                moved->pitch);
        }
        static_cast<void>(rt.views.update(
            event.connection, view_chunk(moved->x), view_chunk(moved->z),
            std::min(moved->view_distance, rt.view_distance)));
    };
    rt.network_inputs.input =
        [&world](const refrain::net::player_input_event &event) {
            if (auto applied{
                    world.set_player_input(event.connection, event.flags)};
                !applied) {
                log_net.warn("failed to apply player input for connection "
                             "{}: {}",
                             event.connection, applied.error().message);
            }
        };
    rt.network_inputs.flight = [&world,
                                &rt](const refrain::net::flight_event &event) {
        auto projected{world.player(event.connection)};
        if (!projected) {
            return;
        }
        const auto may_fly{projected->game_mode == sim::game_mode_creative ||
                           projected->game_mode == sim::game_mode_spectator};
        if (event.flying && may_fly) {
            if (auto applied{world.set_player_flying(event.connection, true)};
                !applied) {
                log_net.warn("failed to set flight for connection {}: {}",
                             event.connection, applied.error().message);
            }
        } else if (!event.flying) {
            if (auto applied{world.set_player_flying(event.connection, false)};
                !applied) {
                log_net.warn("failed to clear flight for connection {}: {}",
                             event.connection, applied.error().message);
            }
        } else if (rt.active_listener != nullptr) {
            // A survival client asked to fly: re-send the abilities for
            // its mode, which also clears the client-side flight flag.
            rt.active_listener->set_player_game_mode(
                event.connection,
                static_cast<refrain::net::game_mode>(projected->game_mode));
        }
    };
}

void install_teleport_confirm_callback(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    rt.network_inputs
        .teleport_confirm = [&rt,
                             &world](const refrain::net::teleport_confirm_event
                                         &event) {
        const auto update_view = [&rt](std::uint64_t connection, double x,
                                       double z, std::int32_t view_distance) {
            static_cast<void>(
                rt.views.update(connection, view_chunk(x), view_chunk(z),
                                std::min(view_distance, rt.view_distance)));
        };
        // The server pose is the snap anchor and a chunk coordinate
        // below, so a non-finite component or a position outside the
        // addressable world has no valid conversion. The reported
        // rotation is adopted by both policies, so it must be finite as
        // well; the reported position is validated as movement in the
        // default vanilla mode instead of being checked here.
        if (!finite_position(event.x, event.y, event.z, event.yaw,
                             event.pitch) ||
            !addressable_position(event.x, event.y, event.z)) {
            log_net.warn(
                "refused the teleport confirmation of connection {} "
                "because the server position is not finite or outside the "
                "world",
                event.connection);
            return;
        }
        if (!std::isfinite(event.reported_yaw) ||
            !std::isfinite(event.reported_pitch)) {
            log_net.warn("refused the teleport confirmation of connection {} "
                         "because the reported rotation is not finite",
                         event.connection);
            return;
        }
        if (rt.mining) {
            rt.mining->reset(event.connection);
        }
        const auto hardened{event.mode ==
                            refrain::net::teleport_confirmation_mode::hardened};
        if (auto reset{world.set_player_position(event.connection, event.x,
                                                 event.y, event.z)};
            !reset) {
            log_net.warn(
                "failed to reset the teleport position of connection {}: "
                "{}",
                event.connection, reset.error().message);
            return;
        }
        // Keep the server-sent position and, in hardened mode, the
        // client's view angle; the reported position never reaches the
        // authoritative record there.
        const auto yaw{hardened ? event.reported_yaw : event.yaw};
        const auto pitch{hardened ? event.reported_pitch : event.pitch};
        if (auto turned{world.set_player_transform(
                event.connection, event.x, event.y, event.z, yaw, pitch)};
            !turned) {
            log_net.warn("failed to set the teleport pose of connection {}: {}",
                         event.connection, turned.error().message);
            return;
        }
        if (hardened) {
            if (auto projected{world.player(event.connection)}; projected) {
                update_view(event.connection, projected->x, projected->z,
                            projected->view_distance);
            } else {
                log_net.warn("failed to read the teleport pose of "
                             "connection {}: {}",
                             event.connection, projected.error().message);
            }
            return;
        }
        // Vanilla mode: the acknowledgement ends the handshake at the
        // server-sent position and then reports a movement from that
        // position. The shared movement validator accepts a reachable
        // delta or rejects it with a fresh corrective teleport.
        auto verdict{world.submit_player_move(
            event.connection, event.reported_x, event.reported_y,
            event.reported_z, event.reported_yaw, event.reported_pitch, false)};
        if (!verdict) {
            log_net.warn("failed to validate the teleport confirmation of "
                         "connection {}: {}",
                         event.connection, verdict.error().message);
            return;
        }
        if (verdict->corrected) {
            const auto target_yaw{sim::wrap_degrees(event.reported_yaw)};
            const auto target_pitch{sim::wrap_degrees(event.reported_pitch)};
            log_net.debug("rejected the teleport confirmation position of "
                          "connection {} at ({:.3f}, {:.3f}, {:.3f}) and "
                          "sent the position ({:.3f}, {:.3f}, {:.3f}) back",
                          event.connection, event.reported_x, event.reported_y,
                          event.reported_z, verdict->x, verdict->y, verdict->z);
            if (auto turned{world.set_player_transform(
                    event.connection, verdict->x, verdict->y, verdict->z,
                    target_yaw, target_pitch)};
                !turned) {
                log_net.warn("failed to apply the corrected teleport pose of "
                             "connection {}: {}",
                             event.connection, turned.error().message);
                return;
            }
            if (rt.active_listener != nullptr) {
                rt.active_listener->teleport_player(
                    event.connection, verdict->x, verdict->y, verdict->z,
                    target_yaw, target_pitch);
            }
        }
        update_view(event.connection, verdict->x, verdict->z,
                    verdict->view_distance);
    };
}

void install_view_and_combat_callbacks(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    rt.wiring.broadcast_attack =
        [&rt](const refrain::net::attack_event &event) {
            (*rt.broadcaster).attack((*rt.players), event);
        };
    rt.wiring.broadcast_animation = [&rt](std::uint64_t connection,
                                          std::int8_t action) {
        (*rt.broadcaster).animation((*rt.players), connection, action);
    };
    rt.wiring.broadcast_play_ready =
        [&rt](const refrain::net::player_identity &identity) {
            (*rt.broadcaster).play_ready((*rt.players), identity.connection);
        };
    rt.wiring.broadcast_respawn = [&rt](std::uint64_t connection) {
        (*rt.broadcaster).respawn((*rt.players), connection);
    };
    rt.network_inputs.view_distance =
        [&rt](const refrain::net::view_distance_event &event) {
            // The server owns the viewport: a client asking for more than the
            // configured distance gets the configured one, and a client asking
            // for nothing still gets the minimum renderable square. The loader
            // rejects an out-of-range configured distance, so this call is a
            // defense in depth for an embedding rather than the primary check.
            const auto clamped_distance{
                clamp_view_distance(event.distance, rt.view_distance)};
            static_cast<void>(
                (*rt.players)
                    .set_view_distance(event.connection, clamped_distance));
            const auto player{(*rt.players).player_of(event.connection)};
            if (player != nullptr) {
                static_cast<void>(
                    rt.views.update(event.connection, view_chunk(player->x),
                                    view_chunk(player->z), clamped_distance));
            }
        };
    rt.network_inputs.attack = [&rt, &world](
                                   const refrain::net::attack_event &event) {
        if (rt.active_listener == nullptr) {
            return;
        }
        auto attacker{world.player(event.connection)};
        if (!attacker) {
            return;
        }
        auto target{world.player_by_entity(
            static_cast<sim::entity_id>(event.target_entity))};
        if (!target || target->entity_id == attacker->entity_id ||
            target->dead || attacker->game_mode == sim::game_mode_spectator) {
            return;
        }
        // Vanilla's player attack reach is three blocks from the eye.
        const auto dx{target->x - attacker->x};
        const auto dy{target->y + 0.9 - (attacker->y + 1.62)};
        const auto dz{target->z - attacker->z};
        if (dx * dx + dy * dy + dz * dz > 9.0) {
            return;
        }
        montage::dispatch_payload payload{
            .number = static_cast<std::int64_t>(event.connection),
            .context = &event,
        };
        (void)(*rt.composed)
            .root()
            .dispatch(server_wiring_events::broadcast_attack,
                      montage::dispatch_mode::emit, payload);
    };
    rt.network_inputs.animation = [&rt](std::uint64_t connection,
                                        std::int8_t action) {
        if (rt.active_listener != nullptr) {
            montage::dispatch_payload payload{
                .number = static_cast<std::int64_t>(connection),
                .detail = static_cast<std::int64_t>(action),
            };
            (void)(*rt.composed)
                .root()
                .dispatch(server_wiring_events::broadcast_animation,
                          montage::dispatch_mode::emit, payload);
        }
    };
    rt.network_inputs.play_ready =
        [&rt](const refrain::net::player_identity &identity) {
            if (rt.active_listener != nullptr) {
                montage::dispatch_payload payload{
                    .number = static_cast<std::int64_t>(identity.connection),
                    .context = &identity,
                };
                (void)(*rt.composed)
                    .root()
                    .dispatch(server_wiring_events::broadcast_play_ready,
                              montage::dispatch_mode::emit, payload);
            }
        };
    rt.network_inputs.respawn_request = [&world](std::uint64_t connection) {
        auto projected{world.player(connection)};
        return projected.has_value() && projected->dead;
    };
    rt.network_inputs.respawn = [&rt, &world](std::uint64_t connection) {
        if (rt.mining) {
            rt.mining->reset(connection);
        }
        if (auto respawned{world.respawn_player(
                connection, rt.spawn_x, rt.spawn_y, rt.spawn_z, 0.0F, 0.0F)};
            !respawned) {
            log_net.warn("failed to respawn connection {}: {}", connection,
                         respawned.error().message);
            return;
        }
        montage::dispatch_payload payload{
            .number = static_cast<std::int64_t>(connection),
        };
        (void)(*rt.composed)
            .root()
            .dispatch(server_wiring_events::broadcast_respawn,
                      montage::dispatch_mode::emit, payload);
    };
}

void install_block_callbacks(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    rt.network_inputs.verify_session = options.verify_session;
    rt.network_inputs.seed = rt.projection->level.seed;
    rt.network_inputs.spawn_x =
        static_cast<double>(rt.projection->level.spawn_x) + 0.5;
    rt.network_inputs.spawn_y =
        static_cast<double>(rt.projection->level.spawn_y);
    rt.network_inputs.spawn_z =
        static_cast<double>(rt.projection->level.spawn_z) + 0.5;
    rt.network_inputs.registry_catalog_path = rt.protocol_registry_path;
    // Apply one block mutation and publish it on the contract's event type.
    // The world records the previous state; forwarding the same triple keeps a
    // listener's view identical to the state the world committed.
    const auto apply_block = [&world](const refrain::sim::block_pos &pos,
                                      refrain::sim::block_state_id value) {
        const auto before{world.block_at(pos)};
        const auto applied{
            world.set_blocks(std::array<refrain::sim::block_change, 1>{
                refrain::sim::block_change{
                    .pos = pos, .old_state = before, .new_state = value}})};
        return applied.has_value();
    };
    // The game-mode rules and the interaction reach are enforced before a
    // placement changes the world: adventure and spectator cannot edit, and an
    // edit must be close to the player's eye. Breaking has its own rules in the
    // mining service; neither path models neighbour updates yet.
    const auto may_edit = [&world](std::uint64_t connection, std::int32_t x,
                                   std::int32_t y, std::int32_t z) {
        auto projected{world.player(connection)};
        if (!projected || projected->dead) {
            return false;
        }
        if (projected->game_mode == sim::game_mode_spectator ||
            projected->game_mode == sim::game_mode_adventure) {
            return false;
        }
        const auto reach{projected->game_mode == sim::game_mode_creative ? 6.0
                                                                         : 5.0};
        const auto dx{static_cast<double>(x) + 0.5 - projected->x};
        const auto dy{static_cast<double>(y) + 0.5 - (projected->y + 1.62)};
        const auto dz{static_cast<double>(z) + 0.5 - projected->z};
        return dx * dx + dy * dy + dz * dz <= reach * reach;
    };
    // The selected hotbar slot is part of the player record: the break rules
    // read the held tool from it and the console can inspect it.
    rt.network_inputs.held_slot = [&world](std::uint64_t connection,
                                           std::uint8_t slot) {
        if (auto changed{world.set_player_selected_slot(connection, slot)};
            !changed) {
            log_net.warn("failed to set the selected slot of connection "
                         "{} to {}: {}",
                         connection, slot, changed.error().message);
        }
    };
    const auto action_pos = [](const refrain::net::break_action_event &event) {
        return refrain::sim::block_pos{
            event.x, static_cast<std::int16_t>(event.y), event.z};
    };
    rt.network_inputs.start_destroy_block =
        [&rt, action_pos](const refrain::net::break_action_event &event) {
            if (rt.mining) {
                rt.mining->start(event.connection, action_pos(event));
            }
        };
    rt.network_inputs.stop_destroy_block =
        [&rt, action_pos](const refrain::net::break_action_event &event) {
            if (rt.mining) {
                rt.mining->stop(event.connection, action_pos(event));
            }
        };
    rt.network_inputs.abort_destroy_block =
        [&rt, action_pos](const refrain::net::break_action_event &event) {
            if (rt.mining) {
                rt.mining->abort(event.connection, action_pos(event));
            }
        };
    // TODO: placing ignores the held item, placement rules and orientation;
    // every placement writes minecraft:stone.
    rt.network_inputs.place_block = [&world, apply_block,
                                     may_edit](std::uint64_t connection,
                                               std::int32_t x, std::int32_t y,
                                               std::int32_t z) {
        if (y < std::numeric_limits<std::int16_t>::min() ||
            y > std::numeric_limits<std::int16_t>::max() ||
            !may_edit(connection, x, y, z)) {
            return false;
        }
        auto interned{world.intern_block(std::string{"minecraft:stone"})};
        if (!interned) {
            return false;
        }
        const auto stone{*interned};
        return apply_block(
            refrain::sim::block_pos{x, static_cast<std::int16_t>(y), z}, stone);
    };
}

void refresh_resource_pack_delivery([[maybe_unused]] runtime_context &rt);

void configure_resource_pack_delivery(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    // Delivery is configured once, before the listener exists, so the first
    // announcement can ride in the listener inputs instead of being replayed to
    // connections that have not been accepted yet.
    rt.resource_pack.emplace(
        refrain::server::resource_pack_settings_from_config(options.network));
    if (options.mod_host != nullptr) {
        // The built-in content image is a mod bundle, not a mounted content
        // layer, so its bytes have to be handed over explicitly. A failure here
        // only costs the built-in baseline: the operator's own layers still
        // compose, so it is reported and delivery continues.
        if (auto loaded{rt.resource_pack->set_builtin_image(
                options.mod_host->builtin_image_bytes())};
            !loaded) {
            log_resource_pack.warn("{}", loaded.error().message);
        }
    }
    if (!rt.resource_pack->enabled()) {
        log_resource_pack.info("{}", rt.resource_pack->unavailable_reason());
        return;
    }
    refresh_resource_pack_delivery(rt);
}

void refresh_resource_pack_delivery([[maybe_unused]] runtime_context &rt) {
    if (!rt.resource_pack || !rt.resource_pack->enabled()) {
        return;
    }
    // The live snapshot is taken here, at the tick boundary, so the composed
    // archive always matches the content the tick is about to run: the pack and
    // the datapacks a client sees come from one published generation.
    const auto snapshot{refrain::server::published_content_view()};
    const data::content_view *view{snapshot.view != nullptr ? &*snapshot.view
                                                            : nullptr};
    auto announced{rt.resource_pack->republish(view)};
    if (!announced) {
        // The previous pack stays announced; the composition failure names the
        // layer and path, so the operator can fix the content and reload.
        log_resource_pack.error("{}", announced.error().message);
        return;
    }
    if (!rt.resource_pack->changed()) {
        return;
    }
    // Announcements are applied where a client will actually see them: the boot
    // path stores the announcement in the listener inputs before the network
    // server exists, a reload hands it to the running server, which pops the
    // replaced pack before pushing the new one.
    if (rt.active_listener != nullptr) {
        rt.active_listener->set_resource_pack(*announced);
    } else {
        rt.network_inputs.resource_pack = *announced;
    }
    if (!announced->has_value()) {
        log_resource_pack.info(
            "withdrew the resource pack because no content layer carries a "
            "client asset");
        return;
    }
    if (const auto &report{rt.resource_pack->report()}; report.has_value()) {
        std::size_t overridden{};
        for (const auto &language : report->languages) {
            overridden += language.overridden;
        }
        log_resource_pack.info(
            "published resource pack {} with {} file{} and {} locale{}, "
            "excluding {} entries and overriding {} key{}",
            rt.resource_pack->hash(), report->files.size(),
            report->files.size() == 1U ? "" : "s", report->languages.size(),
            report->languages.size() == 1U ? "" : "s", report->excluded,
            overridden, overridden == 1U ? "" : "s");
    } else {
        log_resource_pack.info("published resource pack {}",
                               rt.resource_pack->hash());
    }
}

void start_listener([[maybe_unused]] runtime_context &rt,
                    [[maybe_unused]] const server_run_options &options,
                    [[maybe_unused]] const server_service_handles &services,
                    [[maybe_unused]] world_port &world) {
    auto network{refrain::net::server::start(std::move(rt.network_inputs),
                                             options.network)};
    if (!network) {
        log_net.error("failed to start listening on {}:{}: {}",
                      options.network.get_string("bind_host", "0.0.0.0"),
                      options.network.get_int64("port", 25565),
                      network.error().message);
    } else {
        rt.listener = std::move(*network);
        rt.active_listener = rt.listener.get();
        rt.gateway.reset(rt.active_listener);
        rt.command_environment->listener = rt.listener.get();
        log_net.info("listening on {}:{}",
                     options.network.get_string("bind_host", "0.0.0.0"),
                     rt.listener->local_port());
        log_server.info(
            "ready for Minecraft {} clients, type help for console commands "
            "and stop to shut down",
            options.game_version);
        if (options.on_listening) {
            options.on_listening(rt.listener->local_port());
        }
    }
}

void configure_chunk_streaming_wiring(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    // The chunk streaming submod applies once the listener and the protocol
    // tables exist; these callbacks are its attach, detach and tick bodies.
    rt.wiring.attach_chunks = [&rt, &options, &world]() -> status {
        // Chunk streaming owns its state (per-connection viewports and the
        // shared encoded chunk cache) and is attached once the listener and
        // the tables exist.
        if (rt.listener && rt.tables && rt.registries) {
            using chunk_backlog =
                refrain::server::chunk_streamer::backlog_limits;
            constexpr chunk_backlog default_chunk_backlog{};
            const auto chunk_limits{chunk_backlog::from_config(
                options.network.get_int64(
                    "chunk_stream.max_connection_backlog",
                    static_cast<std::int64_t>(
                        default_chunk_backlog.max_connection_bytes)),
                options.network.get_int64(
                    "chunk_stream.max_total_backlog",
                    static_cast<std::int64_t>(
                        default_chunk_backlog.max_total_bytes)))};
            log_config.info("chunk stream backlog is limited to {} bytes per "
                            "connection and "
                            "{} bytes in total",
                            chunk_limits.max_connection_bytes,
                            chunk_limits.max_total_bytes);
            (void)refrain::server::prepare_chunk_encode_tables(
                rt.packet_source);
            rt.chunks.attach(rt.gateway, rt.packet_source, chunk_limits);
        }

        // Generated entities follow the column that carries them: the streamer
        // announces them with the normal entity packets when the column is
        // sent and removes them when it leaves the viewport. A port whose
        // provider keeps its columns in another process has no in-process world
        // and therefore no entity records to announce.
        if (auto *sim_level{world.sim_world()}; sim_level != nullptr) {
            rt.chunks.set_entity_source(
                [sim_level](refrain::sim::chunk_pos pos) {
                    return sim_level->chunk_entities(pos);
                });
        }
        return status_ok();
    };
    rt.wiring.detach_chunks = [&rt, &world]() { rt.chunks.detach(world); };
    rt.wiring.tick_chunks = [&rt, &world](std::uint64_t tick_start_ns) {
        rt.chunks.tick(world, *rt.players, rt.views, tick_start_ns);
        rt.chunks.broadcast_updates(world);
    };
}

[[nodiscard]] auto define_world_state_publisher(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) -> status {
    // Publish the world clock and weather the login burst reads. The clock
    // lives in the simulation thread; the listener copies the values under its
    // own lock.
    rt.have_published_weather = false;
    rt.wiring.broadcast_tick = [&rt, &world]() {
        (*rt.broadcaster).tick((*rt.players));
        auto *sim_level{world.sim_world()};
        if (sim_level == nullptr || !rt.metadata_sync) {
            return;
        }
        const auto entities{sim_level->entities()};
        std::vector<sim::entity_state> states;
        states.reserve(entities.size());
        entities.each([&states](const sim::entity_state &state) {
            states.push_back(state);
        });
        // Network players arrive with an empty world name; the runtime world
        // is the single dimension they all occupy.
        if (auto synced{rt.metadata_sync->tick(*rt.players, states, {})};
            !synced) {
            log_server.error("failed to synchronize entity metadata: {}",
                             synced.error().message);
            rt.tick_hook_failed = true;
            if (rt.state) {
                rt.state->stop->store(true, std::memory_order_release);
            }
        }
    };
    rt.wiring.broadcast_world_time = [&rt]() {
        if (rt.listener) {
            rt.listener->broadcast_world_time();
        }
    };
    rt.wiring.publish_world_state = [&rt, &world]() {
        if (!rt.listener) {
            return;
        }
        auto state{world.read_clock()};
        if (!state) {
            log_world.debug("failed to read the world clock and weather: {}",
                            state.error().message);
            return;
        }
        const auto &snapshot{state->clock};
        const auto &weather{state->weather};
        rt.listener->set_world_state(net::world_state_snapshot{
            .game_time = snapshot.game_time,
            .clock_total_ticks = snapshot.total_ticks,
            .clock_partial_tick = snapshot.partial_tick,
            .clock_rate = snapshot.paused ? 0.0F : snapshot.rate,
            .raining = weather.raining,
            .rain_level = weather.rain_level,
            .thunder_level = weather.thunder_level,
        });
        if (rt.have_published_weather) {
            if (rt.published_world_state.raining != weather.raining) {
                rt.listener->broadcast_game_event(weather.raining ? 1 : 2,
                                                  0.0F);
            }
            if (rt.published_world_state.rain_level != weather.rain_level) {
                rt.listener->broadcast_game_event(7, weather.rain_level);
            }
            if (rt.published_world_state.thunder_level !=
                weather.thunder_level) {
                rt.listener->broadcast_game_event(8, weather.thunder_level);
            }
        }
        rt.published_world_state.raining = weather.raining;
        rt.published_world_state.rain_level = weather.rain_level;
        rt.published_world_state.thunder_level = weather.thunder_level;
        rt.have_published_weather = true;
    };
    return dispatch_server_tick_hook((*rt.composed).root(),
                                     server_wiring_events::world_publish);
}

[[nodiscard]] auto initialize_inventory_and_maintenance(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) -> int {
    rt.inventory.emplace(rt.gateway, rt.tables ? &*rt.tables : nullptr,
                         rt.registries ? &*rt.registries : nullptr);

    if (auto started{rt.maintenance.start(world, rt.effective)}; !started) {
        return report_error(started.error());
    }
    // A residency unload writes a dirty column synchronously. Wait for the
    // autosave writer to go idle first, so an older snapshot of the same
    // column cannot land on disk after the newer unload flush.
    rt.chunks.set_unload_barrier([&rt] { rt.maintenance.drain(); });
    return 0;
}

[[nodiscard]] auto create_server_composition(runtime_context &rt,
                                             const server_run_options &options)
    -> status {
    const auto &composition_services{options.mod_host != nullptr
                                         ? options.mod_host->services()
                                         : rt.standalone_services};
    rt.composed.emplace(composition_services, montage::affinity::current(1),
                        nullptr, options.config);
    if (options.mod_host != nullptr) {
        if (const auto *overlay{options.mod_host->config_overlay_state()};
            overlay != nullptr) {
            rt.composed->set_config_overlay(*overlay);
        }
    }
    std::string status_instance{};
    std::string tab_instance{};
    std::string lifecycle_instance{};
    if (options.mod_host != nullptr) {
        // Bind the optional session extension services so replacing one of
        // their providers rebuilds the built-in submod that exposes it.
        const auto bind_first_active =
            [&rt, &options](std::string_view service) -> std::string {
            for (const auto &instance :
                 options.mod_host->services().active_instances(service)) {
                if (rt.composed->root()
                        .bind_current(
                            service,
                            refrain::contracts::composition_kind::instanced,
                            instance, "^1.0.0")
                        .has_value()) {
                    return instance;
                }
            }
            return {};
        };
        status_instance =
            bind_first_active(builtin_server_submod::session_status_service);
        tab_instance =
            bind_first_active(builtin_server_submod::session_tab_service);
        lifecycle_instance =
            bind_first_active(builtin_server_submod::session_lifecycle_service);
    }
    if (auto mounted{mount_builtin_server_submods(
            *rt.composed, rt.wiring,
            builtin_server_providers{
                .status = options.status,
                .tab = options.tab,
                .encode_tab = options.encode_tab,
                .commands = rt.network_bridge,
                .status_instance = std::move(status_instance),
                .tab_instance = std::move(tab_instance),
                .lifecycle_instance = std::move(lifecycle_instance),
            })};
        !mounted) {
        return mounted;
    }
    return rt.composed->activate();
}

[[nodiscard]] auto
start_console([[maybe_unused]] runtime_context &rt,
              [[maybe_unused]] const server_run_options &options,
              [[maybe_unused]] const server_service_handles &services,
              [[maybe_unused]] world_port &world) -> int {
    rt.state = std::make_shared<runtime_state>();
    rt.state->heartbeat_ns.store(refrain::core::now_ns(),
                                 std::memory_order_relaxed);

    rt.commands.emplace(
        console_dependencies{.world = &world,
                             .maintenance = &rt.maintenance,
                             .listener = rt.listener.get(),
                             .config = options.config,
                             .stop = rt.state->stop.get(),
                             .mods = &*rt.mods_management,
                             .permissions =
                                 &rt.command_environment->permissions,
                             .commands = rt.command_environment.get()},
        rt.metrics);
    // The console submod registered its command on the composition scope when
    // the composition was mounted; its handler reads this callback at dispatch
    // time.
    rt.wiring.console = [&rt](std::string_view line) {
        (*rt.commands).execute(line, rt.composed_tick);
    };
    rt.console.emplace(
        [&](std::string_view line, const refrain::core::tick_info &tick) {
            rt.composed_tick = tick;
            (void)rt.composed->root().dispatch_command("console", line);
        });

    if (!options.command_file.empty() && !options.script_file.empty()) {
        return report_error(refrain::make_error(
            refrain::error_code::invalid_argument,
            "refrain-server: --cmd-file and --script are mutually exclusive"));
    }
    if (!options.script_file.empty()) {
        auto text{refrain::core::io::read_text(
            options.script_file,
            {.max_bytes = max_console_file_bytes, .allow_symlink = false})};
        if (!text) {
            return report_error(text.error());
        }
        auto parsed{refrain::sim::parse_replay_script(*text)};
        if (!parsed) {
            return report_error(parsed.error());
        }
        (*rt.console).load_replay(std::move(*parsed));
    }
    if (!options.command_file.empty()) {
        auto text{refrain::core::io::read_text(
            options.command_file,
            {.max_bytes = max_console_file_bytes, .allow_symlink = false})};
        if (!text) {
            return report_error(text.error());
        }
        (*rt.console).push_text(*text);
    } else if (options.script_file.empty()) {
        (*rt.console).start_stdin(rt.state->stop);
    }
    return 0;
}

void start_watchdog([[maybe_unused]] runtime_context &rt,
                    [[maybe_unused]] const server_run_options &options,
                    [[maybe_unused]] const server_service_handles &services,
                    [[maybe_unused]] world_port &world) {
    if (rt.watchdog_timeout > 0) {
        rt.watchdog = std::thread{[&rt, timeout = rt.watchdog_timeout] {
            refrain::log::set_thread_name("watchdog");
            const auto timeout_ns{static_cast<std::int64_t>(timeout) *
                                  1'000'000LL};
            bool warned{false};
            while (!rt.state->stop->load(std::memory_order_acquire)) {
                std::this_thread::sleep_for(std::chrono::milliseconds{250});
                const auto heartbeat{
                    rt.state->heartbeat_ns.load(std::memory_order_relaxed)};
                const auto stalled{heartbeat != 0 &&
                                   refrain::core::now_ns() - heartbeat >
                                       timeout_ns};
                if (stalled && !warned) {
                    log_server.warn("tick stalled for {}ms", timeout);
                    warned = true;
                } else if (!stalled && warned) {
                    log_server.info("tick recovered");
                    warned = false;
                }
            }
        }};
    }
}

void start_tick_clock([[maybe_unused]] runtime_context &rt,
                      [[maybe_unused]] const server_run_options &options,
                      [[maybe_unused]] const server_service_handles &services,
                      [[maybe_unused]] world_port &world) {
    rt.clock.start();
    rt.ticks_run = 0;
    rt.player_projection_failed = false;
    rt.provider_validation_failed = false;
    log_server.info("target tick rate is {} tps",
                    refrain::core::ticks_per_second);
}

[[nodiscard]] auto
commit_tick_boundary([[maybe_unused]] runtime_context &rt,
                     [[maybe_unused]] const server_run_options &options,
                     [[maybe_unused]] const server_service_handles &services,
                     [[maybe_unused]] world_port &world) -> int {
    // Publish a staged mod composition change at the tick boundary before
    // anything in this tick can call a provider: the registry switch is
    // atomic, retired generations are drained outside the tick and the
    // loaders' unload hooks run here. No package or store IO happens in
    // the tick, that all happened while the change was staged.
    if (auto committed{refrain::app::commit_staged_mod_changes()}; !committed) {
        log_server.error("failed to commit a staged mod composition change: {}",
                         committed.error().message);
    }
    // Rebuild scope activations whose injected provider slots changed in
    // the committed epoch at the same tick boundary, before this tick calls
    // any provider.
    if (options.mod_host != nullptr) {
        const auto report{
            (*rt.composed).commit_epoch(options.mod_host->services().epoch())};
        for (const auto &failure : report.errors) {
            log_server.error("failed to rebuild a composition activation: {}",
                             failure.message);
        }
    }
    // The world/sim/storage providers are restart-required: the lifecycle
    // refuses to replace them while the loop holds their live state, so a
    // changed generation means the cached tables no longer belong to the
    // committed composition. Re-querying cannot hand over the live world,
    // so stop instead of calling a provider the lifecycle retired.
    if (options.mod_host != nullptr) {
        if (auto valid{refrain::server::validate_cached_providers(
                services, options.mod_host->services())};
            !valid) {
            log_server.error("{}", valid.error().message);
            rt.provider_validation_failed = true;
            rt.state->stop->store(true, std::memory_order_release);
            return 1;
        }
    }
    // Publish a finished content view rebuild at the same boundary. The
    // commit only swaps a shared pointer: the pack IO and the validation
    // happened on the builder thread, so a slow layer never blocks the
    // tick. A failed rebuild is rolled back; a registry container change is
    // refused as restart-required and the live view stays; a registry
    // document change publishes an immutable registry generation with the
    // new view. The service logs the outcome.
    if (rt.content_reload_service) {
        const auto committed{rt.content_reload_service->commit()};
        if (committed.published) {
            refrain::server::publish_content_view(
                rt.content_reload_service->snapshot());
            // The delivered archive follows the content it was composed from,
            // so a reload that changed a language table is announced at the
            // same boundary and an identical rebuild is not announced at all.
            refresh_resource_pack_delivery(rt);
        }
    }
    // The provider ticks its own player table at the end of the loop body,
    // so the projection is re-read here, before this tick's commands and
    // packets read it. A failed read is fatal: every player view below
    // would be stale.
    if (auto refreshed{(*rt.players).refresh()}; !refreshed) {
        log_server.error("failed to read the player table: {}",
                         refreshed.error().message);
        rt.player_projection_failed = true;
        rt.state->stop->store(true, std::memory_order_release);
        return 1;
    }
    return 0;
}

[[nodiscard]] auto
run_tick_systems([[maybe_unused]] runtime_context &rt,
                 [[maybe_unused]] const server_run_options &options,
                 [[maybe_unused]] const server_service_handles &services,
                 [[maybe_unused]] world_port &world,
                 [[maybe_unused]] const refrain::core::tick_info &tick,
                 [[maybe_unused]] std::int64_t tick_start_ns) -> status {
    rt.maintenance.collect_completed();
    (*rt.console).tick(tick, rt.ticks_run, *rt.state->stop);
    rt.maintenance.pre_tick(rt.ticks_run);
    if (rt.listener) {
        rt.listener->tick();
        if (auto dispatched{dispatch_server_tick_hook(
                (*rt.composed).root(), server_wiring_events::broadcast_tick)};
            !dispatched) {
            return dispatched;
        }
    }
    // Break progress advances after this tick's play packets were applied
    // and before the block updates are broadcast, so a break that finishes
    // here announces its air block in the same tick.
    if (rt.mining) {
        rt.mining->tick();
    }
    montage::dispatch_payload chunk_payload{
        .number = static_cast<std::int64_t>(tick_start_ns),
    };
    if (auto dispatched{dispatch_server_tick_hook(
            (*rt.composed).root(), server_wiring_events::chunk_tick,
            std::move(chunk_payload))};
        !dispatched) {
        return dispatched;
    }
    (*rt.inventory).tick((*rt.players));
    world.tick();
    return status_ok();
}

void sync_survival_state(
    [[maybe_unused]] runtime_context &rt,
    [[maybe_unused]] const server_run_options &options,
    [[maybe_unused]] const server_service_handles &services,
    [[maybe_unused]] world_port &world) {
    // Survival packets follow the simulation tick: death, health, hunger
    // and experience are simulation state and the client only sees them
    // through these updates.
    auto count{world.player_count()};
    if (!count) {
        log_server.debug("failed to read the player projection for survival "
                         "updates: {}",
                         count.error().message);
        return;
    }
    std::vector<player_projection> players{};
    players.reserve(*count);
    for (std::uint32_t index{0}; index < *count; ++index) {
        auto projected{world.player_at(index)};
        if (!projected) {
            log_server.debug("failed to read player record {} for survival "
                             "updates: {}",
                             index, projected.error().message);
            return;
        }
        players.push_back(std::move(*projected));
    }
    for (const auto &record : players) {
        if (record.connection == refrain::sim::synthetic_connection) {
            continue;
        }
        auto &sent{rt.survival_sent[record.connection]};
        if (record.dead) {
            if (sent.death_sent) {
                continue;
            }
            sent.death_sent = true;
            // Kill experience goes to the player that dealt the final hit,
            // capped like the vanilla player reward.
            if (record.last_attacker != 0 &&
                record.last_attacker != record.connection) {
                const player_projection *killer{nullptr};
                for (const auto &other : players) {
                    if (other.connection == record.last_attacker) {
                        killer = &other;
                        break;
                    }
                }
                if (killer != nullptr && !killer->dead) {
                    if (auto granted{world.add_player_experience(
                            record.last_attacker,
                            std::min(sent.level * 7, 100))};
                        !granted) {
                        log_server.debug(
                            "failed to grant kill experience to connection {}: "
                            "{}",
                            record.last_attacker, granted.error().message);
                    }
                }
            }
            const auto message{death_message(players, record)};
            if (rt.active_listener != nullptr) {
                // A validated player name always fits a component argument, so
                // a failure here means the projection carried something the
                // login path never accepts; report the death without a name
                // rather than dropping the notice.
                const auto notice{message
                                      ? *message
                                      : net::static_message(
                                            net::messages::death_unattributed)};
                // The same message goes to the death screen of the victim and
                // to every other player's chat, so one build serves both and a
                // recipient sees it in its own language.
                rt.active_listener->send_player_combat_kill(
                    record.connection,
                    static_cast<std::int32_t>(record.entity_id), notice);
                rt.active_listener->broadcast_system_chat(notice);
                for (const auto &other : players) {
                    if (other.connection !=
                            refrain::sim::synthetic_connection &&
                        other.connection != record.connection) {
                        rt.active_listener->send_entity_event(
                            other.connection,
                            static_cast<std::int32_t>(record.entity_id),
                            3); // death animation
                    }
                }
            }
            continue;
        }
        const auto respawned{sent.death_sent};
        sent.death_sent = false;
        if (respawned || record.health != sent.health ||
            record.food_level != sent.food ||
            record.saturation != sent.saturation) {
            if (rt.active_listener != nullptr) {
                rt.active_listener->send_player_health(
                    record.connection, record.health, record.food_level,
                    record.saturation);
            }
            sent.health = record.health;
            sent.food = record.food_level;
            sent.saturation = record.saturation;
        }
        if (respawned || record.experience_level != sent.level ||
            record.total_experience != sent.total ||
            record.experience_progress != sent.progress) {
            if (rt.active_listener != nullptr) {
                rt.active_listener->send_player_experience(
                    record.connection, record.experience_progress,
                    record.experience_level, record.total_experience);
            }
            sent.progress = record.experience_progress;
            sent.level = record.experience_level;
            sent.total = record.total_experience;
        }
    }
}

[[nodiscard]] auto
finish_tick([[maybe_unused]] runtime_context &rt,
            [[maybe_unused]] const server_run_options &options,
            [[maybe_unused]] const server_service_handles &services,
            [[maybe_unused]] world_port &world,
            [[maybe_unused]] const refrain::core::tick_info &tick,
            [[maybe_unused]] std::int64_t tick_start_ns) -> bool {
    const auto stop_on_hook_failure = [&rt](const status &dispatched) -> bool {
        log_server.error("{}", dispatched.error().message);
        rt.tick_hook_failed = true;
        rt.state->stop->store(true, std::memory_order_release);
        return true;
    };
    if (auto published{dispatch_server_tick_hook(
            (*rt.composed).root(), server_wiring_events::world_publish)};
        !published) {
        return stop_on_hook_failure(published);
    }
    // The reference re-synchronises the world clock once per second; the
    // client interpolates the clock in between from the game time it
    // receives with every sync.
    montage::dispatch_payload time_payload{
        .number = rt.ticks_run,
    };
    if (auto dispatched{dispatch_server_tick_hook(
            (*rt.composed).root(), server_wiring_events::world_time,
            std::move(time_payload))};
        !dispatched) {
        return stop_on_hook_failure(dispatched);
    }
    ++rt.ticks_run;
    rt.maintenance.post_tick(rt.ticks_run);
    const auto work_ns{
        static_cast<std::uint64_t>(refrain::core::now_ns() - tick_start_ns)};
    rt.metrics.record(work_ns);
    rt.chunks.observe_tick(work_ns);
    if (options.on_tick) {
        options.on_tick(static_cast<std::uint64_t>(rt.ticks_run));
    }
    // A permission policy change invalidates every cached command tree:
    // rebuild and resend them so a new grant or revoke takes effect in
    // play without a reconnect.
    if (rt.command_environment->permission_revision) {
        const auto policy_revision{
            rt.command_environment->permission_revision()};
        if (policy_revision != rt.published_permission_revision) {
            rt.published_permission_revision = policy_revision;
            if (rt.listener) {
                const auto player_count{
                    rt.listener->active_connections().size()};
                rt.listener->resend_commands();
                log_permissions.info(
                    "permission policy revision changed to {}, resent the "
                    "command tree to {} players",
                    policy_revision, player_count);
            }
        }
    }
    if (options.hash_every > 0 &&
        (rt.ticks_run % static_cast<std::int64_t>(options.hash_every)) == 0) {
        log_sim.info("tick {} state hash is {}", rt.ticks_run,
                     refrain::data::to_hex(world.state_hash()));
    }
    if (options.ticks > 0 && rt.ticks_run >= options.ticks) {
        rt.state->stop->store(true, std::memory_order_release);
        return true;
    }
    return false;
}

void stop_listener_and_composition(runtime_context &rt) {
    if (rt.listener) {
        rt.listener->stop();
        rt.listener.reset();
    }
    rt.active_listener = nullptr;
    rt.composed.reset();
}

auto shutdown_runtime([[maybe_unused]] runtime_context &rt,
                      [[maybe_unused]] const server_run_options &options,
                      [[maybe_unused]] const server_service_handles &services,
                      [[maybe_unused]] world_port &world) -> int {
    rt.state->stop->store(true, std::memory_order_release);
    if (rt.watchdog.joinable()) {
        rt.watchdog.join();
    }
    // Clear the animations of the breaks that were still in flight while the
    // connections can still receive them, then stop accepting connections
    // before the world teardown so no handler can observe a half-destroyed
    // store.
    if (rt.mining) {
        rt.mining->clear();
    }
    // Stop the listener first so its lifecycle drain can dispatch through the
    // still-active composition, then unwind every built-in submod in reverse
    // activation order before the world and maintenance services are torn
    // down.
    stop_listener_and_composition(rt);
    // Shutdown order: the world writer first, then the content queue worker
    // (so no unlink overlaps store teardown), and only then the final flush.
    rt.maintenance.stop();
    log_sim.info("final state hash at tick {} is {}", world.ticks(),
                 refrain::data::to_hex(world.state_hash()));
    // Residency at the end of the run: the resident set follows the viewports,
    // not the distance the players have walked, and the unload count is what
    // the policy actually released.
    const auto residency{rt.chunks.residency()};
    log_world.info(
        "stopped world: {} resident chunks, peak {}, {} unloaded, resident "
        "memory {}MiB",
        residency.resident_chunks, residency.peak_resident_chunks,
        residency.unloaded_chunks,
        chunk_service::process_resident_bytes() / (1024ULL * 1024ULL));
    auto committed{world.flush()};
    if (!committed) {
        log_server.error("failed to commit the world: {}",
                         committed.error().message);
        return 1;
    }
    if (options.config != nullptr) {
        bool dirty{false};
        for (const auto &name : options.config->names()) {
            dirty = dirty || options.config->dirty(name);
        }
        if (dirty) {
            if (auto saved{options.config->save_all()}; !saved) {
                log_config.error(
                    "failed to save the configuration at shutdown: {}",
                    saved.error().message);
            } else {
                log_config.info("saved all dirty namespaces");
            }
        }
    }
    log_server.info("ran {} ticks", rt.ticks_run);
    return rt.player_projection_failed || rt.provider_validation_failed ||
                   rt.tick_hook_failed
               ? 1
               : 0;
}

auto run_server(const server_run_options &options,
                const server_service_handles &services, world_port &world)
    -> int {
    log_server.debug("using the {} world port",
                     supports_direct_world_port(services) ? "direct"
                                                          : "contract");
    runtime_context rt{};

    if (auto code{resolve_startup_configuration(rt, options, services, world)};
        code != 0) {
        return code;
    }
    if (auto code{open_world_and_tables(rt, options, services, world)};
        code != 0) {
        return code;
    }
    if (auto code{bootstrap_spawn_and_chunks(rt, options, services, world)};
        code != 0) {
        return code;
    }
    if (auto code{
            configure_sim_and_console_player(rt, options, services, world)};
        code != 0) {
        return code;
    }
    seed_spawn_tickets(rt, options, services, world);
    if (auto code{load_registries(rt, options, services, world)}; code != 0) {
        return code;
    }
    initialize_mod_lifecycle(rt, options, services, world);
    initialize_content_reload(rt, options, services, world);
    initialize_mod_management(rt, options, services, world);
    if (auto code{build_command_environment(rt, options, services, world)};
        code != 0) {
        return code;
    }
    if (auto code{create_session_services(rt, options, services, world)};
        code != 0) {
        return code;
    }
    configure_mining_service(rt, options, services, world);
    configure_network_base(rt, options, services, world);
    configure_resource_pack_delivery(rt, options, services, world);
    install_join_leave_callbacks(rt, options, services, world);
    install_movement_callbacks(rt, options, services, world);
    install_teleport_confirm_callback(rt, options, services, world);
    install_view_and_combat_callbacks(rt, options, services, world);
    install_block_callbacks(rt, options, services, world);
    configure_chunk_streaming_wiring(rt, options, services, world);
    if (auto composed{create_server_composition(rt, options)}; !composed) {
        return report_error(composed.error());
    }
    start_listener(rt, options, services, world);
    if (auto mounted{
            mount_builtin_chunk_streaming_submod(*rt.composed, rt.wiring)};
        !mounted) {
        stop_listener_and_composition(rt);
        return report_error(mounted.error());
    }
    if (auto activated{rt.composed->activate()}; !activated) {
        stop_listener_and_composition(rt);
        return report_error(activated.error());
    }
    if (auto published{
            define_world_state_publisher(rt, options, services, world)};
        !published) {
        stop_listener_and_composition(rt);
        return report_error(published.error());
    }
    if (auto code{
            initialize_inventory_and_maintenance(rt, options, services, world)};
        code != 0) {
        stop_listener_and_composition(rt);
        return code;
    }
    if (auto code{start_console(rt, options, services, world)}; code != 0) {
        stop_listener_and_composition(rt);
        return code;
    }
    start_watchdog(rt, options, services, world);
    start_tick_clock(rt, options, services, world);

    while (!rt.state->stop->load(std::memory_order_acquire)) {
        auto tick{rt.clock.wait_next()};
        if (!tick) {
            log_server.error("{}", tick.error().message);
            break;
        }
        const auto tick_start_ns{refrain::core::now_ns()};
        rt.state->heartbeat_ns.store(refrain::core::now_ns(),
                                     std::memory_order_relaxed);
        if (auto code{commit_tick_boundary(rt, options, services, world)};
            code != 0) {
            break;
        }
        if (auto dispatched{run_tick_systems(rt, options, services, world,
                                             *tick, tick_start_ns)};
            !dispatched) {
            rt.tick_hook_failed = true;
            log_server.error("{}", dispatched.error().message);
            break;
        }
        sync_survival_state(rt, options, services, world);
        if (finish_tick(rt, options, services, world, *tick, tick_start_ns)) {
            break;
        }
        if ((rt.ticks_run % 20) == 0) {
            log_server.debug(
                "tick {} took {}ms and missed {} ticks", tick->index,
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    tick->actual)
                    .count(),
                tick->missed);
        }
    }

    return shutdown_runtime(rt, options, services, world);
}

} // namespace refrain::server
