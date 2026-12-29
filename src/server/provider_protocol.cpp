// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/provider_protocol.hpp>

#include <refrain/contracts/abi.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::server {

namespace {

[[nodiscard]] auto protocol_error(services::net_protocol::protocol_error error)
    -> status {
    static_cast<void>(error);
    return std::unexpected{
        make_error(error_code::parse_error, "protocol codec failure")};
}

} // namespace

provider_protocol::provider_protocol(
    std::unique_ptr<services::net_protocol::provider> provider)
    : provider_{std::move(provider)} {
    if (!provider_) {
        return;
    }
    // Version identity is read from the provider once, at binding time: its
    // descriptor window and canonical number. A provider that leaves the
    // descriptor slot empty declares no identity, which the handshake treats
    // as accepting nothing.
    const auto &table{provider_->table()};
    if (table.struct_size >= REFRAIN_SERVICES_NET_PROTOCOL_VTABLE_SIZE &&
        table.descriptor != nullptr) {
        auto descriptor{services::net_protocol::make_protocol_descriptor()};
        provider_->descriptor(descriptor);
        canonical_ = descriptor.canonical_version;
        window_ = std::string(
            contracts::as_string_view(descriptor.accepted_versions));
        // Parsed once so acceptance reads contract data, not a literal, and a
        // malformed window yields the empty window, which accepts nothing.
        window_parsed_ = core::parse_version_window(std::string_view{window_})
                             .value_or(core::version_window{});
    }
    // The extension is optional: a provider that does not expose a broadcast
    // encoder keeps the per-recipient fallback of `send_shared_packet`.
    if (auto codec{
            provider_->extension<services::net_protocol::broadcast_codec>()}) {
        broadcast_ = std::move(*codec);
    }
}

void provider_protocol::create_connection(std::uint64_t connection) {
    provider_->create_connection(connection);
}

void provider_protocol::close_connection(std::uint64_t connection) {
    provider_->close_connection(connection);
}

auto provider_protocol::set_compression(std::uint64_t connection,
                                        std::int32_t threshold) -> status {
    auto result{provider_->set_compression(connection, threshold)};
    if (!result) {
        return protocol_error(result.error());
    }
    return status_ok();
}

auto provider_protocol::set_cipher(std::uint64_t connection,
                                   std::span<const std::byte> key,
                                   std::span<const std::byte> iv) -> status {
    auto result{provider_->set_cipher(
        connection,
        std::span<const std::uint8_t>{
            reinterpret_cast<const std::uint8_t *>(key.data()), key.size()},
        std::span<const std::uint8_t>{
            reinterpret_cast<const std::uint8_t *>(iv.data()), iv.size()})};
    if (!result) {
        return protocol_error(result.error());
    }
    return status_ok();
}

auto provider_protocol::feed(std::uint64_t connection,
                             std::span<const std::byte> data) -> status {
    auto result{provider_->feed(
        connection,
        std::span<const std::uint8_t>{
            reinterpret_cast<const std::uint8_t *>(data.data()), data.size()})};
    if (!result) {
        return protocol_error(result.error());
    }
    return status_ok();
}

auto provider_protocol::next_packet(std::uint64_t connection,
                                    std::uint32_t &packet_id,
                                    std::span<const std::byte> &payload)
    -> result<bool> {
    auto decoded{services::net_protocol::make_decoded_packet()};
    auto result{provider_->next_packet(connection, decoded)};
    if (!result) {
        return std::unexpected{protocol_error(result.error()).error()};
    }
    if (!*result) {
        return false;
    }
    packet_id = decoded.packet.packet_id;
    const auto bytes{contracts::as_bytes(decoded.packet.payload)};
    payload = std::as_bytes(bytes);
    return true;
}

auto provider_protocol::send_packet(std::uint64_t connection,
                                    std::uint32_t packet_id,
                                    std::span<const std::byte> payload)
    -> status {
    auto view{services::net_protocol::make_packet_view()};
    view.packet_id = packet_id;
    view.payload = contracts::to_borrowed(std::span<const std::uint8_t>{
        reinterpret_cast<const std::uint8_t *>(payload.data()),
        payload.size()});
    auto result{provider_->send_packet(connection, view)};
    if (!result) {
        return protocol_error(result.error());
    }
    return status_ok();
}

auto provider_protocol::send_shared_packet(
    std::span<const std::uint64_t> connections, std::uint32_t packet_id,
    std::span<const std::byte> payload) -> status {
    if (connections.empty()) {
        return status_ok();
    }
    if (!broadcast_) {
        return net::protocol_codec::send_shared_packet(connections, packet_id,
                                                       payload);
    }
    cohort_.clear();
    cohort_.reserve(connections.size());
    for (const auto connection : connections) {
        auto reference{services::net_protocol::make_connection_ref()};
        reference.connection = connection;
        cohort_.push_back(reference);
    }
    auto view{services::net_protocol::make_packet_view()};
    view.packet_id = packet_id;
    view.payload = contracts::to_borrowed(std::span<const std::uint8_t>{
        reinterpret_cast<const std::uint8_t *>(payload.data()),
        payload.size()});
    auto sent{broadcast_->send_shared(cohort_, view)};
    if (!sent) {
        return protocol_error(sent.error());
    }
    return status_ok();
}

auto provider_protocol::take_outbound(std::uint64_t connection,
                                      std::span<const std::byte> &data)
    -> bool {
    auto chunk{services::net_protocol::make_frame_chunk()};
    if (!provider_->take_outbound(connection, chunk)) {
        return false;
    }
    const auto bytes{contracts::as_bytes(chunk.data)};
    data = std::as_bytes(bytes);
    return true;
}

void provider_protocol::notify_state(std::uint64_t connection,
                                     net::connection_state state) {
    provider_->notify_state(
        connection,
        static_cast<services::net_protocol::connection_state>(state));
}

auto provider_protocol::transition(std::uint64_t connection,
                                   net::protocol_event event)
    -> net::connection_state {
    return static_cast<net::connection_state>(provider_->transition(
        connection,
        static_cast<services::net_protocol::protocol_event>(event)));
}

auto provider_protocol::canonical_protocol() const noexcept -> std::uint32_t {
    return canonical_;
}

auto provider_protocol::accepts_protocol(std::uint32_t protocol) const -> bool {
    if (!provider_ || protocol == 0U) {
        return false;
    }
    const auto &table{provider_->table()};
    if (table.struct_size >= REFRAIN_SERVICES_NET_PROTOCOL_VTABLE_SIZE &&
        table.accepts_version != nullptr) {
        return provider_->accepts_version(protocol);
    }
    // Without the predicate slot the advertised window decides; without a
    // window the canonical number does; with neither the provider declares no
    // identity and nothing is accepted.
    if (!window_.empty()) {
        return window_parsed_.accepts(static_cast<std::int64_t>(protocol));
    }
    return canonical_ != 0U && protocol == canonical_;
}

auto provider_protocol::accepted_versions() const noexcept -> std::string_view {
    return window_;
}

auto make_provider_protocol(
    std::unique_ptr<services::net_protocol::provider> provider)
    -> std::unique_ptr<net::protocol_codec> {
    return std::make_unique<provider_protocol>(std::move(provider));
}

} // namespace refrain::server
