// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// `refrain:runtime` provider for the internal `refrain.server.vanilla` mod.
//
// This adapter converts the generated `runtime_config` ABI struct into
// `server::server_run_options`, collects the active `refrain:world`,
// `refrain:sim` and `refrain:storage` providers, and runs the tick loop
// through the selected world port.
//
// The port selection rule lives in `server/world_port.hpp`: a first-party
// provider set keeps the runtime on the in-process world, while any other
// composition is reached through the contract ABI. The contract path carries
// the boot projection, chunk payloads and revisions, block registry, tickets
// and residency, deferred snapshot capture, maintenance, store configuration,
// player state, inventory, movement validation, gameplay and spawn
// persistence, item rules, block-light rules and clock persistence. Optional
// calls that a provider does not implement are reported by operation name or
// fail closed when the runtime requires them; a replacement provider is never
// silently ignored on those paths.

#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/services/net_protocol.hpp>
#include <refrain/contracts/services/net_session.hpp>
#include <refrain/contracts/services/runtime_abi.h>
#include <refrain/contracts/services/session_lifecycle.hpp>
#include <refrain/contracts/services/session_status.hpp>
#include <refrain/contracts/services/session_tab.hpp>
#include <refrain/contracts/services/transport.hpp>
#include <refrain/contracts/services/world_migration_abi.h>
#include <refrain/core/config.hpp>
#include <refrain/core/log.hpp>
#include <refrain/host/abi_bridge.hpp>
#include <refrain/mod/handoff/game_data.hpp>
#include <refrain/mod/handoff/provider_protocol.hpp>
#include <refrain/mod/handoff/provider_transport.hpp>
#include <refrain/mod/handoff/server_runtime.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/mod/provider_cache.hpp>
#include <refrain/mod/static_mod.hpp>
#include <refrain/permissions/admin.hpp>
#include <refrain/protocol/current.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace {

constexpr refrain::log::logger log_net_transport{"net-transport"};
constexpr refrain::log::logger log_protocol{"protocol"};
constexpr refrain::log::logger log_runtime{"runtime"};

} // namespace

