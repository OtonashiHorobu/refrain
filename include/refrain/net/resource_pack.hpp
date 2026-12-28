// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

// Resource-pack delivery: turns a composed content pack into the packets that
// announce or withdraw it, and publishes the archive bytes a client downloads.
//
// Identity comes from the delivered bytes. `data::compose_resource_pack`
// produces the same archive for the same layers regardless of mount order, and
// its hash is the SHA-1 of exactly those bytes, so the pack UUID and the digest
// a client compares against both follow from content alone. Two rebuilds of
// unchanged content therefore produce no protocol traffic.
//
// The protocol delivers a URL, not archive bytes: `resource_pack_push` names
// where the client fetches the pack. Publishing therefore has to place the
// archive where that URL reaches it, which is what `resource_pack_publisher`
// does for the server's own resource-pack directory. The server does not run a
// general HTTP listener; serving the directory is the operator's job, exactly
// as it is for a reference server, and an unreachable URL surfaces as the
// client's own `invalid_url` or `failed_download` acknowledgement.

#include <refrain/core/error.hpp>
#include <refrain/data/resource_pack.hpp>
#include <refrain/net/base.hpp>
#include <refrain/net/wire.hpp>
#include <refrain/protocol/current.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace refrain::net {

/// One delivered pack: the fields `resource_pack_push` carries, derived from
/// the archive rather than from configuration, so the same content produces the
/// same announcement on every host.
struct resource_pack_descriptor {
    /// Stable identity of exactly these bytes, derived from the content hash. A
    /// pack that legitimately contains no entries has no digest to compare
    /// against, so it is given a fixed identifier and an empty digest; a client
    /// treats that as the empty pack and loads no resources.
    uuid id{};
    /// Lowercase 40-character SHA-1 hex of the archive. The protocol field is
    /// limited to 40 characters, and the reference client treats a digest of
    /// any other length as a failed download.
    std::string hash{};
    /// Where the client fetches the archive.
    std::string url{};
    /// Whether a client must load the pack to play. A client that declines a
    /// required pack is disconnected; otherwise it may play without it.
    bool required{false};
    /// Optional prompt shown with the download request, as a translatable
    /// component so its text follows the client's own locale.
    std::optional<text_component> prompt{};

    /// Pack identifier and digest for one composed pack.
    [[nodiscard]] static auto describe(const data::composed_resource_pack &pack)
        -> resource_pack_descriptor;
};

/// The configuration-phase and play-phase encodings of one pack announcement.
/// The two states carry the same fields from distinct packet tables, so each
/// needs its own encoded copy and a host sends whichever matches the state a
/// connection is in.
struct resource_pack_push_packets {
    std::vector<std::byte> configuration{};
    std::vector<std::byte> play{};
};

/// The configuration-phase and play-phase encodings of one pack withdrawal.
struct resource_pack_pop_packets {
    std::vector<std::byte> configuration{};
    std::vector<std::byte> play{};
};

/// The announcement the network server holds and delivers: the descriptor it
/// derived from the composed archive, plus its already-encoded push bodies for
/// both protocol states. A host that composes packs builds one of these through
/// `resource_pack_publisher::publish` and hands it to the server; the server
/// sends the copy matching each connection's state and pops the pack it
/// replaces when the announcement changes.
struct resource_pack_announcement {
    resource_pack_descriptor descriptor{};
    resource_pack_push_packets push{};
};

/// Encode one announcement from a descriptor. Fails for the same reasons as
/// `encode_resource_pack_push`, so a host can drop the announcement and keep
/// running rather than deliver a pack no client can fetch.
[[nodiscard]] auto
make_resource_pack_announcement(const resource_pack_descriptor &descriptor)
    -> result<resource_pack_announcement>;

/// Encode `resource_pack_push` for both protocol states. Fails when a field
/// cannot be represented on the wire, because a client that received a
/// truncated or malformed announcement reports a failed reload it cannot
/// explain to the operator.
[[nodiscard]] auto
encode_resource_pack_push(const resource_pack_descriptor &descriptor)
    -> result<resource_pack_push_packets>;

/// Encode `resource_pack_pop` for both protocol states. An absent identifier
/// withdraws every pack the client holds, which is the correct form when a
/// server stops delivering packs altogether.
[[nodiscard]] auto encode_resource_pack_pop(std::optional<uuid> id)
    -> result<resource_pack_pop_packets>;

/// Derive the download URL for an archive named `file_name` inside the served
/// directory. A configured `base_url` (scheme included, e.g.
/// `https://cdn.example.com/packs`) is joined with the file name; with no base
/// URL, a bare `host` yields the reference server's own shape
/// `https://<host>/<file_name>`, so naming a public host needs no second
/// setting. Fails when a base URL carries no scheme, because the client would
/// otherwise be sent an address it cannot fetch.
[[nodiscard]] auto resource_pack_url(std::string_view base_url,
                                     std::string_view host,
                                     const std::filesystem::path &file_name)
    -> result<std::string>;

/// Publishes composed packs to one directory and derives the packets that
/// announce them. Bounded to a single archive file, which is the pack the
/// server actually delivers; a host that mirrors archives elsewhere can encode
/// packets from a `resource_pack_descriptor` directly and never needs this
/// type.
class [[gnu::visibility("default")]] resource_pack_publisher final {
  public:
    /// `directory` receives the archive under its content-hash name. It must be
    /// reachable at `url`, because a client fetches the pack from that address
    /// rather than from the connection. An empty `directory` publishes nothing
    /// to disk and only encodes the announcement, for a host that places the
    /// archive itself.
    resource_pack_publisher(std::filesystem::path directory, std::string url,
                            bool required,
                            std::optional<text_component> prompt);

