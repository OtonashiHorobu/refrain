// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/io.hpp>
#include <refrain/net/frame.hpp>
#include <refrain/net/primitives.hpp>
#include <refrain/net/resource_pack.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace refrain::net {
namespace {

namespace config_cb = ::refrain::protocol::current::configuration::clientbound;
namespace play_cb = ::refrain::protocol::current::play::clientbound;

/// A wire field the client cannot act on. Naming the field is what makes the
/// error actionable: the operator can trace it to the pack entry or setting
/// that produced it.
[[nodiscard]] auto unusable(std::string_view subject) -> error {
    return make_error(error_code::invalid_argument,
                      fmt::format("resource pack: {} is not usable", subject));
}

/// Reject a body whose framed form would exceed the protocol frame limit. A
/// client reading a truncated announcement fails the whole connection instead
/// of reporting which field was too long, so the bound is checked before
/// sending.
[[nodiscard]] auto frame_fits(const std::vector<std::byte> &body) -> status {
    const auto needed{body.size() +
                      varint_size(static_cast<std::uint32_t>(body.size()))};
    if (needed > max_frame_length) {
        return std::unexpected{make_error(
            error_code::limit_exceeded,
            fmt::format("resource pack: the push packet is {} bytes, "
                        "above the {} byte frame limit",
                        body.size(), max_frame_length))};
    }
    return status_ok();
}

[[nodiscard]] auto is_sha1_hex(std::string_view text) noexcept -> bool {
    if (text.size() != 40U) {
        return false;
    }
    return std::ranges::all_of(text, [](char character) {
        return (character >= '0' && character <= '9') ||
               (character >= 'a' && character <= 'f');
    });
}

[[nodiscard]] auto scheme_of(std::string_view url) noexcept
    -> std::string_view {
    const auto found{url.find("://")};
    return found == std::string_view::npos ? std::string_view{}
                                           : url.substr(0, found + 3U);
}

} // namespace

auto resource_pack_descriptor::describe(
    const data::composed_resource_pack &pack) -> resource_pack_descriptor {
    resource_pack_descriptor descriptor{};
    if (pack.bytes().empty()) {
        // The all-zero identifier with an empty digest is what the protocol
        // reserves for "no pack": a client holding that pair loads no resources
        // and reports it as the empty pack.
        return descriptor;
    }
    // The identifier is a name UUID over the content digest, so the same bytes
    // produce the same identifier on every host and rebuild, which is what lets
    // a client treat a republished pack as an update to the pack it already has
    // instead of a second pack.
    descriptor.hash = pack.hash();
    std::ranges::copy(data::resource_pack_id(descriptor.hash),
                      descriptor.id.bytes.begin());
    return descriptor;
}

auto encode_resource_pack_push(const resource_pack_descriptor &descriptor)
    -> result<resource_pack_push_packets> {
    if (descriptor.url.size() > max_string_bytes) {
        return std::unexpected{unusable("the download url")};
    }
    // The reference client accepts only an empty digest or a 40-character
    // lowercase SHA-1 hex, and the wire field is bounded to 40 characters.
    if (!descriptor.hash.empty() && !is_sha1_hex(descriptor.hash)) {
        return std::unexpected{unusable("the content hash")};
    }
    if (descriptor.url.empty() != descriptor.hash.empty()) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "resource pack: the empty pack must carry both an empty "
                       "url and an empty digest")};
    }

    config_cb::resource_pack_push configuration{
        .id = descriptor.id,
        .url = descriptor.url,
        .hash = descriptor.hash,
        .required = descriptor.required,
        .prompt = descriptor.prompt,
    };
    play_cb::resource_pack_push play{
        .id = descriptor.id,
        .url = descriptor.url,
        .hash = descriptor.hash,
        .required = descriptor.required,
        .prompt = descriptor.prompt,
    };

    resource_pack_push_packets packets{};
    {
        auto body{encode_packet(config_cb::resource_pack_push::packet_id,
                                configuration,
                                config_cb::encode_resource_pack_push)};
        if (!body) {
            return std::unexpected{std::move(body.error())};
        }
        if (auto fits{frame_fits(*body)}; !fits) {
            return std::unexpected{std::move(fits.error())};
        }
        packets.configuration = std::move(*body);
    }
    {
        auto body{encode_packet(play_cb::resource_pack_push::packet_id, play,
                                play_cb::encode_resource_pack_push)};
        if (!body) {
            return std::unexpected{std::move(body.error())};
        }
        if (auto fits{frame_fits(*body)}; !fits) {
            return std::unexpected{std::move(fits.error())};
        }
        packets.play = std::move(*body);
    }
    return packets;
}

auto encode_resource_pack_pop(std::optional<uuid> id)
    -> result<resource_pack_pop_packets> {
    config_cb::resource_pack_pop configuration{.id = id};
    play_cb::resource_pack_pop play{.id = id};
    auto in_configuration{encode_packet(config_cb::resource_pack_pop::packet_id,
                                        configuration,
                                        config_cb::encode_resource_pack_pop)};
    if (!in_configuration) {
        return std::unexpected{std::move(in_configuration.error())};
    }
    auto in_play{encode_packet(play_cb::resource_pack_pop::packet_id, play,
                               play_cb::encode_resource_pack_pop)};
    if (!in_play) {
        return std::unexpected{std::move(in_play.error())};
    }
    return resource_pack_pop_packets{
        .configuration = std::move(*in_configuration),
        .play = std::move(*in_play),
    };
}

