// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/services/sim.hpp>
#include <refrain/contracts/services/storage.hpp>
#include <refrain/contracts/services/world.hpp>
#include <refrain/server/world_port.hpp>

/// Service handles that make the runtime select the direct world port.
///
/// The port-selection rule asks each provider contract whether its state is an
/// in-process object, so these tables answer with the three declarations and
/// the provider ids carry no weight. Only the capability slots are filled: the
/// direct port serves the world from the runtime's own `sim::world` and never
/// routes a call through the rest of a provider table, so the declaration
/// answers are the whole subject of the selection.
namespace refrain::test {

namespace detail {

inline refrain_status
declare_in_process_world(void *,
                         refrain_services_world_world_capabilities *out) {
    if (out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OPEN_FAILED;
    }
    refrain::contracts::init_struct(*out);
    out->in_process_world = 1U;
    return REFRAIN_STATUS_OK;
}

inline refrain_status
declare_in_process_aggregate(void *,
                             refrain_services_sim_sim_capabilities *out) {
    if (out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    refrain::contracts::init_struct(*out);
    out->in_process_aggregate = 1U;
    return REFRAIN_STATUS_OK;
}

inline refrain_status
declare_in_process_store(void *,
                         refrain_services_storage_storage_capabilities *out) {
    if (out == nullptr) {
        return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_OPEN_FAILED;
    }
    refrain::contracts::init_struct(*out);
    out->in_process_store = 1U;
    return REFRAIN_STATUS_OK;
}

} // namespace detail

struct direct_handles {
    refrain_services_world_vtable world_table{};
    refrain_services_sim_vtable sim_table{};
    refrain_services_storage_vtable storage_table{};
    refrain::server::server_service_handles handles{};

    direct_handles() {
        world_table.struct_size = REFRAIN_SERVICES_WORLD_VTABLE_SIZE;
        world_table.abi_major = REFRAIN_SERVICES_WORLD_ABI_MAJOR;
        world_table.abi_minor = REFRAIN_SERVICES_WORLD_ABI_MINOR;
        world_table.abi_patch = REFRAIN_SERVICES_WORLD_ABI_PATCH;
        world_table.capabilities = &detail::declare_in_process_world;
        sim_table.struct_size = REFRAIN_SERVICES_SIM_VTABLE_SIZE;
        sim_table.abi_major = REFRAIN_SERVICES_SIM_ABI_MAJOR;
        sim_table.abi_minor = REFRAIN_SERVICES_SIM_ABI_MINOR;
        sim_table.abi_patch = REFRAIN_SERVICES_SIM_ABI_PATCH;
        sim_table.capabilities = &detail::declare_in_process_aggregate;
        storage_table.struct_size = REFRAIN_SERVICES_STORAGE_VTABLE_SIZE;
        storage_table.abi_major = REFRAIN_SERVICES_STORAGE_ABI_MAJOR;
        storage_table.abi_minor = REFRAIN_SERVICES_STORAGE_ABI_MINOR;
        storage_table.abi_patch = REFRAIN_SERVICES_STORAGE_ABI_PATCH;
        storage_table.capabilities = &detail::declare_in_process_store;
        handles.world = &world_table;
        handles.world_self = this;
        handles.sim = &sim_table;
        handles.sim_self = this;
        handles.storage = &storage_table;
        handles.storage_self = this;
        handles.world_provider = "test.declaring.world";
        handles.sim_provider = "test.declaring.sim";
        handles.storage_provider = "test.declaring.storage";
    }
};

} // namespace refrain::test
