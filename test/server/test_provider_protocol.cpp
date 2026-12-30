// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// The provider adapter is the seam between the network session's shared send
// and a `refrain:net.protocol` provider. A provider that exposes the broadcast
// extension must receive one call for a cohort; one that does not must keep the
// per-recipient fallback. Both are observed on a fake provider vtable.

#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/services/net_protocol_abi.h>
#include <refrain/core/version_window.hpp>
#include <refrain/net/java777_codec.hpp>
#include <refrain/net/protocol_current.hpp>
#include <refrain/server/provider_protocol.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace net_protocol = refrain::services::net_protocol;

struct fake_state {
    std::size_t shared_calls{0};
    std::size_t single_calls{0};
    std::vector<std::uint64_t> connections{};
    std::uint32_t packet_id{0};
    std::vector<std::byte> payload{};
};

[[nodiscard]] auto
copy_payload(const refrain_services_net_protocol_packet_view *packet)
    -> std::vector<std::byte> {
    const auto bytes{refrain::contracts::as_bytes(packet->payload)};
    return std::vector<std::byte>{
        reinterpret_cast<const std::byte *>(bytes.data()),
        reinterpret_cast<const std::byte *>(bytes.data()) + bytes.size()};
}

refrain_status
fake_send_shared(void *self,
                 refrain_services_net_protocol_slice_connection_ref connections,
                 const refrain_services_net_protocol_packet_view *packet) {
    if (packet == nullptr) {
        return REFRAIN_SERVICES_NET_PROTOCOL_PROTOCOL_ERROR_MALFORMED_PACKET;
    }
    auto &state{*static_cast<fake_state *>(self)};
    ++state.shared_calls;
    state.connections.clear();
    for (std::uint64_t index{0}; index < connections.len; ++index) {
        state.connections.push_back(connections.data[index].connection);
    }
    state.packet_id = packet->packet_id;
    state.payload = copy_payload(packet);
    return REFRAIN_STATUS_OK;
}

refrain_status
fake_send_packet(void *self, std::uint64_t connection,
                 const refrain_services_net_protocol_packet_view *packet) {
    if (packet == nullptr) {
        return REFRAIN_SERVICES_NET_PROTOCOL_PROTOCOL_ERROR_MALFORMED_PACKET;
    }
    auto &state{*static_cast<fake_state *>(self)};
    ++state.single_calls;
    state.connections.push_back(connection);
    state.packet_id = packet->packet_id;
    state.payload = copy_payload(packet);
    return REFRAIN_STATUS_OK;
}

const refrain_services_net_protocol_broadcast_codec_vtable broadcast_vtable{
    REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_VTABLE_SIZE,
    &fake_send_shared,
};

refrain_status query_broadcast(void *self, refrain_str id,
                               std::uint32_t min_version,
                               refrain_extension_ref *out) {
    if (out == nullptr ||
        refrain::contracts::as_string_view(id) !=
            REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ID) {
        return REFRAIN_EXTENSION_NOT_FOUND;
    }
    if (min_version >
        ((REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ABI_MAJOR << 16U) |
         REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ABI_MINOR)) {
        return REFRAIN_EXTENSION_VERSION_MISMATCH;
    }
    out->struct_size = REFRAIN_EXTENSION_REF_SIZE;
    out->abi_major = REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ABI_MAJOR;
    out->abi_minor = REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ABI_MINOR;
    out->abi_patch = REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ABI_PATCH;
    out->id = refrain::contracts::to_borrowed(
        REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ID);
    out->vtable = &broadcast_vtable;
    out->self = self;
    return REFRAIN_STATUS_OK;
}

refrain_status query_without_broadcast(void *, refrain_str, std::uint32_t,
                                       refrain_extension_ref *) {
    return REFRAIN_EXTENSION_NOT_FOUND;
}

/// The provider keeps a borrowed pointer to its vtable, so the table has to
/// outlive the adapter; one static table per extension shape does that.
[[nodiscard]] auto make_table(bool broadcast)
    -> const refrain_services_net_protocol_vtable & {
    const auto build = [broadcast](auto query) {
        refrain_services_net_protocol_vtable table{};
        table.struct_size = static_cast<std::uint32_t>(
            sizeof(refrain_services_net_protocol_vtable));
        table.abi_major = REFRAIN_SERVICES_NET_PROTOCOL_ABI_MAJOR;
        table.abi_minor = REFRAIN_SERVICES_NET_PROTOCOL_ABI_MINOR;
        table.abi_patch = REFRAIN_SERVICES_NET_PROTOCOL_ABI_PATCH;
        table.send_packet = &fake_send_packet;
        table.query_extension = query;
        return table;
    };
    static const auto with_broadcast{build(&query_broadcast)};
    static const auto without_broadcast{build(&query_without_broadcast)};
    return broadcast ? with_broadcast : without_broadcast;
}

