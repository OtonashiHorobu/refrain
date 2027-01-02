// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/error.hpp>

#include <cstddef>
#include <cstdint>
#include <source_location>
#include <string_view>

namespace refrain::net {
/// Typed failure categories of the authentication service.
///
/// Authentication has a dedicated error segment. Local codes are the stable
/// ordinals below plus one, reserving zero for success. Append new reasons.
enum class auth_error : std::uint8_t {
    /// The caller supplied an unusable name, hash, IP or session-server URL.
    invalid_argument,
    /// The requested transport/crypto is not compiled into this build.
    unsupported,
    /// DNS, connect, send or receive failed before an HTTP status arrived.
    transport_failure,
    /// TLS setup or certificate verification failed (the request was not
    /// sent, or its response was not trusted).
    tls_failure,
    /// The request exceeded its deadline.
    timeout,
    /// The session server answered 204: the client has not joined this server.
    not_joined,
    /// The session server answered 5xx or another unexpected HTTP status; the
    /// status is named in the error message.
    remote_error,
    /// The session server answered 200 with a body that is not a valid
    /// profile for the protocol.
    malformed_response,
};

[[nodiscard]] constexpr auto auth_reason_name(auth_error reason) noexcept
    -> std::string_view {
    switch (reason) {
    case auth_error::invalid_argument:
        return "invalid_argument";
    case auth_error::unsupported:
        return "unsupported";
    case auth_error::transport_failure:
        return "transport_failure";
    case auth_error::tls_failure:
        return "tls_failure";
    case auth_error::timeout:
        return "timeout";
    case auth_error::not_joined:
        return "not_joined";
    case auth_error::remote_error:
        return "remote_error";
    case auth_error::malformed_response:
        return "malformed_response";
    }
    return "unknown";
}

[[nodiscard]] constexpr auto auth_code(auth_error reason) noexcept
    -> error_code {
    return segmented_error(auth_error_segment, std::to_underlying(reason) + 1U);
}
} // namespace refrain::net

namespace refrain::core {

/// Each contract supplies its own exact statuses and optional kernel aliases.
/// Keep lookup here so generated clients never need a host dependency.
struct status_entry {
    error_code code;
    std::uint32_t status;
};

template <std::size_t N>
[[nodiscard]] constexpr auto to_status(error_code code,
                                       const status_entry (&table)[N],
                                       std::uint32_t fallback) noexcept
    -> std::uint32_t {
    for (const auto &entry : table) {
        if (entry.code == code) {
            return entry.status;
        }
    }
    return fallback;
}

template <std::size_t N>
[[nodiscard]] constexpr auto to_status(const refrain::error &failure,
                                       const status_entry (&table)[N],
                                       std::uint32_t fallback) noexcept
    -> std::uint32_t {
    return to_status(failure.code, table, fallback);
}

/// RIDL emits a closed set of local statuses. Validate before packing so
/// foreign or over-wide values cannot alias another segment or success.
template <typename E, std::size_t N, std::size_t M> struct error_domain {
    struct entry {
        E value;
        std::string_view name;
    };
    std::uint16_t segment;
    entry entries[N];
    E fallback;
    status_entry aliases[M];

    [[nodiscard]] constexpr auto code(E value) const noexcept -> error_code {
        for (const auto &item : entries) {
            if (item.value == value) {
                return segmented_error(segment,
                                       static_cast<std::uint32_t>(value));
            }
        }
        return error_code::unknown;
    }

    [[nodiscard]] constexpr auto status(error_code source) const noexcept
        -> std::uint32_t {
        if (error_segment(source) == segment) {
            for (const auto &item : entries) {
                if (static_cast<std::uint32_t>(item.value) ==
                    local_error(source)) {
                    return local_error(source);
                }
            }
        }
        return to_status(source, aliases, static_cast<std::uint32_t>(fallback));
    }

    [[nodiscard]] constexpr auto status(const error &failure) const noexcept
        -> std::uint32_t {
        return status(failure.code);
    }

    /// Copy a borrowed diagnostic before the next call invalidates it.
    [[nodiscard]] auto failure(
        E value, std::string_view detail = {},
        std::source_location location = std::source_location::current()) const
        -> error {
        for (const auto &item : entries) {
            if (item.value == value) {
                return make_error(
                    segmented_error(segment, static_cast<std::uint32_t>(value)),
                    detail.empty() ? item.name : detail, location);
            }
        }
        return make_error(error_code::unknown,
                          detail.empty() ? "unknown contract status" : detail,
                          location);
    }
};

} // namespace refrain::core
