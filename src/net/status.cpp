// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/net/protocol_current.hpp>
#include <refrain/net/status.hpp>

#include <refrain/data/json.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace refrain::net {
namespace {

namespace json = refrain::data::json;

[[nodiscard]] auto status_failure(std::string_view message) -> error {
    return make_error(error_code::parse_error, message);
}

[[nodiscard]] auto status_int32(const json::value &field, std::string_view name)
    -> result<std::int32_t> {
    const auto number{field.as_int64()};
    if (!number) {
        return std::unexpected{
            status_failure(fmt::format("status {} is not an integer: {}", name,
                                       json::to_string(field.kind())))};
    }
    if (*number < 0 || *number > std::numeric_limits<std::int32_t>::max()) {
        return std::unexpected{status_failure(fmt::format(
            "status {} is outside the non-negative int32 range [0, {}]", name,
            std::numeric_limits<std::int32_t>::max()))};
    }
    return static_cast<std::int32_t>(*number);
}

[[nodiscard]] auto object_of() -> json::value::object_type {
    return json::value::object_type{};
}

void add(json::value::object_type &object, std::string key, json::value value) {
    object.emplace(std::move(key), std::move(value));
}

[[nodiscard]] auto description_text(const json::value &description)
    -> std::string {
    if (description.is_string()) {
        const auto text{description.as_string()};
        return text ? std::string{*text} : std::string{};
    }
    if (description.is_object()) {
        const auto *text{description.find("text")};
        if (text != nullptr && text->is_string()) {
            const auto value{text->as_string()};
            if (value) {
                return std::string{*value};
            }
        }
    }
    return description.dump();
}

} // namespace

auto build_status_json(const status_info &info) -> std::string {
    auto root{object_of()};

    auto description{object_of()};
    add(description, "text", json::value{info.description});
    add(root, "description", json::value{std::move(description)});

    auto players{object_of()};
    add(players, "max", json::value{info.max_players});
    add(players, "online", json::value{info.online_players});
    json::value::array_type sample{};
    for (const auto &entry : info.sample) {
        auto member{object_of()};
        add(member, "name", json::value{entry.name});
        add(member, "id", json::value{entry.id.to_string()});
        sample.emplace_back(std::move(member));
    }
    add(players, "sample", json::value{std::move(sample)});
    add(root, "players", json::value{std::move(players)});

    auto version{object_of()};
    add(version, "name", json::value{info.version_name});
    add(version, "protocol",
        json::value{static_cast<std::int64_t>(info.protocol)});
    // The window is a Refrain extension to the vanilla status document: clients
    // that only read `name`/`protocol` ignore it, and a server with no
    // declared window advertises none rather than a guessed range.
    if (!info.accepted_versions.empty()) {
        add(version, "protocol_window", json::value{info.accepted_versions});
    }
    add(root, "version", json::value{std::move(version)});

    if (!info.favicon.empty()) {
        add(root, "favicon", json::value{info.favicon});
    }
    add(root, "enforcesSecureChat", json::value{info.enforces_secure_chat});
    return json::value{std::move(root)}.dump();
}

auto parse_status_json(std::string_view text) -> result<status_info> {
    auto parsed{json::value::parse(text)};
    if (!parsed) {
        return std::unexpected{std::move(parsed.error())};
    }
    if (!parsed->is_object()) {
        return std::unexpected{
            status_failure("status response is not an object")};
    }
    status_info info{};
    if (const auto *description{parsed->find("description")};
        description != nullptr) {
        info.description = description_text(*description);
    }
    if (const auto *players{parsed->find("players")}; players != nullptr) {
        if (!players->is_object()) {
            return std::unexpected{
                status_failure("status players is not an object")};
        }
        if (const auto *max{players->find("max")}; max != nullptr) {
            auto value{status_int32(*max, "players.max")};
            if (!value) {
                return std::unexpected{std::move(value.error())};
            }
            info.max_players = *value;
        }
        if (const auto *online{players->find("online")}; online != nullptr) {
            auto value{status_int32(*online, "players.online")};
            if (!value) {
                return std::unexpected{std::move(value.error())};
            }
            info.online_players = *value;
        }
        if (const auto *sample{players->find("sample")};
            sample != nullptr && sample->is_array()) {
            const auto entries{sample->as_array()};
            if (entries) {
                for (const auto &entry : *entries) {
                    status_sample member{};
                    if (const auto *name{entry.find("name")};
                        name != nullptr && name->is_string()) {
                        const auto value{name->as_string()};
                        if (value) {
                            member.name = *value;
                        }
                    }
                    if (const auto *id{entry.find("id")};
                        id != nullptr && id->is_string()) {
                        const auto value{id->as_string()};
                        if (value) {
                            auto parsed_id{uuid::parse(*value)};
                            if (parsed_id) {
                                member.id = *parsed_id;
                            }
                        }
                    }
                    info.sample.push_back(std::move(member));
                }
            }
        }
    }
    if (const auto *version{parsed->find("version")}; version != nullptr) {
        if (!version->is_object()) {
            return std::unexpected{
                status_failure("status version is not an object")};
        }
        if (const auto *name{version->find("name")}; name != nullptr) {
            const auto value{name->as_string()};
            if (value) {
                info.version_name = *value;
            }
        }
        if (const auto *protocol{version->find("protocol")};
            protocol != nullptr) {
            auto value{status_int32(*protocol, "version.protocol")};
            if (!value) {
                return std::unexpected{std::move(value.error())};
            }
            info.protocol = *value;
        }
        // Absent for a vanilla server: an unknown key is ignored rather than
        // treated as malformed, so the window round-trips only when present.
        if (const auto *window{version->find("protocol_window")};
            window != nullptr && window->is_string()) {
            const auto value{window->as_string()};
            if (value) {
                info.accepted_versions = *value;
            }
        }
    }
    if (const auto *favicon{parsed->find("favicon")};
        favicon != nullptr && favicon->is_string()) {
        const auto value{favicon->as_string()};
        if (value) {
            info.favicon = *value;
        }
    }
    if (const auto *enforces{parsed->find("enforcesSecureChat")};
        enforces != nullptr && enforces->is_boolean()) {
        const auto value{enforces->as_bool()};
        if (value) {
            info.enforces_secure_chat = *value;
        }
    }
    return info;
}