[[nodiscard]] auto make_provider(fake_state &state, bool broadcast)
    -> std::unique_ptr<net_protocol::provider> {
    return std::make_unique<net_protocol::provider>(make_table(broadcast),
                                                    &state);
}

/// A provider that owns a real protocol-777 codec, so the shared path can be
/// compared with a per-recipient encode byte for byte.
struct codec_state {
    refrain::protocol::java777_codec codec{};
};

refrain_status codec_send_shared(
    void *self, refrain_services_net_protocol_slice_connection_ref connections,
    const refrain_services_net_protocol_packet_view *packet) {
    auto &state{*static_cast<codec_state *>(self)};
    std::vector<std::uint64_t> cohort{};
    cohort.reserve(static_cast<std::size_t>(connections.len));
    for (std::uint64_t index{0}; index < connections.len; ++index) {
        cohort.push_back(connections.data[index].connection);
    }
    const auto payload{refrain::contracts::as_bytes(packet->payload)};
    auto sent{state.codec.send_shared_packet(
        cohort, packet->packet_id,
        std::span<const std::byte>{
            reinterpret_cast<const std::byte *>(payload.data()),
            payload.size()})};
    return sent ? REFRAIN_STATUS_OK
                : REFRAIN_SERVICES_NET_PROTOCOL_PROTOCOL_ERROR_MALFORMED_PACKET;
}

refrain_status
codec_send_packet(void *self, std::uint64_t connection,
                  const refrain_services_net_protocol_packet_view *packet) {
    auto &state{*static_cast<codec_state *>(self)};
    const auto payload{refrain::contracts::as_bytes(packet->payload)};
    auto sent{state.codec.send_packet(
        connection, packet->packet_id,
        std::span<const std::byte>{
            reinterpret_cast<const std::byte *>(payload.data()),
            payload.size()})};
    return sent ? REFRAIN_STATUS_OK
                : REFRAIN_SERVICES_NET_PROTOCOL_PROTOCOL_ERROR_MALFORMED_PACKET;
}

std::uint8_t
codec_take_outbound(void *self, std::uint64_t connection,
                    refrain_services_net_protocol_frame_chunk *out) {
    std::span<const std::byte> data{};
    if (!static_cast<codec_state *>(self)->codec.take_outbound(connection,
                                                               data)) {
        return 0;
    }
    out->struct_size = REFRAIN_SERVICES_NET_PROTOCOL_FRAME_CHUNK_SIZE;
    out->data = refrain::contracts::to_borrowed(std::span<const std::uint8_t>{
        reinterpret_cast<const std::uint8_t *>(data.data()), data.size()});
    return 1;
}

const refrain_services_net_protocol_broadcast_codec_vtable
    codec_broadcast_vtable{
        REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_VTABLE_SIZE,
        &codec_send_shared,
};

refrain_status query_codec_broadcast(void *self, refrain_str id,
                                     std::uint32_t min_version,
                                     refrain_extension_ref *out) {
    if (out == nullptr ||
        refrain::contracts::as_string_view(id) !=
            REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ID) {
        return REFRAIN_EXTENSION_NOT_FOUND;
    }
    if (min_version >
        ((REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ABI_MAJOR << 16U) |
         REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ABI_MINOR)) {
        return REFRAIN_EXTENSION_VERSION_MISMATCH;
    }
    out->struct_size = REFRAIN_EXTENSION_REF_SIZE;
    out->abi_major = REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ABI_MAJOR;
    out->abi_minor = REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ABI_MINOR;
    out->abi_patch = REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ABI_PATCH;
    out->id = refrain::contracts::to_borrowed(
        REFRAIN_SERVICES_NET_PROTOCOL_BROADCAST_CODEC_ID);
    out->vtable = &codec_broadcast_vtable;
    out->self = self;
    return REFRAIN_STATUS_OK;
}

