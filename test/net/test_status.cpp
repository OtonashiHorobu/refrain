// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/config.hpp>
#include <refrain/net/ping.hpp>
#include <refrain/net/server.hpp>
#include <refrain/net/status.hpp>

#include <boost/ut.hpp>

#include "test_protocol.hpp"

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
        expect(parsed->protocol == 777);
        expect(parsed->version_name == "26.3");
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
};

} // namespace
