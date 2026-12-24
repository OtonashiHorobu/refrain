// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Host kernel table compatibility: 1.1.0 appends the mode-aware event slots to
// the sealed table. Consumers built against 1.1.0 require at least the current
// table size and accept future additive growth; a 1.0.0 consumer that compared
// the exact table size must be rebuilt. The test pins the legacy boundary and
// the version-aware minimum-size check without relying on an old binary.

#include <refrain/app/host_context.hpp>
#include <refrain/contracts/host/kernel.hpp>
#include <refrain/host/kernel_api.hpp>
#include <refrain/metadata.hpp>
#include <refrain/mod/host.hpp>

#include <boost/ut.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace host = refrain::host;
namespace app = refrain::app;
namespace mod = refrain::mod;
namespace metadata = refrain::metadata;

/// Size the 1.0.0 table declared: the header plus the six original slots
/// (job_submit, job_cancel, job_wait, event_subscribe, event_unsubscribe,
/// event_publish) and the implicit padding before the first appended slot.
constexpr auto legacy_v1_size{
    offsetof(refrain_host_kernel_vtable, event_subscribe_mode)};
static_assert(legacy_v1_size < REFRAIN_HOST_KERNEL_VTABLE_SIZE);
static_assert(REFRAIN_HOST_KERNEL_ABI_MAJOR == 1U);
static_assert(REFRAIN_HOST_KERNEL_ABI_MINOR == 1U);

[[nodiscard]] constexpr auto
accepts_kernel_table(std::uint32_t struct_size) noexcept -> bool {
    // The in-tree mods use this minimum-size check instead of an exact-size
    // equality so a future additive table growth keeps them working.
    return struct_size >= REFRAIN_HOST_KERNEL_VTABLE_SIZE;
}

[[nodiscard]] constexpr auto
legacy_exact_size_check(std::uint32_t struct_size) noexcept -> bool {
    return struct_size == legacy_v1_size;
}

const suite kernel_vtable_compat_tests = [] {
    "mod/host kernel table is version-aware and rejects legacy tables"_test =
        [] {
            mod::host owner{};
            app::host_context context{owner};
            const auto &table{host::kernel_vtable()};
            expect(table.struct_size == REFRAIN_HOST_KERNEL_VTABLE_SIZE);
            expect(table.abi_major == REFRAIN_HOST_KERNEL_ABI_MAJOR);
            expect(table.abi_minor == REFRAIN_HOST_KERNEL_ABI_MINOR);

            // The 1.1.0 table carries two appended function pointers.
            expect(REFRAIN_HOST_KERNEL_VTABLE_SIZE ==
                   legacy_v1_size + 2U * sizeof(void *));
            expect(table.event_subscribe_mode != nullptr);
            expect(table.event_publish_mode != nullptr);

            // A 1.0.0 consumer that compared the exact table size rejects the
            // 1.1.0 table: such prebuilt binaries have to be rebuilt.
            expect(!legacy_exact_size_check(table.struct_size));
            // A 1.1.0 consumer accepts the current table and future larger
            // tables, and rejects a table that only has the 1.0.0 slots.
            expect(accepts_kernel_table(table.struct_size));
            expect(accepts_kernel_table(REFRAIN_HOST_KERNEL_VTABLE_SIZE + 16U));
            expect(!accepts_kernel_table(
                static_cast<std::uint32_t>(legacy_v1_size)));

            const auto *contract{[] {
                for (const auto &entry : metadata::contracts) {
                    if (entry.id == "refrain:host.kernel") {
                        return &entry;
                    }
                }
                return static_cast<const metadata::contract_entry *>(nullptr);
            }()};
            expect(contract != nullptr);
            if (contract != nullptr) {
                expect(contract->abi_major == 1U);
                expect(contract->abi_minor == 1U);
                expect(contract->abi_patch == 0U);
            }
        };
};

} // namespace
