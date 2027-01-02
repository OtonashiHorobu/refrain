// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/provider_protocol.hpp>

#include <refrain/contracts/abi.hpp>
#include <refrain/core/log.hpp>
#include <refrain/core/text.hpp>
#include <refrain/net/protocol_current.hpp>

#include <fmt/format.h>

#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::server {

namespace {

constexpr refrain::log::logger log_net{"net"};

/// Capability a provider declares when it can translate packets between
/// protocol versions. Without it the provider is bound to the one wire format
/// this build encodes, so its declared window may not exceed the shell's
/// window.
constexpr std::string_view translation_capability{"protocol-translation"};

/// Upper bound on the versions one binding verifies against the provider's
/// predicate. A window wider than this cannot be confirmed version by version,
/// so it yields no identity rather than an unverified advertisement.
constexpr std::int64_t max_verified_versions{64};

[[nodiscard]] auto declares_translation(std::string_view capabilities) -> bool {
    auto found{false};
    core::for_each_csv_token(capabilities, [&](std::string_view token) {
        found = found || token == translation_capability;
    });
    return found;
}

/// Number of versions `span` admits, saturating at the maximum so a span
/// assembled by hand at the end of the type cannot wrap into a small count.
/// A span that is not well formed reports a width past any bound, so the caller
/// rejects the window instead of trusting a wrapped value.
[[nodiscard]] constexpr auto span_width(const core::version_span &span) noexcept
    -> std::int64_t {
    if (span.first < 0 || span.second < span.first) {
        return std::numeric_limits<std::int64_t>::max();
    }
    return core::saturating_next(span.second - span.first);
}

/// Count the versions a window admits, stopping as soon as `limit` is passed so
/// a wide window costs no more work than the bound. The running total is
/// saturated rather than accumulated freely: a declaration naming an enormous
/// range would otherwise overflow the count and read back as a window narrow
/// enough to verify version by version.
[[nodiscard]] auto admitted_count(const core::version_window &window,
                                  std::int64_t limit) -> std::int64_t {
    auto total{std::int64_t{0}};
    for (const auto &span : window.spans) {
        const auto width{span_width(span)};
        // Compared before adding, so `total` stays at or below `limit` and the
        // arithmetic itself cannot overflow.
        if (width > limit - total) {
            return limit + 1;
        }
        total += width;
    }
    return total;
}

/// Keep the segmented protocol code and provider diagnostic, and name the
/// codec operation that failed.
[[nodiscard]] auto protocol_error(const error &failure) -> status {
    auto mapped{failure};
    mapped.message = fmt::format("protocol codec failure: {}", failure.message);
    return std::unexpected{std::move(mapped)};
}

} // namespace

provider_protocol::provider_protocol(
    std::unique_ptr<services::net_protocol::provider> provider)
    : provider_{std::move(provider)} {
    if (!provider_) {
        return;
    }
    bind_identity();
    // The extension is optional: a provider that does not expose a broadcast
    // encoder keeps the per-recipient fallback of `send_shared_packet`.
    if (auto codec{
            provider_->extension<services::net_protocol::broadcast_codec>()}) {
        broadcast_ = std::move(*codec);
    }
}

/// Discard a rejected declaration so the adapter has no identity: the handshake
/// then admits nothing and status advertises no version. That is the honest
/// state when contract data disagrees with itself — a silent half-truth would
/// put clients on a wire format the server cannot serve.
void provider_protocol::reject_identity(std::string_view reason,
                                        std::string_view detail) {
    canonical_ = 0U;
    window_.clear();
    window_parsed_ = core::version_window{};
    log_net.warn("protocol provider identity rejected: {}, {}; no version is "
                 "advertised or accepted",
                 reason, detail);
}

