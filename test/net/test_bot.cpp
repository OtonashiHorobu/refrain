// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/config.hpp>
#include <refrain/net/bot.hpp>
#include <refrain/net/server.hpp>

#include <boost/ut.hpp>

#include <atomic>

#include "test_protocol.hpp"

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::operators::operator/;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace config = refrain::core::config;
namespace net = refrain::net;

[[nodiscard]] auto make_temp_dir() -> std::filesystem::path {
    const auto stamp{
        std::chrono::steady_clock::now().time_since_epoch().count()};
    const auto path{std::filesystem::temp_directory_path() /
                    ("refrain_bot_" + std::to_string(stamp))};
    std::error_code error;
    std::filesystem::create_directories(path, error);
    return path;
}

suite bot_tests = [] {
    boost::ut::tag("slow") /
        "net/bot joins an offline server and receives a chunk"_test = [] {
        const auto dir{make_temp_dir()};
        {
            std::ofstream stream{dir / "network.toml",
                                 std::ios::binary | std::ios::trunc};
            stream << "bind_host = \"127.0.0.1\"\nport = 0\n"
                      "online_mode = false\nview_distance = 3\n";
        }
        auto store{config::store::empty()};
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

        std::vector<std::byte> chunk_body;
        {
            net::writer out{chunk_body};
            constexpr std::uint16_t chunk_id{0x2E}; // level_chunk_with_light
            out.write_varint(chunk_id);
        }
        net::server_inputs inputs{};
        inputs.protocol = refrain::test::make_test_protocol();
        inputs.spawn_chunks =
            std::make_shared<const std::vector<std::vector<std::byte>>>(
                std::vector<std::vector<std::byte>>{chunk_body});
        auto tree{std::make_shared<net::command_tree>()};
        tree->nodes.push_back(net::command_node{});
        tree->root_index = 0;
        inputs.commands.tree = [tree](const net::player_identity &) {
            return tree;
        };
        inputs.tab = [](const net::player_identity &) {
            return net::tab_view{.header = "Header", .footer = "Footer"};
        };
        std::atomic<int> joins{0};
        std::atomic<int> leaves{0};
        inputs.player_join = [&joins](const net::player_identity &identity) {
            if (!identity.name.empty()) {
                ++joins;
            }
        };
        inputs.player_leave = [&leaves](const net::player_identity &) {
            ++leaves;
        };
        net::server *server_ptr{nullptr};
        inputs.commands.execute =
            [&server_ptr](const net::player_identity &identity,
                          std::string_view input) -> net::command_feedback {
            if (input == "help") {
                return {.handled = true,
                        .success = true,
                        .message =
                            net::static_message(net::messages::command_help)};
            }
            if (input.starts_with("say ")) {
                // The announcement is a keyed message with the sender and the
                // text as arguments, exactly as the server builds it.
                const auto announcement{
                    net::make_message(net::messages::chat_announcement,
                                      {std::string{identity.name},
                                       std::string{input.substr(4)}})};
                if (announcement) {
                    server_ptr->broadcast_system_chat(*announcement);
                }
                return {.handled = true, .success = true};
            }
            const auto unknown{net::literal_message("Unknown command")};
            return {.handled = true,
                    .success = false,
                    .message = unknown ? *unknown : net::player_message{}};
        };
        auto server{net::server::start(std::move(inputs), *view)};
        server_ptr = server ? server->get() : nullptr;
        expect(static_cast<bool>(server));
        if (!server) {
            std::error_code error;
            std::filesystem::remove_all(dir, error);
            return;
        }
        const auto port{(*server)->local_port()};
        expect(port != 0);

        std::atomic<bool> ticking{true};
        std::thread ticker{[&] {
            while (ticking.load(std::memory_order_relaxed)) {
                (*server)->tick();
                std::this_thread::sleep_for(std::chrono::milliseconds{5});
            }
        }};

        auto report{net::run_bot(net::bot_options{
            .target = {.host = "127.0.0.1", .port = port},
            .username = "Bot",
            .timeout = std::chrono::milliseconds{5000},
            .wait_chunks = 1,
        })};
        expect(static_cast<bool>(report));
        if (report) {
            expect(report->name == "Bot");
            expect(report->packets > 0);
            expect(report->chunks >= 1);
        }
        // A bot that refuses to consume for a while is the client the
        // transport's write backlog exists for. It must still join, and the
        // sleep must actually happen: the deadline below is a lower bound,
        // because sleeping longer is the only way this can fail upward.
        const auto read_delay{std::chrono::milliseconds{200}};
        const auto delayed_started{std::chrono::steady_clock::now()};
        auto delayed_report{net::run_bot(net::bot_options{
            .target = {.host = "127.0.0.1", .port = port},
            .username = "SlowBot",
            .timeout = std::chrono::milliseconds{10000},
            .wait_chunks = 1,
            .read_delay = read_delay,
        })};
        const auto delayed_elapsed{std::chrono::steady_clock::now() -
                                   delayed_started};
        expect(static_cast<bool>(delayed_report));
        if (delayed_report) {
            expect(delayed_report->chunks >= 1);
        }
        expect(delayed_elapsed >= read_delay);

        auto chat_report{net::run_bot(net::bot_options{
            .target = {.host = "127.0.0.1", .port = port},
            .username = "ChatBot",
            .timeout = std::chrono::milliseconds{5000},
            .command = "say hello",
            .wait_messages = 1,
        })};
        if (!chat_report) {
            std::fprintf(stderr, "chat bot error: %s\n",
                         chat_report.error().message.c_str());
        }
        expect(static_cast<bool>(chat_report));
        if (chat_report) {
            expect(chat_report->messages.size() == 1);
            if (!chat_report->messages.empty()) {
                expect(chat_report->messages.front().find("hello") !=
                       std::string::npos);
            }
        }

        auto capture_report{net::run_bot(net::bot_options{
            .target = {.host = "127.0.0.1", .port = port},
            .username = "CaptureBot",
            .timeout = std::chrono::milliseconds{10000},
            // The capture must outlive the play-login burst; a short linger
            // races the command, recipe and tab packets on a loaded machine.
            .linger = std::chrono::milliseconds{2000},
            .capture = true,
        })};
        expect(static_cast<bool>(capture_report));
        if (capture_report) {
            const auto has_id = [&](std::uint32_t id) {
                for (const auto &packet : capture_report->capture) {
                    if (packet.id == id) {
                        return true;
                    }
                }
                return false;
            };
            expect(has_id(16U));  // commands
            expect(has_id(88U));  // server_data
            expect(has_id(136U)); // update_recipes
            expect(has_id(125U)); // tab_list
        }
        // The bots close their sockets before returning and the server drops
        // the play state on its io threads, so wait for the count to drain
        // instead of asserting a mid-shutdown value.
        std::size_t live_connections{(*server)->stats().connections};
        for (int attempt{0}; attempt < 200 && live_connections != 0U;
             ++attempt) {
            std::this_thread::sleep_for(std::chrono::milliseconds{10});
            live_connections = (*server)->stats().connections;
        }
        const auto stats{(*server)->stats()};
        expect(live_connections == 0U);
        expect(stats.packets_out > 0U);
        expect(stats.bytes_out > 0U);
        expect(stats.packets_in > 0U);
        expect(stats.bytes_in > 0U);
        ticking.store(false, std::memory_order_relaxed);
        ticker.join();
        (*server)->stop();
        expect(joins.load() >= 1);
        expect(leaves.load() >= 1);
        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };

    "net/bot completes online-mode encryption with a fake verifier"_test = [] {
        const auto dir{make_temp_dir()};
        {
            std::ofstream stream{dir / "network.toml",
                                 std::ios::binary | std::ios::trunc};
            stream << "bind_host = \"127.0.0.1\"\nport = 0\n"
                      "online_mode = true\n";
        }
        auto store{config::store::empty()};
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
        inputs.verify_session =
            [](std::string_view,
               std::string_view) -> refrain::result<net::session_profile> {
            net::uuid id{};
            for (std::size_t index{0}; index < id.bytes.size(); ++index) {
                id.bytes[index] = static_cast<std::uint8_t>(index + 1U);
            }
            return net::session_profile{.id = id, .name = "Verified"};
        };
        auto server{net::server::start(std::move(inputs), *view)};
        expect(static_cast<bool>(server));
        if (!server) {
            std::error_code error;
            std::filesystem::remove_all(dir, error);
            return;
        }
        const auto port{(*server)->local_port()};
        auto report{net::run_bot(net::bot_options{
            .target = {.host = "127.0.0.1", .port = port},
            .username = "OnlineBot",
            .timeout = std::chrono::milliseconds{5000},
        })};
        expect(static_cast<bool>(report));
        if (report) {
            expect(report->name == "Verified");
        }
        (*server)->stop();
        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };

    "net/bot rejects a failed session verification"_test = [] {
        const auto dir{make_temp_dir()};
        {
            std::ofstream stream{dir / "network.toml",
                                 std::ios::binary | std::ios::trunc};
            stream << "bind_host = \"127.0.0.1\"\nport = 0\n"
                      "online_mode = true\n";
        }
        auto store{config::store::empty()};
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
        inputs.verify_session =
            [](std::string_view,
               std::string_view) -> refrain::result<net::session_profile> {
            return std::unexpected{refrain::make_error(
                refrain::error_code::not_found, "unknown session")};
        };
        auto server{net::server::start(std::move(inputs), *view)};
        expect(static_cast<bool>(server));
        if (!server) {
            std::error_code error;
            std::filesystem::remove_all(dir, error);
            return;
        }
        auto report{net::run_bot(net::bot_options{
            .target = {.host = "127.0.0.1", .port = (*server)->local_port()},
            .username = "Rejected",
            .timeout = std::chrono::milliseconds{5000},
        })};
        expect(!report);
        if (!report) {
            expect(report.error().code == refrain::error_code::io_error);
        }
        (*server)->stop();
        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };
};

} // namespace