[[nodiscard]] auto make_codec_table()
    -> const refrain_services_net_protocol_vtable & {
    const auto build = [] {
        refrain_services_net_protocol_vtable table{};
        table.struct_size = static_cast<std::uint32_t>(
            sizeof(refrain_services_net_protocol_vtable));
        table.abi_major = REFRAIN_SERVICES_NET_PROTOCOL_ABI_MAJOR;
        table.abi_minor = REFRAIN_SERVICES_NET_PROTOCOL_ABI_MINOR;
        table.abi_patch = REFRAIN_SERVICES_NET_PROTOCOL_ABI_PATCH;
        table.send_packet = &codec_send_packet;
        table.take_outbound = &codec_take_outbound;
        table.query_extension = &query_codec_broadcast;
        return table;
    };
    static const auto table{build()};
    return table;
}

/// A provider that declares version identity: a descriptor with a canonical
/// number, an advertised window and a capability list, plus a predicate that
/// decides acceptance. The predicate refuses the low part of the window (and
/// optionally everything) so the tests can observe which part of the
/// declaration survives the adapter's derivation.
struct identity_state {
    std::uint32_t canonical{777U};
    std::string window{"762-777"};
    std::string capabilities{"frame-compression,registry-sync"};
    std::size_t predicate_calls{0};
    std::uint32_t predicate_low{770U};
    bool refuse_everything{false};
};

void identity_descriptor(
    void *self, refrain_services_net_protocol_protocol_descriptor *out) {
    if (out == nullptr) {
        return;
    }
    auto &state{*static_cast<identity_state *>(self)};
    *out = net_protocol::make_protocol_descriptor();
    static constexpr std::string_view family{"minecraft-java"};
    out->edition = REFRAIN_SERVICES_NET_PROTOCOL_PROTOCOL_EDITION_JAVA;
    out->family = refrain::contracts::to_borrowed(family);
    out->canonical_version = state.canonical;
    out->accepted_versions = refrain::contracts::to_borrowed(
        std::string_view{state.window.data(), state.window.size()});
    out->capabilities = refrain::contracts::to_borrowed(
        std::string_view{state.capabilities.data(), state.capabilities.size()});
    out->transport_protocol = 0U;
    out->requires_stream = 1;
}

std::uint32_t identity_protocol_id(void *self) {
    return static_cast<identity_state *>(self)->canonical;
}

std::uint8_t identity_accepts_version(void *self, std::uint32_t protocol) {
    auto &state{*static_cast<identity_state *>(self)};
    ++state.predicate_calls;
    if (state.refuse_everything) {
        return 0U;
    }
    // Deliberately narrower than the advertised window: versions below
    // `predicate_low` are refused even though the window lists them.
    return protocol >= state.predicate_low && protocol <= 777U ? 1U : 0U;
}

refrain_status
identity_send_packet(void *, std::uint64_t,
                     const refrain_services_net_protocol_packet_view *) {
    return REFRAIN_STATUS_OK;
}

refrain_status identity_query_none(void *, refrain_str, std::uint32_t,
                                   refrain_extension_ref *) {
    return REFRAIN_EXTENSION_NOT_FOUND;
}

/// `truncated` models an older provider: the identity slots exist in the table
/// layout but the reported `struct_size` stops before them.
[[nodiscard]] auto make_identity_provider(identity_state &state,
                                          bool with_predicate = true,
                                          bool truncated = false)
    -> std::unique_ptr<net_protocol::provider> {
    const auto build = [](const bool predicate, const bool short_table) {
        refrain_services_net_protocol_vtable table{};
        table.abi_major = REFRAIN_SERVICES_NET_PROTOCOL_ABI_MAJOR;
        table.abi_minor = REFRAIN_SERVICES_NET_PROTOCOL_ABI_MINOR;
        table.abi_patch = REFRAIN_SERVICES_NET_PROTOCOL_ABI_PATCH;
        table.descriptor = &identity_descriptor;
        table.protocol_id = &identity_protocol_id;
        table.accepts_version = predicate ? &identity_accepts_version : nullptr;
        table.send_packet = &identity_send_packet;
        table.query_extension = &identity_query_none;
        table.struct_size =
            short_table
                ? offsetof(refrain_services_net_protocol_vtable, descriptor)
                : static_cast<std::uint32_t>(
                      sizeof(refrain_services_net_protocol_vtable));
        return table;
    };
    static const auto complete{build(true, false)};
    static const auto without_predicate{build(false, false)};
    static const auto truncated_table{build(true, true)};
    const auto &table{truncated        ? truncated_table
                      : with_predicate ? complete
                                       : without_predicate};
    return std::make_unique<net_protocol::provider>(table, &state);
}

