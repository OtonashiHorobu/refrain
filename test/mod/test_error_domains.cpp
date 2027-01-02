// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/contracts/host/core.hpp>
#include <refrain/contracts/host/kernel.hpp>
#include <refrain/contracts/host/platform.hpp>
#include <refrain/contracts/services/data_packs.hpp>
#include <refrain/contracts/services/net_session.hpp>
#include <refrain/contracts/services/permissions.hpp>
#include <refrain/contracts/services/sim.hpp>
#include <refrain/contracts/services/storage.hpp>
#include <refrain/contracts/services/world.hpp>
#include <refrain/contracts/services/world_migration.hpp>

#include <boost/ut.hpp>

namespace {
using namespace boost::ut;
using namespace refrain::services;
using refrain::error_code;

const suite provider_domains = [] {
    "mod/error domains project every authentication failure"_test = [] {
        using namespace refrain::net;
        using enum net_session::session_error;
        const auto &domain{net_session::session_error_domain};
        expect(domain.status(auth_code(auth_error::invalid_argument)) ==
               static_cast<std::uint32_t>(invalid_argument));
        expect(domain.status(auth_code(auth_error::unsupported)) ==
               static_cast<std::uint32_t>(unavailable));
        expect(domain.status(auth_code(auth_error::transport_failure)) ==
               static_cast<std::uint32_t>(unavailable));
        expect(domain.status(auth_code(auth_error::tls_failure)) ==
               static_cast<std::uint32_t>(unavailable));
        expect(domain.status(auth_code(auth_error::timeout)) ==
               static_cast<std::uint32_t>(unavailable));
        expect(domain.status(auth_code(auth_error::not_joined)) ==
               static_cast<std::uint32_t>(not_joined));
        expect(domain.status(auth_code(auth_error::remote_error)) ==
               static_cast<std::uint32_t>(unavailable));
        expect(domain.status(auth_code(auth_error::malformed_response)) ==
               static_cast<std::uint32_t>(malformed_profile));
        expect(domain.status(refrain::segmented_error(
                   refrain::auth_error_segment, 257)) ==
               static_cast<std::uint32_t>(unavailable));
    };
    "mod/error domains map provider failures and reject foreign statuses"_test =
        [] {
            const auto check = [](const auto &domain, error_code source,
                                  auto expected) {
                expect(domain.status(source) ==
                       static_cast<std::uint32_t>(expected));
                for (const auto &row : domain.entries) {
                    const auto failure{domain.failure(row.value)};
                    expect(failure.message == row.name);
                    expect(refrain::error_segment(failure.code) ==
                           domain.segment);
                    expect(domain.status(failure) ==
                           static_cast<std::uint32_t>(row.value));
                }
                expect(domain.code(static_cast<decltype(expected)>(65537)) ==
                       error_code::unknown);
                expect(domain.status(refrain::segmented_error(
                           refrain::auth_error_segment, 1)) ==
                       static_cast<std::uint32_t>(domain.fallback));
            };
            check(data_packs::pack_error_domain, error_code::io_error,
                  data_packs::pack_error::io_error);
            check(data_packs::pack_error_domain, error_code::already_exists,
                  data_packs::pack_error::already_mounted);
            check(data_packs::pack_error_domain, error_code::version_mismatch,
                  data_packs::pack_error::version_mismatch);
            check(sim::sim_error_domain, error_code::invalid_argument,
                  sim::sim_error::invalid_handle);
            check(storage::storage_error_domain, error_code::parse_error,
                  storage::storage_error::corrupt_data);
            check(storage::storage_error_domain, error_code::already_exists,
                  storage::storage_error::already_open);
            check(world::world_error_domain, error_code::not_found,
                  world::world_error::chunk_not_loaded);
            check(world_migration::world_migration_error_domain,
                  error_code::version_mismatch,
                  world_migration::world_migration_error::corrupt_world);
        };
    "mod/error domains map host aliases and fallback branches"_test = [] {
        using namespace refrain::host;
        expect(core::host_error_domain.status(error_code::stale) ==
               static_cast<std::uint32_t>(core::host_error::stale));
        expect(core::host_error_domain.status(error_code::already_exists) ==
               static_cast<std::uint32_t>(core::host_error::already_exists));
        expect(core::host_error_domain.status(error_code::parse_error) ==
               static_cast<std::uint32_t>(core::host_error::internal));
        expect(core::host_error_domain.status(error_code::mod_error) ==
               static_cast<std::uint32_t>(core::host_error::internal));
        expect(
            kernel::kernel_error_domain.status(error_code::already_exists) ==
            static_cast<std::uint32_t>(kernel::kernel_error::invalid_argument));
        expect(
            kernel::kernel_error_domain.status(error_code::version_mismatch) ==
            static_cast<std::uint32_t>(kernel::kernel_error::unsupported));
        expect(kernel::kernel_error_domain.status(error_code::parse_error) ==
               static_cast<std::uint32_t>(kernel::kernel_error::internal));
        expect(
            platform::platform_error_domain.status(
                error_code::version_mismatch) ==
            static_cast<std::uint32_t>(platform::platform_error::unsupported));
        expect(platform::platform_error_domain.status(
                   error_code::already_exists) ==
               static_cast<std::uint32_t>(
                   platform::platform_error::already_exists));
        expect(
            platform::platform_error_domain.status(error_code::parse_error) ==
            static_cast<std::uint32_t>(platform::platform_error::internal));
        const auto own{kernel::kernel_error_domain.failure(
            kernel::kernel_error::timeout, "timed out")};
        expect(kernel::kernel_error_domain.status(own) ==
               static_cast<std::uint32_t>(kernel::kernel_error::timeout));
        expect(refrain::error_segment(own.code) ==
               kernel::kernel_error_domain.segment);
        const auto foreign_status{
            kernel::kernel_error_domain.from_status(0xffffU, "bad status")};
        expect(foreign_status.code == error_code::unknown);
        expect(foreign_status.message == "bad status");
        const auto fallback{kernel::kernel_error_domain.from_status(0xffffU)};
        expect(fallback.code == error_code::unknown);
        expect(fallback.message == "unknown contract status");
    };
    "mod/error domains route permissions statuses through the generated rules"_test =
        [] {
            using namespace refrain::services::permissions;
            const auto &domain{permission_error_domain};
            expect(
                domain.status(error_code::invalid_argument) ==
                static_cast<std::uint32_t>(permission_error::invalid_argument));
            expect(domain.status(error_code::parse_error) ==
                   static_cast<std::uint32_t>(permission_error::parse_error));
            expect(
                domain.status(error_code::not_initialized) ==
                static_cast<std::uint32_t>(permission_error::not_initialized));
            expect(domain.status(error_code::unknown) ==
                   static_cast<std::uint32_t>(permission_error::unavailable));
            expect(domain.status(error_code::io_error) ==
                   static_cast<std::uint32_t>(permission_error::unavailable));
            expect(domain.status(error_code::not_found) ==
                   static_cast<std::uint32_t>(permission_error::unavailable));
            expect(domain.status(error_code::stale) ==
                   static_cast<std::uint32_t>(permission_error::unavailable));
            expect(domain.status(error_code::unsupported) ==
                   static_cast<std::uint32_t>(permission_error::unavailable));
            expect(domain.status(error_code::mod_error) ==
                   static_cast<std::uint32_t>(permission_error::unavailable));
            expect(
                domain.status(refrain::make_error(error_code::unknown, "x")) ==
                static_cast<std::uint32_t>(permission_error::unavailable));
            expect(
                domain.status(
                    refrain::make_error(error_code::not_initialized, "x")) ==
                static_cast<std::uint32_t>(permission_error::not_initialized));
            expect(domain.status(refrain::segmented_error(
                       domain.segment, static_cast<std::uint32_t>(
                                           permission_error::parse_error))) ==
                   static_cast<std::uint32_t>(permission_error::parse_error));
            const auto rebuilt{domain.from_status(
                static_cast<std::uint32_t>(permission_error::not_initialized),
                "not ready")};
            expect(rebuilt == permission_error::not_initialized);
            expect(refrain::error_segment(rebuilt.code) == domain.segment);
            expect(
                refrain::local_error(rebuilt.code) ==
                static_cast<std::uint32_t>(permission_error::not_initialized));
            expect(rebuilt.message == "not ready");
        };
};
} // namespace
