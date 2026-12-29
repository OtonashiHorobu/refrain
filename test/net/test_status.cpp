// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/config.hpp>
#include <refrain/net/ping.hpp>
#include <refrain/net/server.hpp>
#include <refrain/net/status.hpp>

#include <boost/ut.hpp>

#include "test_protocol.hpp"

#include "support/protocol_codec_identity.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

using namespace boost::ut;

namespace net = refrain::net;

[[nodiscard]] auto make_temp_dir() -> std::filesystem::path {
    const auto stamp{
        std::chrono::steady_clock::now().time_since_epoch().count()};
    const auto path{std::filesystem::temp_directory_path() /
                    ("refrain_status_" + std::to_string(stamp))};
    std::error_code error;
    std::filesystem::create_directories(path, error);
    return path;
}

const suite tests = [] {
    "net/status JSON round trips its fields"_test = [] {
        net::status_info info{};
        info.description = "A Refrain Server";
        info.max_players = 20;
        info.online_players = 3;
        info.sample.push_back(net::status_sample{
            .name = "Dev",
            .id = *net::uuid::parse("12345678-90ab-cdef-8123-456789abcdef")});
        info.enforces_secure_chat = true;

        const auto json{net::build_status_json(info)};
        auto parsed{net::parse_status_json(json)};
        expect(parsed.has_value());
        if (!parsed) {
            return;
        }
        expect(parsed->description == info.description);
        expect(parsed->max_players == info.max_players);
        expect(parsed->online_players == info.online_players);
        expect(parsed->sample.size() == 1U);
        expect(parsed->sample.front().name == "Dev");
        expect(parsed->enforces_secure_chat);
        // A status document built without a codec's identity states no version:
        // protocol 0 and an empty release name are the fail-closed defaults, so
        // a static document cannot claim a version nobody negotiated.
        expect(parsed->protocol == 0);
        expect(parsed->version_name.empty());
    };

    "net/handshake intention round trips"_test = [] {
        const net::handshake_intention original{
            .protocol = 777, .host = "localhost", .port = 25565, .next = 1};
        const auto encoded{net::encode_handshake(original)};
        expect(encoded.has_value());
        if (!encoded) {
            return;
        }
        const auto decoded{net::decode_handshake(*encoded)};
        expect(decoded.has_value());
        if (!decoded) {
            return;
        }
        expect(decoded->protocol == original.protocol);
        expect(decoded->host == original.host);
        expect(decoded->port == original.port);
        expect(decoded->next == original.next);
    };

    "net/status server answers a ping"_test = [] {
        const auto dir{make_temp_dir()};
        {
            std::ofstream stream{dir / "network.toml",
                                 std::ios::binary | std::ios::trunc};
            stream << "bind_host = \"127.0.0.1\"\nport = 0\n"
                      "[status]\nmotd = \"Refrain test\"\nmax_players = 7\n";
        }
        auto store{refrain::core::config::store::empty()};
        expect(static_cast<bool>(store.mount(
            {.name = "network", .path = (dir / "network.toml").string()})));
        expect(static_cast<bool>(store.load_all()));
        auto view{store.module("network")};
        expect(static_cast<bool>(view));
        if (!view) {
            return;
        }

        net::server_inputs inputs{};
        inputs.protocol = refrain::test::make_test_protocol();
        auto running{net::server::start(std::move(inputs), *view)};
        expect(running.has_value());
        if (!running) {
            return;
        }
        const auto port{(*running)->local_port()};
        expect(port != 0);

        auto result{net::ping(net::endpoint{.host = "127.0.0.1", .port = port},
                              std::chrono::milliseconds{5000})};
        expect(result.has_value());
        if (result) {
            expect(result->status.description == "Refrain test");
            expect(result->status.max_players == 7);
            expect(result->status.online_players == 0);
            expect(!result->status.enforces_secure_chat);
        }
        (*running)->stop();
        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };

    "net/status uses the injected dynamic provider"_test = [] {
        const auto dir{make_temp_dir()};
        {
            std::ofstream stream{dir / "network.toml",
                                 std::ios::binary | std::ios::trunc};
            stream << "bind_host = \"127.0.0.1\"\nport = 0\n";
        }
        auto store{refrain::core::config::store::empty()};
        expect(static_cast<bool>(store.mount(
            {.name = "network", .path = (dir / "network.toml").string()})));
        expect(static_cast<bool>(store.load_all()));
        auto view{store.module("network")};
        expect(static_cast<bool>(view));
        if (!view) {
            std::error_code error;
            std::filesystem::remove_all(dir, error);
            return;
        }
        net::server_inputs inputs{};
        inputs.protocol = refrain::test::make_test_protocol();
        inputs.status = [](const net::status_request_context &context) {
            net::status_info info{};
            info.description = "Dynamic MOTD";
            info.max_players = 99;
            info.online_players = context.online_players + 5;
            info.sample.push_back({.name = "Dynamic", .id = {}});
            info.enforces_secure_chat = true;
            return info;
        };
        auto running{net::server::start(std::move(inputs), *view)};
        expect(running.has_value());
        if (!running) {
            std::error_code error;
            std::filesystem::remove_all(dir, error);
            return;
        }
        auto result{net::ping(net::endpoint{.host = "127.0.0.1",
                                            .port = (*running)->local_port()},
                              std::chrono::milliseconds{5000})};
        expect(result.has_value());
        if (result) {
            expect(result->status.description == "Dynamic MOTD");
            expect(result->status.max_players == 99);
            expect(result->status.online_players == 5);
            expect(result->status.sample.size() == 1U);
            expect(!result->status.enforces_secure_chat);
        }
        (*running)->stop();
        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };

    "net/status advertises the accepted protocol window in its JSON"_test = [] {
        net::status_info info{};
        info.protocol = 764;
        info.accepted_versions = "762-777";
        const auto json{net::build_status_json(info)};
        expect(json.find("protocol_window") != std::string::npos);
        expect(json.find("762-777") != std::string::npos);
        const auto parsed{net::parse_status_json(json)};
        expect(parsed.has_value());
        if (!parsed) {
            return;
        }
        expect(parsed->protocol == 764);
        expect(parsed->accepted_versions == "762-777");
    };

    "net/status omits an undeclared protocol window"_test = [] {
        // A codec that declares no window must not produce a `version` object
        // claiming one, since a client reading an empty range would conclude
        // the server accepts no version at all.
        net::status_info info{};
        info.accepted_versions.clear();
        const auto json{net::build_status_json(info)};
        expect(json.find("protocol_window") == std::string::npos);
        const auto parsed{net::parse_status_json(json)};
        expect(parsed.has_value());
        if (!parsed) {
            return;
        }
        expect(parsed->accepted_versions.empty());
    };

    "net/status ping names the codec's declared identity"_test = [] {
        const auto dir{make_temp_dir()};
        {
            std::ofstream stream{dir / "network.toml",
                                 std::ios::binary | std::ios::trunc};
            stream << "bind_host = \"127.0.0.1\"\nport = 0\n";
        }
        auto store{refrain::core::config::store::empty()};
        expect(static_cast<bool>(store.mount(
            {.name = "network", .path = (dir / "network.toml").string()})));
        expect(static_cast<bool>(store.load_all()));
        auto view{store.module("network")};
        expect(static_cast<bool>(view));
        if (!view) {
            std::error_code error;
            std::filesystem::remove_all(dir, error);
            return;
        }
        net::server_inputs inputs{};
        inputs.protocol = refrain::test::make_test_protocol();
        auto running{net::server::start(std::move(inputs), *view)};
        expect(running.has_value());
        if (!running) {
            std::error_code error;
            std::filesystem::remove_all(dir, error);
            return;
        }
        auto result{net::ping(net::endpoint{.host = "127.0.0.1",
                                            .port = (*running)->local_port()},
                              std::chrono::milliseconds{5000})};
        expect(result.has_value());
        if (result) {
            // The reply carries the window the handshake enforces, so a client
            // can choose a release without probing.
            expect(result->status.protocol ==
                   static_cast<std::int32_t>(
                       ::refrain::protocol::protocol_number));
            expect(result->status.accepted_versions ==
                   std::string{::refrain::protocol::protocol_window});
            expect(result->status.version_name ==
                   std::string{::refrain::protocol::game_release});
        }
        (*running)->stop();
        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };

    "net/status refuses to start a codec that declares no version"_test = [] {
        // A codec with no identity would reject every client after connecting
        // and advertise a server that answers nothing, so the misconfiguration
        // fails at start rather than as a live port refusing everyone.
        const auto dir{make_temp_dir()};
        {
            std::ofstream stream{dir / "network.toml",
                                 std::ios::binary | std::ios::trunc};
            stream << "bind_host = \"127.0.0.1\"\nport = 0\n";
        }
        auto store{refrain::core::config::store::empty()};
        expect(static_cast<bool>(store.mount(
            {.name = "network", .path = (dir / "network.toml").string()})));
        expect(static_cast<bool>(store.load_all()));
        auto view{store.module("network")};
        expect(static_cast<bool>(view));
        if (!view) {
            std::error_code error;
            std::filesystem::remove_all(dir, error);
            return;
        }
        net::server_inputs inputs{};
        inputs.protocol =
            std::make_shared<refrain::test::identity_free_codec>();
        auto running{net::server::start(std::move(inputs), *view)};
        expect(!running.has_value());
        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };
};

} // namespace
