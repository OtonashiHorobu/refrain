// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: 978ef42b4c41252f

#ifndef REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_HOST_KERNEL_HPP
#define REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_HOST_KERNEL_HPP

#include <refrain/contracts/host/kernel_abi.h>
#include <refrain/contracts/abi.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <refrain/core/error.hpp>
#include <refrain/error.hpp>
#include <refrain/core/error_domain.hpp>
#include <refrain/core/schedule.hpp>

namespace refrain::host::kernel {

enum class kernel_error : std::uint32_t { // enum 'kernel_error'
    invalid_argument = 1,
    not_found = 2,
    permission_denied = 3,
    unsupported = 4,
    out_of_memory = 5,
    cancelled = 6,
    timeout = 7,
    thread_violation = 8,
    internal = 9,
};

inline constexpr ::refrain::core::error_domain<kernel_error, 9, 10> kernel_error_domain{
    4U, {
        {kernel_error::invalid_argument, "kernel_error::invalid_argument"},
        {kernel_error::not_found, "kernel_error::not_found"},
        {kernel_error::permission_denied, "kernel_error::permission_denied"},
        {kernel_error::unsupported, "kernel_error::unsupported"},
        {kernel_error::out_of_memory, "kernel_error::out_of_memory"},
        {kernel_error::cancelled, "kernel_error::cancelled"},
        {kernel_error::timeout, "kernel_error::timeout"},
        {kernel_error::thread_violation, "kernel_error::thread_violation"},
        {kernel_error::internal, "kernel_error::internal"},
    }, kernel_error::internal, {
        {::refrain::error_code::unknown, static_cast<::refrain_status>(kernel_error::internal)},
        {::refrain::error_code::already_exists, static_cast<::refrain_status>(kernel_error::invalid_argument)},
        {::refrain::error_code::version_mismatch, static_cast<::refrain_status>(kernel_error::unsupported)},
        {::refrain::error_code::invalid_argument, static_cast<::refrain_status>(kernel_error::invalid_argument)},
        {::refrain::error_code::not_found, static_cast<::refrain_status>(kernel_error::not_found)},
        {::refrain::error_code::permission_denied, static_cast<::refrain_status>(kernel_error::permission_denied)},
        {::refrain::error_code::unsupported, static_cast<::refrain_status>(kernel_error::unsupported)},
        {::refrain::error_code::out_of_memory, static_cast<::refrain_status>(kernel_error::out_of_memory)},
        {::refrain::error_code::cancelled, static_cast<::refrain_status>(kernel_error::cancelled)},
        {::refrain::error_code::timeout, static_cast<::refrain_status>(kernel_error::timeout)},
    }
};
[[nodiscard]] constexpr auto operator==(const ::refrain::error &failure, kernel_error value) noexcept -> bool {
    return failure.code == kernel_error_domain.code(value);
}
[[nodiscard]] constexpr auto operator==(kernel_error value, const ::refrain::error &failure) noexcept -> bool {
    return failure == value;
}

namespace detail {
struct job_tag;
struct subscription_tag;
} // namespace detail

using job = ::refrain::contracts::handle<detail::job_tag>;
using subscription = ::refrain::contracts::handle<detail::subscription_tag>;

/// `void (*)(void *userdata)`.
using job_callback = void (*)(void * userdata);

/// `void (*)(void *userdata, void *payload, u64 size)`; the payload is
/// borrowed for the duration of the callback.
using event_callback = void (*)(void * userdata, void * payload, std::uint64_t size);



inline constexpr std::string_view service_id = "refrain:host.kernel";
inline constexpr std::uint32_t abi_major = 1;
inline constexpr std::uint32_t abi_minor = 3;
inline constexpr std::uint32_t abi_patch = 0;
inline constexpr ::refrain::contracts::side_kind side = ::refrain::contracts::side_kind::both;
inline constexpr ::refrain::contracts::thread_kind thread = ::refrain::contracts::thread_kind::any;
inline constexpr ::refrain::contracts::composition_kind composition = ::refrain::contracts::composition_kind::sealed;
inline constexpr std::string_view scope = "global";
inline constexpr bool isolatable = false;
inline constexpr std::string_view capabilities = "jobs,events";
inline constexpr std::string_view required_services = "refrain:core>=1.0.0";
inline constexpr std::string_view service_ids[] = {"refrain:host.kernel"};

/// Type-safe wrapper around `refrain_host_kernel_vtable`. The provider (host) owns the table and `self`; this class is a borrowed call surface.
class provider final {
  public:
    provider(const ::refrain_host_kernel_vtable &table, void *self) noexcept
        : table_{&table}, self_{self} {}