namespace {

namespace abi = refrain::host::abi;

/// ABI config -> app options. Both structs carry the same fields by design;
/// keep this the only translation point so a new CLI option cannot
/// silently diverge between the contract and the runtime.
[[nodiscard]] auto
make_options(const refrain_services_runtime_runtime_config &config,
             const refrain::core::config::view &network,
             const refrain::core::config::view &world,
             const refrain::core::config::view &storage,
             const refrain::core::config::view &runtime,
             refrain::core::config::store *config_store)
    -> refrain::server::server_run_options {
    refrain::server::server_run_options options{};
    options.world_path = abi::to_string(config.world_path);
    options.network = network;
    options.world = world;
    options.storage = storage;
    options.runtime = runtime;
    options.config = config_store;
    options.ticks = config.ticks;
    options.command_file = abi::to_string(config.command_file);
    options.script_file = abi::to_string(config.script_file);
    options.hash_every = config.hash_every;
    options.world_zstd_level = config.world_zstd_level;
    options.zstd_near_level = config.zstd_near_level;
    options.zstd_mid_level = config.zstd_mid_level;
    options.zstd_far_level = config.zstd_far_level;
    options.zstd_near_radius = config.zstd_near_radius;
    options.zstd_mid_radius = config.zstd_mid_radius;
    options.watchdog_timeout_ms = config.watchdog_timeout_ms;
    options.autosave_interval_ticks = config.autosave_interval_ticks;
    options.compact_interval_ticks = config.compact_interval_ticks;
    options.compact_min_bytes = config.compact_min_bytes;
    options.compact_garbage_percent = config.compact_garbage_percent;
    options.store_compact_interval_ticks = config.store_compact_interval_ticks;
    options.content_store = abi::to_string(config.content_store);
    options.content_gc_apply = config.content_gc_apply;
    options.content_gc_keep_days = config.content_gc_keep_days;
    options.content_gc_budget_ms = config.content_gc_budget_ms;
    options.content_gc_interval_ticks = config.content_gc_interval_ticks;
    return options;
}

/// Active provider of one contract plus its committed generation, or null
/// handles and generation zero when it is inactive.
template <typename Vtable>
void collect_service(const refrain::mod::host &host, std::string_view service,
                     const Vtable *&vtable, void *&self,
                     std::string &provider_id, std::uint64_t &generation) {
    const auto info{host.services().query(service)};
    if (!info || info->provider.instance == nullptr) {
        return;
    }
    const auto *api{static_cast<const refrain::mod::provider_api *>(
        info->provider.instance)};
    if (api->vtable == nullptr) {
        return;
    }
    vtable = static_cast<const Vtable *>(api->vtable);
    self = api->self;
    provider_id = info->provider.id;
    generation = info->generation;
}

[[nodiscard]] auto collect_services(const refrain::mod::host &host)
    -> refrain::server::server_service_handles {
    refrain::server::server_service_handles services{};
    collect_service(host, "refrain:world", services.world, services.world_self,
                    services.world_provider, services.world_generation);
    collect_service(host, "refrain:sim", services.sim, services.sim_self,
                    services.sim_provider, services.sim_generation);
    collect_service(host, "refrain:storage", services.storage,
                    services.storage_self, services.storage_provider,
                    services.storage_generation);
    collect_service(host, "refrain:world.migration", services.migration,
                    services.migration_self, services.migration_provider,
                    services.migration_generation);
    collect_service(host, "refrain:permissions", services.permissions,
                    services.permissions_self, services.permissions_provider,
                    services.permissions_generation);
    // The base resolver publishes its management surface for this process; the
    // runtime hands it to the command layer so `/permissions` can change and
    // persist the policy. A wrapper-only composition leaves it null.
    services.permissions_admin = refrain::permissions::active_admin();
    return services;
}

/// Generation-stamped caches for every active instance of one leaf service.
/// The hooks below read a snapshot per call; the tick boundary refreshes the
/// caches, so a reloaded generation is picked up without a per-call registry
/// lookup.
[[nodiscard]] auto collect_instance_caches(const refrain::mod::host &host,
                                           std::string_view service)
    -> std::vector<std::shared_ptr<refrain::mod::provider_cache>> {
    std::vector<std::shared_ptr<refrain::mod::provider_cache>> caches{};
    for (const auto &instance : host.services().active_instances(service)) {
        caches.push_back(std::make_shared<refrain::mod::provider_cache>(
            host.services(), std::string{service}, instance));
    }
    return caches;
}

struct runtime_provider {
    refrain::core::config::view network{};
    refrain::core::config::view world{};
    refrain::core::config::view storage{};
    refrain::core::config::view runtime{};
    refrain::core::config::store *config_store{nullptr};
    refrain::mod::host *host{nullptr};

