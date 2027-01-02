// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/contracts/services/data_packs.hpp>
#include <refrain/contracts/services/net_session.hpp>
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
            check(sim::sim_error_domain, error_code::invalid_argument,
                  sim::sim_error::invalid_handle);
            check(storage::storage_error_domain, error_code::parse_error,
                  storage::storage_error::corrupt_data);
            check(world::world_error_domain, error_code::not_found,
                  world::world_error::chunk_not_loaded);
            check(world_migration::world_migration_error_domain,
                  error_code::version_mismatch,
                  world_migration::world_migration_error::corrupt_world);
        };
};
} // namespace