    /// What one publication decided.
    struct published {
        /// Announcement packets; empty when the pack was withdrawn instead of
        /// published.
        std::optional<resource_pack_push_packets> push{};
        /// Withdrawal of the previously published pack, when there was one and
        /// it is no longer delivered. The protocol pushes a stack of packs, so
        /// a replacement has to pop the pack it replaces or the client keeps
        /// rendering both.
        std::optional<resource_pack_pop_packets> replaced{};
        /// The announcement to deliver, when a pack was published. Derived from
        /// the bytes actually written to the delivery directory, so the digest
        /// on the wire always matches what a client fetches.
        std::optional<resource_pack_announcement> announcement{};
        /// Content hash now published, empty when nothing is published.
        std::string hash{};
    };

    /// Publish `pack`, replacing any archive this instance wrote, and encode
    /// the announcement. A pack with no entries withdraws the current pack
    /// instead: an empty archive is a download a client cannot use.
    ///
    /// A write failure is returned with nothing published, so a caller cannot
    /// announce bytes no client could fetch; `replaced` in that case still
    /// carries the withdrawal of the old archive when the new one removed it,
    /// which the caller sends before reporting the failure.
    [[nodiscard]] auto publish(const data::composed_resource_pack &pack)
        -> result<published>;

    /// Remove the published archive and encode its withdrawal. Safe to call
    /// when nothing is published.
    [[nodiscard]] auto withdraw() -> result<resource_pack_pop_packets>;

    /// Descriptor of the archive currently published, empty when nothing is.
    /// A host builds the announcement it hands to the network server from this,
    /// so the wire identity always matches the bytes actually on disk.
    [[nodiscard]] auto descriptor() const noexcept
        -> const std::optional<resource_pack_descriptor> & {
        return descriptor_;
    }

    [[nodiscard]] auto url() const noexcept -> const std::string & {
        return url_;
    }
    [[nodiscard]] auto required() const noexcept -> bool { return required_; }
    /// The archive this instance wrote, empty when nothing is published. Only
    /// this file is ever removed, so an archive a host placed by hand stays.
    [[nodiscard]] auto path() const noexcept -> const std::filesystem::path & {
        return path_;
    }
    [[nodiscard]] auto published_id() const noexcept -> std::optional<uuid> {
        return id_;
    }

  private:
    std::filesystem::path directory_{};
    std::string url_{};
    bool required_{false};
    std::optional<text_component> prompt_{};
    std::filesystem::path path_{};
    std::optional<uuid> id_{};
    std::optional<resource_pack_descriptor> descriptor_{};
};

/// A serverbound resource-pack acknowledgement, normalised across the two
/// protocol states: configuration carries a validated action enum, play carries
/// a raw integer.
struct resource_pack_ack {
    uuid id{};
    protocol::current::common::resource_pack_action action{};
    /// True when the client will send nothing further for this pack, so the
    /// server may release whatever it was holding for it.
    bool terminal{false};
    /// True when the player actively declined the pack. This is the only
    /// answer the reference server treats as grounds to disconnect a
    /// connection that required the pack: a failed download, invalid url or
    /// failed reload means the client tried and the cause is on the operator's
    /// side, and a discarded pack means the client dropped it without the
    /// player refusing, so none of those ends a session.
    bool declined{false};
};

/// Interpret a configuration-phase acknowledgement whose action the contract
/// already bounded.
[[nodiscard]] constexpr auto classify_resource_pack_ack(
    uuid id, protocol::current::common::resource_pack_action action)
    -> resource_pack_ack;

/// Interpret a play-phase acknowledgement. The play packet carries a raw
/// integer, so a value outside the defined range is reported as discarded,
/// which is terminal: a malformed or newer answer must not leave the server
/// waiting for one the client will never send.
[[nodiscard]] constexpr auto classify_resource_pack_ack(uuid id,
                                                        std::uint32_t action)
    -> resource_pack_ack;

/// True when a connection must be dropped because it refused a required pack.
/// Only a decline is grounds to disconnect: a failed download or reload means
/// the client tried, which is an operator problem rather than the player's.
[[nodiscard]] constexpr auto
resource_pack_refusal_disconnects(const resource_pack_descriptor &descriptor,
                                  const resource_pack_ack &ack) -> bool {
    return descriptor.required && ack.declined;
}

constexpr auto classify_resource_pack_ack(
    uuid id, protocol::current::common::resource_pack_action action)
    -> resource_pack_ack {
    using enum protocol::current::common::resource_pack_action;
    resource_pack_ack ack{};
    ack.id = id;
    ack.action = action;
    // The reference client sends `accepted` and `downloaded` as progress
    // reports and follows them with a terminal answer, so only those two keep
    // the server waiting.
    ack.terminal = action != accepted && action != downloaded;
    ack.declined = action == declined;
    return ack;
}

constexpr auto classify_resource_pack_ack(uuid id, std::uint32_t action)
    -> resource_pack_ack {
    using enum protocol::current::common::resource_pack_action;
    constexpr std::uint32_t last_defined{static_cast<std::uint32_t>(discarded)};
    const bool known{action <= last_defined};
    return classify_resource_pack_ack(
        id, known
                ? static_cast<protocol::current::common::resource_pack_action>(
                      action)
                : discarded);
}

} // namespace refrain::net