    static auto run(void *self,
                    const refrain_services_runtime_runtime_config *config,
                    std::int32_t *out_value) -> refrain_status {
        if (self == nullptr || config == nullptr || out_value == nullptr ||
            config->struct_size !=
                REFRAIN_SERVICES_RUNTIME_RUNTIME_CONFIG_SIZE) {
            return REFRAIN_SERVICES_RUNTIME_RUNTIME_ERROR_INVALID_CONFIG;
        }
        auto *provider{static_cast<runtime_provider *>(self)};
        auto options{make_options(*config, provider->network, provider->world,
                                  provider->storage, provider->runtime,
                                  provider->config_store)};
        // The mod management surface reads its policy and hot gates from the
        // host configuration directory and snapshots the loaded composition
        // from the live host. The host stays host-owned; the runtime reads the
        // composition and stages a hot change through it, so it must outlive
        // the tick loop.
        options.config_dir = abi::to_string(config->config_dir);
        options.mod_host = provider->host;
        // The runtime contract is frozen and carries no game-data fields. The
        // composition root resolved the data directory before creating the
        // world and published the paths for this in-process provider; without
        // a published value the runtime keeps its checkout defaults.
        if (const auto &game_data{refrain::server::published_game_data_paths()};
            game_data.has_value()) {
            options.data_dir = game_data->root;
            options.datapack_root = game_data->datapack_root;
            options.templates_root = game_data->templates_root;
            options.tables_path = game_data->tables_path;
            options.protocol_registry_path = game_data->protocol_registry_path;
            options.game_version = game_data->game_version;
        }
        if (provider->host != nullptr) {
            // The default instance name is derived from the same facade
            // constant the protocol provider registers under, so the runtime
            // cannot look for an instance no build of this protocol registers.
            const auto protocol_instance{provider->network.get_string(
                "protocol_instance",
                fmt::format("java_{}", refrain::protocol::protocol_number))};
            const auto transport_instance{
                provider->network.get_string("transport_instance", "asio_tcp")};
            std::vector<std::shared_ptr<refrain::mod::provider_cache>>
                refreshable{};
            std::function<void(std::uint64_t)> tick_lifecycle{};
            auto status_hooks{collect_instance_caches(
                *provider->host, "refrain:session.status")};
            refreshable.insert(refreshable.end(), status_hooks.begin(),
                               status_hooks.end());
            if (!status_hooks.empty()) {
                const auto network_view{provider->network};
                options.status = [hooks = std::move(status_hooks),
                                  network_view](
                                     const refrain::net::status_request_context
                                         &context) {
                    for (const auto &hook : hooks) {
                        const auto table{hook->current()};
                        if (table == nullptr) {
                            continue;
                        }
                        const refrain::services::session_status::provider
                            status_service{
                                *static_cast<
                                    const refrain_services_session_status_vtable
                                        *>(table->vtable),
                                table->self};
                        auto request{refrain::services::session_status::
                                         make_status_request()};
                        request.protocol =
                            static_cast<std::uint32_t>(context.protocol);
                        request.host =
                            refrain::contracts::to_borrowed(context.host);
                        request.port = context.port;
                        request.online_players =
                            static_cast<std::uint32_t>(context.online_players);
                        auto view{refrain::services::session_status::
                                      make_status_view()};
                        if (status_service.status(request, view)) {
                            refrain::net::status_info info{};
                            info.description =
                                std::string{refrain::contracts::as_string_view(
                                    view.description)};
                            info.online_players =
                                static_cast<std::int32_t>(view.online_players);
                            info.max_players =
                                static_cast<std::int32_t>(view.max_players);
                            return info;
                        }
                    }
                    refrain::net::status_info info{};
                    info.description = network_view.get_string(
                        "status.motd", "A Refrain Server");
                    info.online_players = context.online_players;
                    info.max_players = static_cast<std::int32_t>(
                        network_view.get_int64("status.max_players", 20));
                    return info;
                };
            }
            auto tab_hooks{collect_instance_caches(*provider->host,
                                                   "refrain:session.tab")};
            refreshable.insert(refreshable.end(), tab_hooks.begin(),
                               tab_hooks.end());
            if (!tab_hooks.empty()) {
                options
                    .tab = [hooks = std::move(tab_hooks)](
                               const refrain::net::player_identity &identity) {
                    for (const auto &hook : hooks) {
                        const auto table{hook->current()};
                        if (table == nullptr) {
                            continue;
                        }
                        const refrain::services::session_tab::provider
                            tab_service{
                                *static_cast<
                                    const refrain_services_session_tab_vtable
                                        *>(table->vtable),
                                table->self};
                        auto request{
                            refrain::services::session_tab::make_tab_request()};
                        request.connection = identity.connection;
                        request.player_name =
                            refrain::contracts::to_borrowed(identity.name);
                        auto view{
                            refrain::services::session_tab::make_tab_view()};
                        if (tab_service.tab(request, view)) {
                            return refrain::net::tab_view{
                                .header =
                                    std::string{
                                        refrain::contracts::as_string_view(
                                            view.header)},
                                .footer =
                                    std::string{
                                        refrain::contracts::as_string_view(
                                            view.footer)},
                            };
                        }
                    }
                    return refrain::net::tab_view{};
                };
            }
            auto lifecycle_hooks{collect_instance_caches(
                *provider->host, "refrain:session.lifecycle")};
            refreshable.insert(refreshable.end(), lifecycle_hooks.begin(),
                               lifecycle_hooks.end());
            const bool has_lifecycle_hooks{!lifecycle_hooks.empty()};
            const auto dispatch_lifecycle{[hooks = lifecycle_hooks](
                                              const refrain::net::
                                                  player_identity &identity,
                                              bool joining) {
                for (const auto &hook : hooks) {
                    const auto table{hook->current()};
                    if (table == nullptr) {
                        continue;
                    }
                    const refrain::services::session_lifecycle::provider
                        lifecycle{
                            *static_cast<
                                const refrain_services_session_lifecycle_vtable
                                    *>(table->vtable),
                            table->self};
                    auto request{refrain::services::session_lifecycle::
                                     make_player_info()};
                    request.connection = identity.connection;
                    request.name =
                        refrain::contracts::to_borrowed(identity.name);
                    request.world =
                        refrain::contracts::to_borrowed(identity.world);
                    if (joining) {
                        lifecycle.player_join(request);
                    } else {
                        lifecycle.player_leave(request);
                    }
                }
            }};
            if (has_lifecycle_hooks) {
                options.player_join =
                    [dispatch_lifecycle](
                        const refrain::net::player_identity &identity) {
                        dispatch_lifecycle(identity, true);
                    };
                options.player_leave =
                    [dispatch_lifecycle](
                        const refrain::net::player_identity &identity) {
                        dispatch_lifecycle(identity, false);
                    };
            }
            if (has_lifecycle_hooks) {
                tick_lifecycle = [hooks = std::move(lifecycle_hooks)](
                                     std::uint64_t tick) {
                    for (const auto &hook : hooks) {
                        const auto table{hook->current()};
                        if (table == nullptr) {
                            continue;
                        }
                        const refrain::services::session_lifecycle::provider
                            lifecycle{
                                *static_cast<
                                    const refrain_services_session_lifecycle_vtable
                                        *>(table->vtable),
                                table->self};
                        lifecycle.tick(tick);
                    }
                };
            }
            const auto protocol{provider->host->services().active_provider(
                "refrain:net.protocol", protocol_instance)};
            if (!protocol || protocol->instance == nullptr) {
                return REFRAIN_SERVICES_RUNTIME_RUNTIME_ERROR_INVALID_CONFIG;
            }
            const auto *protocol_api{
                static_cast<const refrain::mod::provider_api *>(
                    protocol->instance)};
            if (protocol_api->vtable == nullptr) {
                return REFRAIN_SERVICES_RUNTIME_RUNTIME_ERROR_INVALID_CONFIG;
            }
            const refrain::services::net_protocol::provider protocol_service{
                *static_cast<const refrain_services_net_protocol_vtable *>(
                    protocol_api->vtable),
                protocol_api->self};
            auto descriptor{
                refrain::services::net_protocol::make_protocol_descriptor()};
            protocol_service.descriptor(descriptor);
            auto tab_codec{
                protocol_service
                    .extension<refrain::services::net_protocol::tab_codec>()};
            if (tab_codec) {
                options.encode_tab = [codec =
                                          *tab_codec](std::string_view header,
                                                      std::string_view footer)
                    -> refrain::result<std::vector<std::byte>> {
                    auto packet{
                        refrain::services::net_protocol::make_encoded_packet()};
                    auto encoded{codec.encode_tab(header, footer, packet)};
                    if (!encoded) {
                        return std::unexpected{refrain::make_error(
                            refrain::error_code::parse_error,
                            "protocol tab encoder failed")};
                    }
                    const auto bytes{refrain::contracts::as_bytes(packet.data)};
                    return std::vector<std::byte>{
                        reinterpret_cast<const std::byte *>(bytes.data()),
                        reinterpret_cast<const std::byte *>(bytes.data()) +
                            bytes.size()};
                };
            }
            // The shell serves the protocol named by the facade constant; the
            // provider decides acceptance through its contract predicate, so
            // no version literal appears in this control flow. A provider
            // whose declared window excludes the served version fails closed
            // here rather than after clients connect.
            if (!protocol_service.accepts_version(
                    refrain::protocol::protocol_number) ||
                descriptor.transport_protocol !=
                    static_cast<std::uint32_t>(refrain::services::transport::
                                                   transport_protocol::tcp) ||
                descriptor.requires_stream == 0) {
                return REFRAIN_SERVICES_RUNTIME_RUNTIME_ERROR_INVALID_CONFIG;
            }
            log_protocol.info(
                "serving {} protocol {} with accepted versions {}",
                refrain::contracts::as_string_view(descriptor.family),
                descriptor.canonical_version,
                refrain::contracts::as_string_view(
                    descriptor.accepted_versions));
            options.protocol = std::shared_ptr<refrain::net::protocol_codec>{
                refrain::server::make_provider_protocol(
                    std::make_unique<refrain::services::net_protocol::provider>(
                        *static_cast<const refrain_services_net_protocol_vtable
                                         *>(protocol_api->vtable),
                        protocol_api->self))};
            auto session_cache{std::make_shared<refrain::mod::provider_cache>(
                provider->host->services(), "refrain:net.session")};
            if (session_cache->current() != nullptr) {
                refreshable.push_back(session_cache);
                options.verify_session =
                    [session_cache](std::string_view name,
                                    std::string_view server_hash)
                    -> refrain::result<refrain::net::session_profile> {
                    const auto table{session_cache->current()};
                    if (table == nullptr) {
                        return std::unexpected{refrain::make_error(
                            refrain::error_code::not_found,
                            "refrain:net.session provider is not active")};
                    }
                    const refrain::services::net_session::provider session{
                        *static_cast<const refrain_services_net_session_vtable
                                         *>(table->vtable),
                        table->self};
                    auto profile{
                        refrain::services::net_session::make_session_profile()};
                    const auto joined{
                        session.joined_profile(name, server_hash, {}, profile)};
                    if (!joined) {
                        auto code{refrain::error_code::io_error};
                        switch (joined.error()) {
                        case refrain::services::net_session::session_error::
                            invalid_argument:
                            code = refrain::error_code::invalid_argument;
                            break;
                        case refrain::services::net_session::session_error::
                            not_joined:
                            code = refrain::error_code::not_found;
                            break;
                        case refrain::services::net_session::session_error::
                            malformed_profile:
                            code = refrain::error_code::parse_error;
                            break;
                        default:
                            break;
                        }
                        return std::unexpected{refrain::make_error(
                            code, "session server rejected the login")};
                    }
                    auto id{refrain::net::uuid::parse(
                        refrain::contracts::as_string_view(profile.id))};
                    if (!id) {
                        return std::unexpected{refrain::make_error(
                            refrain::error_code::parse_error,
                            "session server returned an invalid profile")};
                    }
                    return refrain::net::session_profile{
                        .id = *id,
                        .name = std::string{refrain::contracts::as_string_view(
                            profile.name)},
                    };
                };
            }
            const auto transport{provider->host->services().query(
                "refrain:transport", transport_instance)};
            if (transport) {
                log_net_transport.info("using transport {}",
                                       transport->provider.id);
            }
            auto transport_cache{std::make_shared<refrain::mod::provider_cache>(
                provider->host->services(), "refrain:transport",
                transport_instance)};
            if (const auto table{transport_cache->current()};
                table != nullptr) {
                refreshable.push_back(transport_cache);
                const refrain::services::transport::provider
                    transport_inspector{
                        *static_cast<const refrain_services_transport_vtable *>(
                            table->vtable),
                        table->self};
                auto transport_descriptor{
                    refrain::services::transport::make_transport_descriptor()};
                transport_inspector.descriptor(transport_descriptor);
                if (transport_descriptor.protocol !=
                        descriptor.transport_protocol ||
                    transport_descriptor.reliable == 0 ||
                    transport_descriptor.ordered == 0 ||
                    (descriptor.requires_stream != 0 &&
                     transport_descriptor.message_oriented != 0)) {
                    return REFRAIN_SERVICES_RUNTIME_RUNTIME_ERROR_INVALID_CONFIG;
                }
                options.make_transport =
                    [transport_cache](refrain::net::transport_handler handler,
                                      std::size_t)
                    -> refrain::result<
                        std::unique_ptr<refrain::net::transport>> {
                    const auto current{transport_cache->current()};
                    if (current == nullptr) {
                        return std::unexpected{refrain::make_error(
                            refrain::error_code::not_found,
                            "refrain:transport provider is not active")};
                    }
                    auto transport_service{std::make_unique<
                        refrain::services::transport::provider>(
                        *static_cast<const refrain_services_transport_vtable *>(
                            current->vtable),
                        current->self)};
                    return refrain::server::make_provider_transport(
                        std::move(transport_service), std::move(handler));
                };
            }
            // The tick boundary is the publication point for a committed
            // composition change: refresh every cached leaf table, then run the
            // session lifecycle tick against the snapshot that is current now.
            // The cache list is fixed at boot, so this follows a replacement of
            // an instance the runtime already reaches.
            // TODO: a leaf service instance installed after boot is not in the
            // list. Re-read `active_instances()` at the boundary and add or
            // drop caches so a hot-installed instance takes effect without a
            // restart.
            if (!refreshable.empty() || has_lifecycle_hooks) {
                options.on_tick = [refreshable = std::move(refreshable),
                                   tick_lifecycle](std::uint64_t tick) {
                    for (const auto &cache : refreshable) {
                        static_cast<void>(cache->refresh());
                    }
                    if (tick_lifecycle) {
                        tick_lifecycle(tick);
                    }
                };
            }
        }
        if (options.world_path.empty()) {
            return REFRAIN_SERVICES_RUNTIME_RUNTIME_ERROR_INVALID_CONFIG;
        }
        if (provider->host == nullptr) {
            return REFRAIN_SERVICES_RUNTIME_RUNTIME_ERROR_INVALID_CONFIG;
        }
        const auto services{collect_services(*provider->host)};
        const auto choice{refrain::server::select_world_port(services)};
        auto world{refrain::server::make_world_port(services)};
        if (!world) {
            return REFRAIN_SERVICES_RUNTIME_RUNTIME_ERROR_INTERNAL;
        }
        log_runtime.debug(
            "using the {} world port with world {}, sim {}, storage {} and "
            "permissions {}",
            choice == refrain::server::world_port_choice::direct ? "direct"
                                                                 : "contract",
            services.world_provider, services.sim_provider,
            services.storage_provider,
            services.permissions_provider.empty()
                ? std::string{"none"}
                : services.permissions_provider);
        // `run_server` reports startup/shutdown failures through the log and
        // returns the process exit code; the contract forwards that code
        // unchanged (0 = clean stop), so the host never reinterprets it.
        *out_value = static_cast<std::int32_t>(
            refrain::server::run_server(options, services, *world));
        world->close();
        return REFRAIN_STATUS_OK;
    }
};

auto runtime_vtable() -> const refrain_services_runtime_vtable & {
    static const refrain_services_runtime_vtable table{
        .struct_size = REFRAIN_SERVICES_RUNTIME_VTABLE_SIZE,
        .abi_major = REFRAIN_SERVICES_RUNTIME_ABI_MAJOR,
        .abi_minor = REFRAIN_SERVICES_RUNTIME_ABI_MINOR,
        .abi_patch = REFRAIN_SERVICES_RUNTIME_ABI_PATCH,
        .run = &runtime_provider::run,
    };
    return table;
}

auto make_server_vanilla(refrain::mod::host &host) -> refrain::status {
    static std::unique_ptr<runtime_provider> provider{};
    provider = std::make_unique<runtime_provider>();
    provider->host = &host;
    if (auto *store{host.config()}; store != nullptr) {
        provider->config_store = store;
        if (auto view{store->module("network")}) {
            provider->network = *view;
        }
        if (auto view{store->module("world")}) {
            provider->world = *view;
        }
        if (auto view{store->module("storage")}) {
            provider->storage = *view;
        }
        if (auto view{store->module("runtime")}) {
            provider->runtime = *view;
        }
    }
    const refrain::mod::provider_api api{
        .vtable = &runtime_vtable(),
        .self = provider.get(),
        .abi_major = REFRAIN_SERVICES_RUNTIME_ABI_MAJOR,
    };
    auto status{host.register_provider("refrain:runtime", api, "1.0.0")};
    if (!status) {
        provider.reset();
        return status;
    }
    return refrain::status_ok();
}

} // namespace

REFR_MOD_STATIC("refrain.server.vanilla", "1.0.0", 1, make_server_vanilla);