auto resource_pack_url(std::string_view base_url, std::string_view host,
                       const std::filesystem::path &file_name)
    -> result<std::string> {
    const auto name{file_name.string()};
    if (name.empty() || name.find('/') != std::string::npos ||
        name.find('\\') != std::string::npos) {
        return std::unexpected{unusable("the archive file name")};
    }
    if (!base_url.empty()) {
        if (scheme_of(base_url).empty()) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("resource pack: the base url \"{}\" has no scheme",
                            base_url))};
        }
        return base_url.ends_with('/') ? fmt::format("{}{}", base_url, name)
                                       : fmt::format("{}/{}", base_url, name);
    }
    if (host.empty()) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "resource pack: no base url and no "
                                          "server host to derive one from")};
    }
    return fmt::format("https://{}/{}", host, name);
}

auto make_resource_pack_announcement(const resource_pack_descriptor &descriptor)
    -> result<resource_pack_announcement> {
    auto pushed{encode_resource_pack_push(descriptor)};
    if (!pushed) {
        return std::unexpected{std::move(pushed.error())};
    }
    return resource_pack_announcement{
        .descriptor = descriptor,
        .push = std::move(*pushed),
    };
}

resource_pack_publisher::resource_pack_publisher(
    std::filesystem::path directory, std::string url, bool required,
    std::optional<text_component> prompt)
    : directory_{std::move(directory)}, url_{std::move(url)},
      required_{required}, prompt_{std::move(prompt)} {}

auto resource_pack_publisher::publish(const data::composed_resource_pack &pack)
    -> result<published> {
    if (pack.empty()) {
        // An archive with no entries is not a download a client can use, so the
        // current pack is withdrawn instead of announced.
        auto popped{withdraw()};
        if (!popped) {
            return std::unexpected{std::move(popped.error())};
        }
        return published{
            .push = std::nullopt, .replaced = std::move(*popped), .hash = {}};
    }

    auto descriptor{resource_pack_descriptor::describe(pack)};
    // The announced address names the archive this publisher writes, so the
    // bytes a client fetches are the bytes the announced digest describes.
    // Announcing only the configured base would make every download return a
    // directory listing or an error page that no client can report usefully.
    const auto file_name{
        std::filesystem::path{fmt::format("{}.zip", descriptor.hash)}};
    auto url{resource_pack_url(url_, {}, file_name)};
    if (!url) {
        return std::unexpected{std::move(url.error())};
    }
    descriptor.url = std::move(*url);
    descriptor.required = required_;
    descriptor.prompt = prompt_;

    // The digest announced must be the digest of the bytes a client will fetch.
    // Composition computed it over these same bytes, so a mismatch here means
    // the pack was not produced by this build; announcing it would fail every
    // download with a digest error no client can explain.
    if (auto recomputed{data::resource_pack_hash(pack.bytes())};
        recomputed != descriptor.hash) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("resource pack: the archive hashes to {}, not the {} "
                        "its composition recorded",
                        recomputed, descriptor.hash))};
    }

    const auto previous{published_id()};
    const auto previous_path{path_};

    if (!directory_.empty()) {
        if (auto created{core::io::create_directories(directory_.string())};
            !created) {
            return std::unexpected{make_error(
                created.error().code,
                fmt::format("resource pack: failed to create {}: {}",
                            directory_.string(), created.error().message))};
        }
        const auto target{directory_ / file_name};
        // A file named after the digest already present is the same bytes, so
        // re-writing it is skipped; a write failure leaves the previous archive
        // published rather than announcing bytes no client could fetch.
        if (target != previous_path) {
            if (auto written{core::io::atomic_write_file(
                    target.string(), std::span<const std::byte>{pack.bytes()})};
                !written) {
                return std::unexpected{make_error(
                    written.error().code,
                    fmt::format("resource pack: failed to write {}: {}",
                                target.string(), written.error().message))};
            }
        }
        path_ = target;
    }

    auto announced{make_resource_pack_announcement(descriptor)};
    if (!announced) {
        if (!directory_.empty() && path_ != previous_path) {
            std::error_code ignored{};
            static_cast<void>(std::filesystem::remove(path_, ignored));
            path_ = previous_path;
        }
        return std::unexpected{std::move(announced.error())};
    }

    id_ = descriptor.id;
    // Only the archive this instance wrote is removed, and only once the new
    // announcement is known to be encodable, so a failed publish never leaves
    // the served directory without a pack.
    if (!previous_path.empty() && previous_path != path_) {
        std::error_code ignored{};
        static_cast<void>(std::filesystem::remove(previous_path, ignored));
    }

    descriptor_ = descriptor;

    published out{};
    out.announcement = std::move(*announced);
    // A copy, not a move: the announcement carries the same packets and is what
    // the caller delivers, so taking the bytes out of it would hand the caller
    // an announcement whose push packets are empty bodies.
    out.push = out.announcement->push;
    out.hash = std::move(descriptor.hash);
    if (previous.has_value() && previous != id_) {
        if (auto popped{encode_resource_pack_pop(previous)}; popped) {
            out.replaced = std::move(*popped);
        }
    }
    return out;
}

auto resource_pack_publisher::withdraw() -> result<resource_pack_pop_packets> {
    const auto previous{published_id()};
    if (!path_.empty()) {
        std::error_code ignored{};
        static_cast<void>(std::filesystem::remove(path_, ignored));
        path_.clear();
    }
    id_.reset();
    descriptor_.reset();
    return encode_resource_pack_pop(previous);
}

} // namespace refrain::net
