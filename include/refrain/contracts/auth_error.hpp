// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/error.hpp>

#include <cstdint>
#include <string_view>
#include <utility>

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