    provider(const provider &) = delete;
    auto operator=(const provider &) -> provider & = delete;

    [[nodiscard]] auto table() const noexcept
        -> const ::refrain_host_kernel_vtable & {
        return *table_;
    }

    [[nodiscard]] auto self() const noexcept -> void * {
        return self_;
    }

    /// Submit a background job. Priority: 0 interactive, 1 player-visible,
    /// 2 normal, 3 background. The callback runs on a host worker thread.
    [[nodiscard]] auto job_submit(std::uint32_t priority, ::refrain::host::kernel::job_callback callback, void * userdata) const -> ::refrain::result<::refrain::host::kernel::job> {
        ::refrain_host_kernel_handle_job value{};
        if (const auto code = table_->job_submit(self_, priority, static_cast<refrain_host_kernel_job_callback>(callback), userdata, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::host::kernel::kernel_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return ::refrain::host::kernel::job{value};
    }

    /// Mark a queued job as cancelled. A job already running is not
    /// interrupted.
    [[nodiscard]] auto job_cancel(::refrain::host::kernel::job handle) const -> ::refrain::result<void> {
        if (const auto code = table_->job_cancel(self_, handle.raw()); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::host::kernel::kernel_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Block until the job's callback returns. Must not be called from a job
    /// callback (deadlock).
    [[nodiscard]] auto job_wait(::refrain::host::kernel::job handle) const -> ::refrain::result<void> {
        if (const auto code = table_->job_wait(self_, handle.raw()); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::host::kernel::kernel_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Subscribe to `event_type` (an application-defined 64-bit id). Returns a
    /// handle released by `event_unsubscribe`.
    [[nodiscard]] auto event_subscribe(std::uint64_t event_type, ::refrain::host::kernel::event_callback callback, void * userdata) const -> ::refrain::result<::refrain::host::kernel::subscription> {
        ::refrain_host_kernel_handle_subscription value{};
        if (const auto code = table_->event_subscribe(self_, event_type, static_cast<refrain_host_kernel_event_callback>(callback), userdata, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::host::kernel::kernel_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return ::refrain::host::kernel::subscription{value};
    }

    [[nodiscard]] auto event_unsubscribe(::refrain::host::kernel::subscription handle) const -> ::refrain::result<void> {
        if (const auto code = table_->event_unsubscribe(self_, handle.raw()); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::host::kernel::kernel_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Publish to every current subscriber on the calling thread. The payload
    /// pointer is borrowed for the duration of the call.
    auto event_publish(std::uint64_t event_type, void * payload, std::uint64_t size) const -> void {
        table_->event_publish(self_, event_type, payload, size);
    }

    /// Subscribe with the event's declared dispatch mode (the numeric value
    /// carried by `<EVENT>_DISPATCH` in the generated C header). The host
    /// validates the event type against the generated contract catalog and
    /// rejects a mode that differs from the declaration.
    [[nodiscard]] auto event_subscribe_mode(std::uint64_t event_type, std::uint32_t mode, ::refrain::host::kernel::event_callback callback, void * userdata) const -> ::refrain::result<::refrain::host::kernel::subscription> {
        ::refrain_host_kernel_handle_subscription value{};
        if (const auto code = table_->event_subscribe_mode(self_, event_type, mode, static_cast<refrain_host_kernel_event_callback>(callback), userdata, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::host::kernel::kernel_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return ::refrain::host::kernel::subscription{value};
    }

    /// Publish with the event's declared dispatch mode. The host rejects an
    /// unknown event type or a mode that differs from the contract
    /// declaration; callback failures are contained and never unwind into the
    /// publisher.
    [[nodiscard]] auto event_publish_mode(std::uint64_t event_type, std::uint32_t mode, void * payload, std::uint64_t size) const -> ::refrain::result<void> {
        if (const auto code = table_->event_publish_mode(self_, event_type, mode, payload, size); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::host::kernel::kernel_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

  private:
    const ::refrain_host_kernel_vtable *table_;
    void *self_;
};

inline constexpr std::array<::refrain::core::schedule::task_descriptor, 0>
    schedule_tasks{};

} // namespace refrain::host::kernel

#endif // REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_HOST_KERNEL_HPP
