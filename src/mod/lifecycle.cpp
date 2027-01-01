// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/mod/lifecycle.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

#include <fmt/format.h>

#include <refrain/contracts/services/data_packs.hpp>
#include <refrain/contracts/services/mod_loader.hpp>
#include <refrain/contracts/services/net_protocol.hpp>
#include <refrain/contracts/services/net_session.hpp>
#include <refrain/contracts/services/net_translator.hpp>
#include <refrain/contracts/services/permissions.hpp>
#include <refrain/contracts/services/runtime.hpp>
#include <refrain/contracts/services/script_host.hpp>
#include <refrain/contracts/services/session_lifecycle.hpp>
#include <refrain/contracts/services/session_status.hpp>
#include <refrain/contracts/services/session_tab.hpp>
#include <refrain/contracts/services/sim.hpp>
#include <refrain/contracts/services/storage.hpp>
#include <refrain/contracts/services/transport.hpp>
#include <refrain/contracts/services/world.hpp>
#include <refrain/contracts/services/world_migration.hpp>
#include <refrain/contracts/services/worldgen.hpp>
#include <refrain/core/text.hpp>
#include <refrain/metadata.hpp>
#include <refrain/mod/gamepack.hpp>

namespace refrain::mod {

namespace {

/// Capability token declared by contract RIDL files for services whose live
/// state has no hand-over contract during a running tick.
constexpr std::string_view restart_required_capability{"restart-required"};

/// Deterministic, sorted by canonical service id. The capability string comes
/// directly from the generated contract header so contract declarations and
/// runtime lifecycle checks cannot drift apart.
constexpr std::array<service_lifecycle_metadata, 17> service_catalog{{
    {services::data_packs::service_id,
     services::data_packs::capabilities,
     "data",
     {}},
    {services::mod_loader::service_id,
     services::mod_loader::capabilities,
     "mod_loader",
     {}},
    {services::net_protocol::service_id, services::net_protocol::capabilities,
     "protocol",
     "open connections hold protocol framing and packet codec state with no "
     "hand-over contract"},
    {services::net_session::service_id, services::net_session::capabilities,
     "net_session",
     "the running provider holds live connection authentication, transport "
     "binding, current profile and per-connection menu state"},
    {services::net_translator::service_id,
     services::net_translator::capabilities,
     "net_translator",
     {}},
    {services::permissions::service_id,
     services::permissions::capabilities,
     "permissions",
     {}},
    {services::runtime::service_id, services::runtime::capabilities, "runtime",
     "the runtime provider owns the tick loop, console and maintenance "
     "workers"},
    {services::script_host::service_id,
     services::script_host::capabilities,
     "script_host",
     {}},
    {services::session_lifecycle::service_id,
     services::session_lifecycle::capabilities,
     "session_lifecycle",
     {}},
    {services::session_status::service_id,
     services::session_status::capabilities,
     "session_status",
     {}},
    {services::session_tab::service_id,
     services::session_tab::capabilities,
     "session_tab",
     {}},
    {services::sim::service_id, services::sim::capabilities, "sim",
     "the tick loop holds live simulation state and the replay cursor"},
    {services::storage::service_id, services::storage::capabilities, "storage",
     "open region files and the write-ahead queue hold uncommitted world "
     "edits"},
    {services::transport::service_id, services::transport::capabilities,
     "transport",
     "the running provider holds live listeners, connection queues and "
     "transport stop state"},
    {services::world::service_id, services::world::capabilities, "world",
     "the tick loop holds live chunk, entity and block-entity objects"},
    {services::world_migration::service_id,
     services::world_migration::capabilities,
     "world_migration",
     {}},
    {services::worldgen::service_id,
     services::worldgen::capabilities,
     "worldgen",
     {}},
}};

static_assert(std::is_sorted(service_catalog.begin(), service_catalog.end(),
                             [](const auto &left, const auto &right) {
                                 return left.service_id < right.service_id;
                             }));

[[nodiscard]] constexpr auto has_capability(std::string_view capabilities,
                                            std::string_view token) noexcept
    -> bool {
    bool found{false};
    core::for_each_csv_token(capabilities, [&](std::string_view candidate) {
        found = found || candidate == token;
    });
    return found;
}

/// Generated contract metadata must list exactly the service contracts covered
/// by the lifecycle catalog; sealed host contracts have no provider lifecycle.
[[nodiscard]] consteval auto catalog_covers_generated_contracts() -> bool {
    for (const auto &contract : metadata::contracts) {
        if (contract.id.starts_with("refrain:host.")) {
            continue;
        }
        if (!std::any_of(service_catalog.begin(), service_catalog.end(),
                         [&](const auto &entry) {
                             return entry.service_id == contract.id;
                         })) {
            return false;
        }
    }
    return std::all_of(
        service_catalog.begin(), service_catalog.end(), [](const auto &entry) {
            return std::any_of(metadata::contracts.begin(),
                               metadata::contracts.end(),
                               [&](const auto &contract) {
                                   return contract.id == entry.service_id;
                               });
        });
}

static_assert(catalog_covers_generated_contracts());

static_assert(std::all_of(service_catalog.begin(), service_catalog.end(),
                          [](const auto &entry) {
                              return has_capability(
                                         entry.capabilities,
                                         restart_required_capability) ==
                                     !entry.restart_blocker.empty();
                          }));

[[nodiscard]] auto find_catalog_entry(std::string_view service) noexcept
    -> const service_lifecycle_metadata * {
    if (service.empty()) {
        return nullptr;
    }
    for (const auto &entry : service_catalog) {
        if (matches_slot(entry.service_id, service)) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace

auto service_lifecycle_catalog() noexcept
    -> std::span<const service_lifecycle_metadata> {
    return service_catalog;
}

auto to_string(mod_lifecycle_state state) noexcept -> std::string_view {
    switch (state) {
    case mod_lifecycle_state::staged:
        return "staged";
    case mod_lifecycle_state::active:
        return "active";
    case mod_lifecycle_state::quiescing:
        return "quiescing";
    case mod_lifecycle_state::retired:
        return "retired";
    case mod_lifecycle_state::removed:
        return "removed";
    }
    return "unknown";
}

auto to_string(unload_reason reason) noexcept -> std::string_view {
    switch (reason) {
    case unload_reason::shutdown:
        return "shutdown";
    case unload_reason::reload:
        return "reload";
    case unload_reason::uninstall:
        return "uninstall";
    }
    return "unknown";
}

auto is_restart_required_service(std::string_view service) noexcept -> bool {
    const auto *entry{find_catalog_entry(service)};
    return entry != nullptr &&
           has_capability(entry->capabilities, restart_required_capability);
}

auto restart_required_reason(std::string_view service) -> std::string {
    const auto *entry{find_catalog_entry(service)};
    if (entry != nullptr &&
        has_capability(entry->capabilities, restart_required_capability) &&
        !entry->restart_blocker.empty()) {
        return fmt::format(
            "service '{}' is restart-required: {}; the provider cannot be "
            "replaced while the server runs",
            service, entry->restart_blocker);
    }
    return fmt::format(
        "service '{}' is restart-required: it holds live state with no "
        "hand-over contract, so the provider cannot be replaced while the "
        "server runs",
        service);
}

} // namespace refrain::mod
