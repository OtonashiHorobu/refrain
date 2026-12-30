// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

// Public handoff surface for first-party mods; symbols stay in refrain::server.

#include <refrain/contracts/services/net_protocol.hpp>
#include <refrain/core/version_window.hpp>
#include <refrain/net/protocol_codec.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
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

    /// Version identity is derived once, at binding, from the provider's
    /// descriptor, its `accepts_version` predicate, and the wire format the
    /// shell actually encodes, and is complete or absent. A descriptor that
    /// names a canonical version but leaves `accepted_versions` empty means
    /// that version alone, so the derived window is that single number. A
    /// provider that declares no canonical version, whose predicate disagrees
    /// with its declared window, or whose window extends past the shell's own
    /// format leaves this adapter with no identity: `canonical_protocol` is
    /// `0`, `accepted_versions` is empty, and `accepts_protocol` admits
    /// nothing. The handshake gate and the status advertisement therefore
    /// always read the same set, so a reply can never name a version the
    /// handshake would reject. A provider that can translate between versions
    /// advertises `protocol-translation` in its capabilities and serves
    /// versions the shell's facade window does not name; until such a provider
    /// exists, admitting one would put clients on a wire format the shell
    /// cannot encode.
    /// @{
    [[nodiscard]] auto canonical_protocol() const noexcept
        -> std::uint32_t override;
    [[nodiscard]] auto accepts_protocol(std::uint32_t protocol) const
        -> bool override;
    [[nodiscard]] auto accepted_versions() const noexcept
        -> std::string_view override;
    /// The game release the provider's canonical version belongs to, from the
    /// shell's facade constants: the descriptor names a protocol number, and
    /// the facade maps that number to its release.
    [[nodiscard]] auto game_version() const noexcept
        -> std::string_view override;
    /// @}

  private:
    /// Derive the accepted version set once from the provider's contract data
    /// and the shell's wire format. Any contradiction between the descriptor,
    /// the predicate and the shell's format leaves the adapter with no
    /// identity, so the first handshake fails instead of negotiating an
    /// unverified version.
    void bind_identity();
    /// Clear the cached identity and record why the declaration was rejected.
    void reject_identity(std::string_view reason, std::string_view detail);

    std::unique_ptr<services::net_protocol::provider> provider_;
    /// Bound once in the constructor; the reference is owned by the provider.
    std::optional<services::net_protocol::broadcast_codec> broadcast_{};
    /// Reused cohort scratch so a shared send does not allocate per call.
    std::vector<services::net_protocol::connection_ref> cohort_{};
    /// Cached contract identity: the provider's canonical protocol number and
    /// the version set this server will actually admit, derived once in the
    /// constructor from the descriptor window, the `accepts_version` predicate
    /// and the wire format the server shell encodes. A descriptor that names a
    /// canonical version but leaves `accepted_versions` empty means that
    /// version alone, so the derived text is `"<canonical>"` rather than
    /// nothing. `0`, an empty window and an empty advertised text all mean "no
    /// identity declared, accept nothing"; the advertised text is always the
    /// exact set `accepts_protocol` admits, so a status reply can never offer a
    /// version the handshake would reject.
    std::uint32_t canonical_{0U};
    std::string window_{};
    /// The parsed declared window, filled once in the constructor; the empty
    /// window accepts nothing.
    core::version_window window_parsed_{};
};

[[nodiscard]] auto make_provider_protocol(
    std::unique_ptr<services::net_protocol::provider> provider)
    -> std::unique_ptr<net::protocol_codec>;

} // namespace refrain::server