auto encode_handshake(const handshake_intention &intention)
    -> result<std::vector<std::byte>> {
    std::vector<std::byte> body;
    writer out{body};
    out.write_varint(
        protocol::current::handshake::serverbound::intention::packet_id);
    out.write_varint(static_cast<std::uint32_t>(intention.protocol));
    if (auto written{out.write_string(intention.host, 255)}; !written) {
        return std::unexpected{std::move(written.error())};
    }
    out.write_u16(intention.port);
    out.write_varint(static_cast<std::uint32_t>(intention.next));
    return body;
}

auto decode_handshake(std::span<const std::byte> body)
    -> result<handshake_intention> {
    reader in{body};
    auto packet_id{in.read_varint()};
    if (!packet_id) {
        return std::unexpected{packet_id.error()};
    }
    if (*packet_id !=
        protocol::current::handshake::serverbound::intention::packet_id) {
        return std::unexpected{status_failure(fmt::format(
            "handshake packet id is {}, expected {}", *packet_id,
            protocol::current::handshake::serverbound::intention::packet_id))};
    }
    protocol::current::handshake::serverbound::intention packet{};
    if (auto decoded{
            protocol::current::handshake::serverbound::decode_intention(
                in, packet)};
        !decoded) {
        return std::unexpected{std::move(decoded.error())};
    }
    return handshake_intention{
        .protocol = static_cast<std::int32_t>(packet.protocol),
        .host = std::move(packet.host),
        .port = packet.port,
        .next = static_cast<std::int32_t>(packet.next),
    };
}

auto encode_status_request() -> std::vector<std::byte> {
    std::vector<std::byte> body;
    writer out{body};
    out.write_varint(
        protocol::current::status::serverbound::status_request::packet_id);
    protocol::current::status::serverbound::status_request packet{};
    static_cast<void>(
        protocol::current::status::serverbound::encode_status_request(out,
                                                                      packet));
    return body;
}

auto encode_ping_request(std::int64_t time) -> std::vector<std::byte> {
    std::vector<std::byte> body;
    writer out{body};
    out.write_varint(
        protocol::current::status::serverbound::ping_request::packet_id);
    protocol::current::status::serverbound::ping_request packet{.time = time};
    static_cast<void>(
        protocol::current::status::serverbound::encode_ping_request(out,
                                                                    packet));
    return body;
}

auto encode_status_response(std::string_view text)
    -> result<std::vector<std::byte>> {
    std::vector<std::byte> body;
    writer out{body};
    out.write_varint(
        protocol::current::status::clientbound::status_response::packet_id);
    protocol::current::status::clientbound::status_response packet{
        .json = std::string{text}};
    if (auto written{
            protocol::current::status::clientbound::encode_status_response(
                out, packet)};
        !written) {
        return std::unexpected{std::move(written.error())};
    }
    return body;
}

auto encode_pong_response(std::int64_t time) -> std::vector<std::byte> {
    std::vector<std::byte> body;
    writer out{body};
    out.write_varint(
        protocol::current::status::clientbound::pong_response::packet_id);
    protocol::current::status::clientbound::pong_response packet{.time = time};
    static_cast<void>(
        protocol::current::status::clientbound::encode_pong_response(out,
                                                                     packet));
    return body;
}

} // namespace refrain::net
