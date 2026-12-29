// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

// Public handoff surface for first-party mods; symbols stay in refrain::server.

#include <refrain/contracts/services/net_protocol.hpp>
#include <refrain/net/protocol_codec.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace refrain::server {

/// Adapts a `refrain:net.protocol` provider to the narrow codec interface the
/// network session uses. Packet semantics and the state machine remain outside
/// the provider.
class provider_protocol final : public net::protocol_codec {
  public:
    explicit provider_protocol(
        std::unique_ptr<services::net_protocol::provider> provider);

    void create_connection(std::uint64_t connection) override;
    void close_connection(std::uint64_t connection) override;
    [[nodiscard]] auto set_compression(std::uint64_t connection,
                                       std::int32_t threshold)
        -> status override;
    [[nodiscard]] auto set_cipher(std::uint64_t connection,
                                  std::span<const std::byte> key,
                                  std::span<const std::byte> iv)
        -> status override;
    [[nodiscard]] auto feed(std::uint64_t connection,
                            std::span<const std::byte> data) -> status override;
    [[nodiscard]] auto next_packet(std::uint64_t connection,
                                   std::uint32_t &packet_id,
                                   std::span<const std::byte> &payload)
        -> result<bool> override;
    [[nodiscard]] auto send_packet(std::uint64_t connection,
                                   std::uint32_t packet_id,
                                   std::span<const std::byte> payload)
        -> status override;
    /// Use the provider's broadcast extension when it offers one, so a cohort
    /// body is framed once instead of once per recipient. Without the
    /// extension the inherited per-recipient fallback still sends correctly.
    [[nodiscard]] auto
    send_shared_packet(std::span<const std::uint64_t> connections,
                       std::uint32_t packet_id,
                       std::span<const std::byte> payload) -> status override;
    [[nodiscard]] auto take_outbound(std::uint64_t connection,
                                     std::span<const std::byte> &data)
        -> bool override;
    void notify_state(std::uint64_t connection,
                      net::connection_state state) override;
    [[nodiscard]] auto transition(std::uint64_t connection,
                                  net::protocol_event event)
        -> net::connection_state override;

  private:
    std::unique_ptr<services::net_protocol::provider> provider_;
    /// Bound once in the constructor; the reference is owned by the provider.
    std::optional<services::net_protocol::broadcast_codec> broadcast_{};
    /// Reused cohort scratch so a shared send does not allocate per call.
    std::vector<services::net_protocol::connection_ref> cohort_{};
};

[[nodiscard]] auto make_provider_protocol(
    std::unique_ptr<services::net_protocol::provider> provider)
    -> std::unique_ptr<net::protocol_codec>;

} // namespace refrain::server
