// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/net/protocol_codec.hpp>
#include <refrain/net/protocol_current.hpp>

#include <span>

#include <cstdint>
#include <string_view>

// Version identity for a scripted protocol codec. The base class declares no
// version and therefore admits no client, which is correct for production but
// makes a test stub reject its own simulated handshake. A mixin states the
// identity once, from the shell's facade contract data, so a stub that needs no
// custom window inherits a consistent set: the canonical number, the window that
// number belongs to, and the release that window ships in.
//
// A test that models a provider advertising a different window — wider,
// narrower, malformed or absent — declares the overrides itself instead of
// narrowing this one with flags, because that behaviour is the subject under
// test and must read as such at the stub.
namespace refrain::test {

class codec_identity : public net::protocol_codec {
  public:
    [[nodiscard]] auto canonical_protocol() const noexcept
        -> std::uint32_t override {
        return refrain::protocol::protocol_number;
    }

    [[nodiscard]] auto accepts_protocol(std::uint32_t protocol) const
        -> bool override {
        return protocol != 0U &&
               protocol == refrain::protocol::protocol_number;
    }

    [[nodiscard]] auto accepted_versions() const noexcept
        -> std::string_view override {
        return refrain::protocol::protocol_window;
    }

    [[nodiscard]] auto game_version() const noexcept
        -> std::string_view override {
        return refrain::protocol::game_release;
    }
};

/// The other half of the same contract: a codec that declares no version at all.
/// The base class is the honest default — no identity, so no client is admitted —
/// and a stub derived only from it lets a test prove that a server refuses to
/// speak a version nobody declared. Every method is inert because such a codec
/// must never reach the point of moving bytes.
class identity_free_codec final : public net::protocol_codec {
  public:
    void create_connection(std::uint64_t) override {}
    void close_connection(std::uint64_t) override {}
    auto set_compression(std::uint64_t, std::int32_t) -> status override {
        return status_ok();
    }
    auto set_cipher(std::uint64_t, std::span<const std::byte>,
                    std::span<const std::byte>) -> status override {
        return status_ok();
    }
    auto feed(std::uint64_t, std::span<const std::byte>) -> status override {
        return status_ok();
    }
    auto next_packet(std::uint64_t, std::uint32_t &,
                     std::span<const std::byte> &) -> result<bool> override {
        return false;
    }
    auto send_packet(std::uint64_t, std::uint32_t,
                     std::span<const std::byte>) -> status override {
        return status_ok();
    }
    auto take_outbound(std::uint64_t,
                       std::span<const std::byte> &) -> bool override {
        return false;
    }
    void notify_state(std::uint64_t, net::connection_state) override {}
    auto transition(std::uint64_t, net::protocol_event)
        -> net::connection_state override {
        // No event advances a codec that admitted no client; the session stays
        // where the handshake left it.
        return net::connection_state::handshake;
    }
};

} // namespace refrain::test
