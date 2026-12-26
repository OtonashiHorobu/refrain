// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/contracts/host/core.hpp>
#include <refrain/core/error.hpp>

#include <cstdint>
#include <span>
#include <string_view>

namespace refrain::host {

// Abstract host runtime context behind the sealed `refrain:host.core`
// service. The composition root provides the concrete implementation; the
// ABI adapter in `src/host/core_api.cpp` only depends on this interface, so a
// test can supply a fake without linking app/mod code.
//
// Ownership: returned `string_view`s must stay valid for the documented
// lifetime (config snapshots until the next reload; diagnostics until the
// next host call). `alloc` returns host-owned memory released by `free`.
class context {
  public:
    context() = default;
    context(const context &) = delete;
    auto operator=(const context &) -> context & = delete;
    context(context &&) = delete;
    auto operator=(context &&) -> context & = delete;
    virtual ~context() = default;

    virtual void log(std::uint32_t level,
                     std::string_view message) noexcept = 0;
    [[nodiscard]] virtual auto now_ns() const noexcept -> std::int64_t = 0;
    [[nodiscard]] virtual auto tick_now() const noexcept -> std::int64_t = 0;
    virtual void version(core::host_version &out) const noexcept = 0;

    [[nodiscard]] virtual auto config_i64(std::string_view ns,
                                          std::string_view key)
        -> result<std::int64_t> = 0;
    [[nodiscard]] virtual auto config_bool(std::string_view ns,
                                           std::string_view key)
        -> result<bool> = 0;
    [[nodiscard]] virtual auto config_string(std::string_view ns,
                                             std::string_view key)
        -> result<std::string_view> = 0;

    [[nodiscard]] virtual auto query_service(std::string_view service,
                                             std::string_view instance)
        -> result<core::provider_ref> = 0;
    /// Generation-stamped form of `query_service` for a provider the caller
    /// keeps across ticks. A sealed host service is returned with generation
    /// zero (process lifetime, never stale); an ordinary service carries the
    /// committed generation of its `(service, instance)` slot.
    [[nodiscard]] virtual auto query_service_handle(std::string_view service,
                                                    std::string_view instance)
        -> result<core::provider_handle> = 0;
    /// Check a cached generation at a tick boundary. Success means the
    /// generation is current (or the service is sealed and the generation is
    /// zero); `error_code::stale` means the caller must re-query instead of
    /// calling the table it cached.
    [[nodiscard]] virtual auto validate_handle(std::string_view service,
                                               std::string_view instance,
                                               std::uint64_t generation)
        -> status = 0;
    [[nodiscard]] virtual auto register_provider(std::string_view service,
                                                 std::string_view instance,
                                                 const core::provider_ref &ref)
        -> status = 0;
    /// Register one reversible effect owned by the current native submod
    /// activation. The host invokes `cleanup(context)` when the effect is
    /// released or the activation stops, in last-in-first-out order. Only
    /// legal while a submod `apply` is running.
    [[nodiscard]] virtual auto register_effect(core::effect_cleanup cleanup,
                                               void *context)
        -> result<core::registration> = 0;
    /// Release one effect registered by the current submod before its
    /// activation stops. An unknown or released handle reports `stale`.
    [[nodiscard]] virtual auto release_effect(core::registration handle)
        -> status = 0;

    [[nodiscard]] virtual auto alloc(std::uint64_t size,
                                     std::uint64_t alignment)
        -> result<std::span<std::uint8_t>> = 0;
    virtual void free(std::span<std::uint8_t> block) noexcept = 0;
};

} // namespace refrain::host
