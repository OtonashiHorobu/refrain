// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: 8d1fec304c2c9a5d

#ifndef REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_SCRIPT_HOST_HPP
#define REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_SCRIPT_HOST_HPP

#include <refrain/contracts/services/script_host_abi.h>
#include <refrain/contracts/abi.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <refrain/contracts/services/mod_loader.hpp>
#include <refrain/core/error.hpp>
#include <refrain/error.hpp>
#include <refrain/core/error_domain.hpp>
#include <refrain/core/schedule.hpp>

namespace refrain::services::script_host {

/// Script host failures. Zero is success, so entries start at one. The codes
/// distinguish a caller mistake (`invalid_argument`, `not_found`) from guest
/// misbehaviour (`budget_exceeded`, `deadline_exceeded`, `guest_trapped`) and
/// the state a trapped instance enters (`quarantined`).
enum class script_error : std::uint32_t { // enum 'script_error'
    invalid_argument = 1,
    not_found = 2,
    permission_denied = 3,
    unsupported = 4,
    /// The guest exhausted the per-call instruction budget.
    budget_exceeded = 5,
    /// The guest outlived the per-call wall-clock deadline.
    deadline_exceeded = 6,
    /// The guest trapped for a reason other than a budget, for example an
    /// unreachable instruction or an out-of-bounds memory access.
    guest_trapped = 7,
    /// The instance is quarantined after an earlier failed call. A quarantined
    /// instance runs no further guest code and is released by unloading it.
    quarantined = 8,
    internal = 9,
};

inline constexpr ::refrain::core::error_domain<script_error, 9, 7> script_error_domain{
    14U, {
        {script_error::invalid_argument, "script_error::invalid_argument"},
        {script_error::not_found, "script_error::not_found"},
        {script_error::permission_denied, "script_error::permission_denied"},
        {script_error::unsupported, "script_error::unsupported"},
        {script_error::budget_exceeded, "script_error::budget_exceeded"},
        {script_error::deadline_exceeded, "script_error::deadline_exceeded"},
        {script_error::guest_trapped, "script_error::guest_trapped"},
        {script_error::quarantined, "script_error::quarantined"},
        {script_error::internal, "script_error::internal"},
    }, script_error::internal, {
        {::refrain::error_code::unknown, static_cast<::refrain_status>(script_error::internal)},
        {::refrain::error_code::timeout, static_cast<::refrain_status>(script_error::deadline_exceeded)},
        {::refrain::error_code::limit_exceeded, static_cast<::refrain_status>(script_error::budget_exceeded)},
        {::refrain::error_code::invalid_argument, static_cast<::refrain_status>(script_error::invalid_argument)},
        {::refrain::error_code::not_found, static_cast<::refrain_status>(script_error::not_found)},
        {::refrain::error_code::permission_denied, static_cast<::refrain_status>(script_error::permission_denied)},
        {::refrain::error_code::unsupported, static_cast<::refrain_status>(script_error::unsupported)},
    }
};
[[nodiscard]] constexpr auto operator==(const ::refrain::error &failure, script_error value) noexcept -> bool {
    return failure.code == script_error_domain.code(value);
}
[[nodiscard]] constexpr auto operator==(script_error value, const ::refrain::error &failure) noexcept -> bool {
    return failure == value;
}

/// One callback invocation.
using script_call_request = ::refrain_services_script_host_script_call_request;
/// Zero-initialized `script_call_request` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_script_call_request() noexcept -> script_call_request {
    script_call_request value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// Result of one callback invocation.
using script_call_result = ::refrain_services_script_host_script_call_result;
/// Zero-initialized `script_call_result` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_script_call_result() noexcept -> script_call_result {
    script_call_result value{};
    ::refrain::contracts::init_struct(value);
    return value;
}

static_assert(sizeof(script_call_request) == 56);
static_assert(alignof(script_call_request) == 8);
static_assert(offsetof(script_call_request, struct_size) == 0);
static_assert(offsetof(script_call_request, callback) == 8);
static_assert(offsetof(script_call_request, arguments) == 24);
static_assert(offsetof(script_call_request, loader) == 40);
static_assert(sizeof(script_call_result) == 8);
static_assert(alignof(script_call_result) == 4);
static_assert(offsetof(script_call_result, struct_size) == 0);
static_assert(offsetof(script_call_result, value) == 4);

inline constexpr std::string_view service_id = "refrain:script.host";
inline constexpr std::uint32_t abi_major = 1;
inline constexpr std::uint32_t abi_minor = 3;
inline constexpr std::uint32_t abi_patch = 0;
inline constexpr ::refrain::contracts::side_kind side = ::refrain::contracts::side_kind::server;
inline constexpr ::refrain::contracts::thread_kind thread = ::refrain::contracts::thread_kind::main;
inline constexpr ::refrain::contracts::composition_kind composition = ::refrain::contracts::composition_kind::sealed;
inline constexpr std::string_view scope = "global";
inline constexpr bool isolatable = false;
inline constexpr std::string_view capabilities = "call-dispatch,budgeted-calls";
inline constexpr std::string_view required_services = "refrain:core>=1.0.0";
inline constexpr std::string_view service_ids[] = {"refrain:script.host"};

/// Type-safe wrapper around `refrain_services_script_host_vtable`. The provider (host) owns the table and `self`; this class is a borrowed call surface.
class provider final {
  public:
    provider(const ::refrain_services_script_host_vtable &table, void *self) noexcept
        : table_{&table}, self_{self} {}

    provider(const provider &) = delete;
    auto operator=(const provider &) -> provider & = delete;

    [[nodiscard]] auto table() const noexcept
        -> const ::refrain_services_script_host_vtable & {
        return *table_;
    }

    [[nodiscard]] auto self() const noexcept -> void * {
        return self_;
    }

    /// Invoke one exported guest callback. The call runs under the loader's
    /// per-call instruction budget and wall-clock deadline and is refused for
    /// a quarantined instance. A guest that traps is quarantined: the instance
    /// stays registered but executes no further guest code, including its
    /// unload hook, until the loader releases the whole store. A request names
    /// the loader that owns the instance handle; a host that does not serve
    /// that loader reports `not_found` rather than resolving the handle
    /// against another loader's table.
    [[nodiscard]] auto call(::refrain::services::mod_loader::mod_instance instance, const ::refrain::services::script_host::script_call_request &request) const -> ::refrain::result<::refrain::services::script_host::script_call_result> {
        const auto abi_request = ::refrain::contracts::with_struct_size(request);
        ::refrain_services_script_host_script_call_result value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->call(self_, instance.raw(), &abi_request, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::script_host::script_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

  private:
    const ::refrain_services_script_host_vtable *table_;
    void *self_;
};

inline constexpr std::array<::refrain::core::schedule::task_descriptor, 0>
    schedule_tasks{};

} // namespace refrain::services::script_host

#endif // REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_SCRIPT_HOST_HPP