// Version identity is derived once, at binding, and is complete or absent. The
// admitted set is the intersection of three contract sources: the descriptor's
// declared window, the provider's own `accepts_version` predicate probed over
// that window, and the wire format this build's session shell can encode
// (bounded by the facade window unless the provider declares it translates).
// Whatever survives is both what the handshake admits and the text status
// advertises, so a reply cannot name a version the handshake would reject; a
// declaration that contradicts itself yields no identity at all, which fails
// closed instead of negotiating a version nobody verified.
void provider_protocol::bind_identity() {
    const auto &table{provider_->table()};
    if (table.struct_size < REFRAIN_SERVICES_NET_PROTOCOL_VTABLE_SIZE) {
        reject_identity("old provider",
                        "the table predates the version descriptor");
        return;
    }
    if (table.descriptor == nullptr) {
        reject_identity("no descriptor", "the slot is empty");
        return;
    }
    auto descriptor{services::net_protocol::make_protocol_descriptor()};
    provider_->descriptor(descriptor);
    const auto declared{
        contracts::as_string_view(descriptor.accepted_versions)};
    const auto canonical{descriptor.canonical_version};
    if (canonical == 0U) {
        reject_identity("no canonical version",
                        "the descriptor leaves canonical_version zero");
        return;
    }
    // An unstated window means the single canonical version; an unparsable one
    // is a broken declaration, not a licence to accept everything.
    auto admitted{declared.empty() ? core::version_window{{core::version_span{
                                         static_cast<std::int64_t>(canonical),
                                         static_cast<std::int64_t>(canonical)}}}
                                   : core::parse_version_window(declared)};
    if (!admitted) {
        reject_identity("malformed window",
                        std::string{declared} + " is not a version window");
        return;
    }
    // The shell encodes one wire format, so a provider that cannot translate
    // between versions is bound to versions that format carries. The bound is
    // the facade's declared window, read as contract data rather than as a
    // literal compared in control flow.
    const auto shell{
        core::parse_version_window(refrain::protocol::protocol_window)};
    if (!shell) {
        reject_identity("shell window",
                        std::string{"the shell declares "} +
                            std::string{refrain::protocol::protocol_window} +
                            ", which is not a version window");
        return;
    }
    if (!declares_translation(
            contracts::as_string_view(descriptor.capabilities))) {
        if (canonical != refrain::protocol::protocol_number) {
            reject_identity("foreign wire format",
                            "the descriptor is not the shell's protocol and "
                            "declares no translation capability");
            return;
        }
        admitted->intersect(*shell);
    }
    if (admitted->empty() || admitted_count(*admitted, max_verified_versions) >
                                 max_verified_versions) {
        reject_identity("unverifiable window",
                        "the admitted set is empty or wider than the "
                        "per-binding verification bound");
        return;
    }
    // The provider's predicate has the final say, version by version, so the
    // result is what it actually serves. The window is narrow by contract, so
    // probing each version is bounded work.
    if (table.accepts_version != nullptr) {
        auto kept{core::version_window{}};
        for (const auto &span : admitted->spans) {
            for (auto version{span.first}; version <= span.second; ++version) {
                if (provider_->accepts_version(
                        static_cast<std::uint32_t>(version))) {
                    kept.add(core::version_span{version, version});
                }
            }
        }
        *admitted = std::move(kept);
    }
    // A canonical version the provider itself refuses means the descriptor and
    // the predicate contradict each other; the same holds if the predicate
    // refused every version in the window.
    if (admitted->empty() ||
        !admitted->accepts(static_cast<std::int64_t>(canonical))) {
        reject_identity("predicate disagreement",
                        "accepts_version does not serve the window the "
                        "descriptor declares");
        return;
    }
    canonical_ = canonical;
    window_parsed_ = std::move(*admitted);
    window_ = core::format_version_window(window_parsed_);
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
    // `0` is the sentinel a client sends when it stated no version, never a
    // version to admit. Everything else is decided by the single set derived at
    // binding, which is also the text status advertises, so the two cannot
    // disagree.
    return protocol != 0U &&
           window_parsed_.accepts(static_cast<std::int64_t>(protocol));
}

auto provider_protocol::accepted_versions() const noexcept -> std::string_view {
    return window_;
}

auto provider_protocol::game_version() const noexcept -> std::string_view {
    // The descriptor names a protocol number, not a release; the facade is what
    // maps that number to the release its wire format belongs to. A provider
    // bound to a different protocol with translation capability serves versions
    // this build's facade does not name, so its release stays unclaimed rather
    // than guessed.
    return canonical_ == refrain::protocol::protocol_number
               ? refrain::protocol::game_release
               : std::string_view{};
}

auto make_provider_protocol(
    std::unique_ptr<services::net_protocol::provider> provider)
    -> std::unique_ptr<net::protocol_codec> {
    return std::make_unique<provider_protocol>(std::move(provider));
}

} // namespace refrain::server