suite<"server/provider-protocol"> provider_protocol_tests = [] {
    "a broadcast provider receives one call for the whole cohort"_test = [] {
        fake_state state{};
        refrain::server::provider_protocol adapter{make_provider(state, true)};
        constexpr std::array<std::uint64_t, 3> cohort{7, 8, 9};
        constexpr std::array payload{std::byte{0x2C}, std::byte{0x01},
                                     std::byte{0x02}};
        const auto sent{adapter.send_shared_packet(cohort, 0x2CU, payload)};
        expect(sent.has_value());
        expect(state.shared_calls == 1U);
        expect(state.single_calls == 0U);
        expect(state.connections == std::vector<std::uint64_t>{7, 8, 9});
        expect(state.packet_id == 0x2CU);
        expect(state.payload ==
               std::vector<std::byte>{payload.begin(), payload.end()});
    };

    "a provider without the extension keeps the per-recipient fallback"_test =
        [] {
            fake_state state{};
            refrain::server::provider_protocol adapter{
                make_provider(state, false)};
            constexpr std::array<std::uint64_t, 2> cohort{4, 5};
            constexpr std::array payload{std::byte{0x11}, std::byte{0x22}};
            const auto sent{adapter.send_shared_packet(cohort, 0x11U, payload)};
            expect(sent.has_value());
            expect(state.shared_calls == 0U);
            expect(state.single_calls == 2U);
            expect(state.connections == std::vector<std::uint64_t>{4, 5});
        };

    "a shared send frames the same bytes as a per-recipient send"_test = [] {
        constexpr std::array<std::uint64_t, 3> cohort{101, 102, 103};
        constexpr std::array payload{std::byte{0x2C}, std::byte{0x11},
                                     std::byte{0x22}, std::byte{0x33}};
        // Compression is on, so the comparison exercises the frame format,
        // not just the packet body.
        constexpr std::int32_t threshold{0};

        codec_state shared_state{};
        for (const auto connection : cohort) {
            shared_state.codec.create_connection(connection);
            expect(static_cast<bool>(
                shared_state.codec.set_compression(connection, threshold)));
        }
        refrain::server::provider_protocol adapter{
            std::make_unique<net_protocol::provider>(make_codec_table(),
                                                     &shared_state)};
        const auto sent{adapter.send_shared_packet(cohort, 0x2CU, payload)};
        expect(sent.has_value());

        refrain::protocol::java777_codec reference{};
        for (const auto connection : cohort) {
            reference.create_connection(connection);
            expect(static_cast<bool>(
                reference.set_compression(connection, threshold)));
            expect(static_cast<bool>(
                reference.send_packet(connection, 0x2CU, payload)));
        }

        for (const auto connection : cohort) {
            std::span<const std::byte> shared{};
            expect(shared_state.codec.take_outbound(connection, shared));
            std::span<const std::byte> expected{};
            expect(reference.take_outbound(connection, expected));
            expect(shared.size() == expected.size());
            expect(std::equal(shared.begin(), shared.end(), expected.begin(),
                              expected.end()));
        }
    };

    "an empty cohort sends nothing"_test = [] {
        fake_state state{};
        refrain::server::provider_protocol adapter{make_provider(state, true)};
        constexpr std::array<std::byte, 1> payload{std::byte{0x01}};
        const auto sent{adapter.send_shared_packet({}, 0x01U, payload)};
        expect(sent.has_value());
        expect(state.shared_calls == 0U);
        expect(state.single_calls == 0U);
    };

    "an adapter with no version slots declares no identity"_test = [] {
        // The tables above leave `descriptor` null, which is what an older
        // provider looks like. The adapter must then claim nothing: a guessed
        // canonical number would let a client that cannot speak this wire
        // format through the handshake.
        fake_state state{};
        refrain::server::provider_protocol adapter{make_provider(state, false)};
        expect(adapter.canonical_protocol() == 0U);
        expect(adapter.accepted_versions().empty());
        expect(adapter.game_version().empty());
        expect(!adapter.accepts_protocol(777U));
        expect(!adapter.accepts_protocol(0U));
    };

    "version identity is derived from the provider descriptor"_test = [] {
        identity_state state{};
        refrain::server::provider_protocol adapter{
            make_identity_provider(state)};
        // The descriptor declares 762-777, but this build's session shell
        // encodes only the facade's wire format, and the provider declares no
        // translation capability, so the admitted set is the part of that
        // declaration the shell can actually serve. The release name comes from
        // the facade mapping of the canonical number, not from the descriptor,
        // which has no release field.
        expect(adapter.canonical_protocol() == 777U);
        expect(adapter.accepted_versions() == std::string_view{"777"});
        expect(adapter.game_version() ==
               std::string_view{refrain::protocol::game_release});
    };

    "the provider predicate narrows the advertised window"_test = [] {
        identity_state state{};
        state.capabilities = "frame-compression,protocol-translation";
        state.predicate_low = 776U;
        refrain::server::provider_protocol adapter{
            make_identity_provider(state)};
        // A translation-capable provider is not bound to the shell's format, so
        // its full declared window is considered; each candidate is then put to
        // the provider's own predicate, and only what it serves is advertised.
        expect(adapter.canonical_protocol() == 777U);
        // The kept versions are adjacent, so the advertised text is the range
        // that states them, not one entry per confirmed version.
        expect(adapter.accepted_versions() == std::string_view{"776-777"});
        expect(adapter.accepts_protocol(776U));
        expect(adapter.accepts_protocol(777U));
        expect(!adapter.accepts_protocol(775U));
        expect(!adapter.accepts_protocol(778U));
        expect(state.predicate_calls == 16U);
    };

    "the advertised text and the handshake share one decision"_test = [] {
        identity_state state{};
        refrain::server::provider_protocol adapter{
            make_identity_provider(state)};
        // Whatever the window text says is exactly what acceptance does, so a
        // status reply cannot invite a client the handshake would disconnect.
        const auto advertised{std::string{adapter.accepted_versions()}};
        for (const auto candidate : {762U, 770U, 776U, 777U, 778U}) {
            const auto admitted{
                refrain::core::parse_version_window(advertised)
                    .value_or(refrain::core::version_window{})
                    .accepts(static_cast<std::int64_t>(candidate))};
            expect(adapter.accepts_protocol(candidate) == admitted);
        }
    };

    "a predicate refusing the canonical version yields no identity"_test = [] {
        identity_state state{};
        state.refuse_everything = true;
        refrain::server::provider_protocol adapter{
            make_identity_provider(state)};
        // The descriptor declares a canonical number the predicate then
        // refuses: the two contract sources contradict each other, so nothing
        // is advertised or accepted rather than half of a promise kept.
        expect(adapter.canonical_protocol() == 0U);
        expect(adapter.accepted_versions().empty());
        expect(adapter.game_version().empty());
        expect(!adapter.accepts_protocol(777U));
        expect(!adapter.accepts_protocol(762U));
    };

    "the sentinel version zero is refused without consulting the window"_test =
        [] {
            identity_state state{};
            refrain::server::provider_protocol adapter{
                make_identity_provider(state)};
            // Zero is a caller's missing version, never a real one, so it is
            // refused before the derived window is consulted. The single probe
            // counted here is the binding-time verification of the canonical
            // version, not this call.
            expect(!adapter.accepts_protocol(0U));
            expect(state.predicate_calls == 1U);
        };

    "a declared window decides when the provider has no predicate"_test = [] {
        identity_state state{};
        state.window = "776-777";
        state.capabilities = "protocol-translation";
        refrain::server::provider_protocol adapter{
            make_identity_provider(state, false)};
        // Without a predicate slot the declared window is the whole contract,
        // parsed once at binding time; it is not silently narrowed to the
        // canonical number.
        expect(adapter.accepted_versions() == std::string_view{"776-777"});
        expect(adapter.accepts_protocol(776U));
        expect(adapter.accepts_protocol(777U));
        expect(!adapter.accepts_protocol(775U));
        expect(!adapter.accepts_protocol(778U));
    };

    "an unparsable window declaration yields no identity"_test = [] {
        identity_state state{};
        state.window = "777-770";
        refrain::server::provider_protocol adapter{
            make_identity_provider(state, false)};
        // Fail closed: a malformed declaration must not be read as an empty
        // window that accepts everything, nor quietly replaced by the canonical
        // number alone, because the provider meant to serve a range.
        expect(adapter.canonical_protocol() == 0U);
        expect(adapter.accepted_versions().empty());
        expect(!adapter.accepts_protocol(777U));
        expect(!adapter.accepts_protocol(770U));
    };

    "an empty window declaration falls back to the canonical number"_test = [] {
        identity_state state{};
        state.window.clear();
        refrain::server::provider_protocol adapter{
            make_identity_provider(state, false)};
        // A provider that names a canonical version but declares no window
        // means exactly that version, and the derivation makes it explicit so
        // status advertises the single number it will honour.
        expect(adapter.canonical_protocol() == 777U);
        expect(adapter.accepted_versions() == std::string_view{"777"});
        expect(adapter.accepts_protocol(777U));
        expect(!adapter.accepts_protocol(776U));
    };

    "a window reaching past any representable version yields no identity"_test =
        [] {
            // A hostile or mistaken descriptor claiming the whole 64-bit range
            // must not be walked version by version, and must not widen the
            // admitted set past the verification bound: the declaration is
            // rejected as malformed, so the adapter claims nothing.
            identity_state state{};
            state.window = "0-9223372036854775807";
            refrain::server::provider_protocol adapter{
                make_identity_provider(state)};
            expect(adapter.canonical_protocol() == 0U);
            expect(adapter.accepted_versions().empty());
            expect(!adapter.accepts_protocol(777U));
            expect(!adapter.accepts_protocol(0U));
            // A declaration is only verified version by version while it fits
            // the bound, so an enormous window costs no probe calls at all.
            expect(state.predicate_calls == 0U);
        };

    "a descriptor naming no canonical version yields no identity"_test = [] {
        identity_state state{};
        state.canonical = 0U;
        state.window = "770-777";
        refrain::server::provider_protocol adapter{
            make_identity_provider(state)};
        // A provider that declares no canonical protocol has no identity to
        // negotiate; the adapter does not invent one from the window or from
        // the predicate, so the composition fails at startup instead of after
        // clients connect.
        expect(adapter.canonical_protocol() == 0U);
        expect(adapter.accepted_versions().empty());
        expect(!adapter.accepts_protocol(777U));
        expect(!adapter.accepts_protocol(772U));
    };

    "a foreign protocol without translation capability yields no identity"_test =
        [] {
            // The shell encodes one wire format. A provider for a different
            // protocol that does not say it translates packets cannot be served
            // by this build, so the adapter claims nothing rather than
            // negotiating a version whose bytes it cannot produce.
            identity_state state{};
            state.canonical = 764U;
            state.window = "764";
            state.predicate_low = 764U;
            refrain::server::provider_protocol adapter{
                make_identity_provider(state)};
            expect(adapter.canonical_protocol() == 0U);
            expect(adapter.accepted_versions().empty());
            expect(adapter.game_version().empty());
            expect(!adapter.accepts_protocol(764U));
        };

    "a translation-capable provider keeps its own window"_test = [] {
        // Declaring `protocol-translation` means the provider converts between
        // versions, so the shell's format is no longer a bound on what it can
        // serve and the declared window survives untouched.
        identity_state state{};
        state.canonical = 764U;
        state.window = "762-777";
        state.capabilities = "protocol-translation,registry-sync";
        state.predicate_low = 762U;
        refrain::server::provider_protocol adapter{
            make_identity_provider(state)};
        expect(adapter.canonical_protocol() == 764U);
        expect(adapter.accepted_versions() == std::string_view{"762-777"});
        expect(adapter.accepts_protocol(762U));
        expect(adapter.accepts_protocol(777U));
        expect(!adapter.accepts_protocol(761U));
        // A release name this build does not map stays unclaimed rather than
        // guessed from a neighbouring version.
        expect(adapter.game_version().empty());
    };

    "a window wider than the verification bound yields no identity"_test = [] {
        // Every candidate has to be put to the provider's predicate, so a
        // declaration beyond the bound is unverified rather than advertised on
        // trust.
        identity_state state{};
        state.window = "1-100000";
        state.capabilities = "protocol-translation";
        refrain::server::provider_protocol adapter{
            make_identity_provider(state)};
        expect(adapter.canonical_protocol() == 0U);
        expect(adapter.accepted_versions().empty());
        expect(!adapter.accepts_protocol(777U));
        expect(state.predicate_calls == 0U);
    };

    "a truncated vtable declares no identity"_test = [] {
        identity_state state{};
        refrain::server::provider_protocol adapter{
            make_identity_provider(state, true, true)};
        // An older provider reports a smaller `struct_size` than the current
        // vtable: reading its slots would be out-of-bounds, so the adapter
        // treats it as declaring nothing.
        expect(adapter.canonical_protocol() == 0U);
        expect(adapter.accepted_versions().empty());
        expect(!adapter.accepts_protocol(777U));
    };
};

} // namespace
