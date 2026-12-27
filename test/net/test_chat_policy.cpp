// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Chat reporting policy: player messages arrive as unsigned system_chat, never
// as reportable signed player_chat, and secure chat is never advertised.

#include <refrain/core/config.hpp>
#include <refrain/net/bot.hpp>
#include <refrain/net/frame.hpp>
#include <refrain/net/server.hpp>
#include <refrain/net/status.hpp>
#include <refrain/net/transport.hpp>
#include <refrain/protocol/current.hpp>
#include <refrain/server/server_properties.hpp>

#include <boost/ut.hpp>

#include "test_protocol.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;
using boost::ut::operators::operator/;

namespace config = refrain::core::config;
namespace net = refrain::net;
namespace play_cb = refrain::protocol::current::play::clientbound;
namespace play_sb = refrain::protocol::current::play::serverbound;

/// Encode one serverbound play packet with its VarInt id prefix, the format
/// `bot_options::play_actions` expects.
template <typename Packet, typename Encoder>
[[nodiscard]] auto play_body(const Packet &packet, Encoder encode)
    -> std::vector<std::byte> {
    std::vector<std::byte> body{};
    net::writer out{body};
    out.write_varint(Packet::packet_id);
    expect(static_cast<bool>(encode(out, packet)));
    return body;
}

[[nodiscard]] auto unsigned_chat(std::string message)
    -> std::vector<std::byte> {
    play_sb::chat packet{};
    packet.message = std::move(message);
    packet.timestamp = 0;
    packet.salt = 0;
    packet.signature = std::nullopt;
    packet.offset = 0;
    packet.acknowledged = std::vector<std::byte>(3, std::byte{0});
    packet.checksum = 0;
    return play_body(packet, play_sb::encode_chat);
}

[[nodiscard]] auto chat_session_update() -> std::vector<std::byte> {
    play_sb::chat_session_update packet{};
    packet.session_id =
        *net::uuid::parse("12345678-90ab-cdef-8123-456789abcdef");
    return play_body(packet, play_sb::encode_chat_session_update);
}

[[nodiscard]] auto make_temp_dir() -> std::filesystem::path {
    const auto stamp{
        std::chrono::steady_clock::now().time_since_epoch().count()};
    const auto path{std::filesystem::temp_directory_path() /
                    ("refrain_chat_policy_" + std::to_string(stamp))};
    std::error_code error;
    std::filesystem::create_directories(path, error);
    return path;
}

void write_network_config(const std::filesystem::path &dir,
                          std::string_view extra) {
    std::ofstream stream{dir / "network.toml",
                         std::ios::binary | std::ios::trunc};
    stream << "bind_host = \"127.0.0.1\"\nport = 0\nonline_mode = false\n"
           << extra;
}

[[nodiscard]] auto mount_network(const std::filesystem::path &dir)
    -> refrain::result<config::view> {
    auto store{config::store::empty()};
    if (auto status{store.mount({.name = "network",
                                 .path = (dir / "network.toml").string(),
                                 .defaults_path = {}})};
        !status) {
        return std::unexpected{std::move(status.error())};
    }
    if (auto status{store.load_all()}; !status) {
        return std::unexpected{std::move(status.error())};
    }
    return store.module("network");
}

/// Send a status handshake and status request and return the raw JSON string,
/// so the presence and value of `enforcesSecureChat` can be checked directly.
[[nodiscard]] auto raw_status_json(net::endpoint target,
                                   std::chrono::milliseconds timeout)
    -> refrain::result<std::string> {
    struct state {
        std::mutex mutex{};
        std::condition_variable changed{};
        net::frame_encoder encoder{-1};
        net::frame_decoder decoder{-1};
        net::transport *transport{nullptr};
        std::string json{};
        std::string failure{};
        bool done{false};
    };
    auto shared{std::make_shared<state>()};
    auto transport{net::transport::open(
        {.on_open =
             [shared, target](std::uint64_t id) {
                 auto handshake{net::encode_handshake(
                     net::handshake_intention{.protocol = 777,
                                              .host = target.host,
                                              .port = target.port,
                                              .next = 1})};
                 if (!handshake) {
                     std::lock_guard lock{shared->mutex};
                     shared->failure = handshake.error().message;
                     shared->done = true;
                     shared->changed.notify_all();
                     return;
                 }
                 std::vector<std::byte> frame{};
                 if (auto encoded{shared->encoder.encode(*handshake, frame)};
                     !encoded) {
                     std::lock_guard lock{shared->mutex};
                     shared->failure = encoded.error().message;
                     shared->done = true;
                     shared->changed.notify_all();
                     return;
                 }
                 auto request{net::encode_status_request()};
                 if (auto encoded{shared->encoder.encode(request, frame)};
                     !encoded) {
                     std::lock_guard lock{shared->mutex};
                     shared->failure = encoded.error().message;
                     shared->done = true;
                     shared->changed.notify_all();
                     return;
                 }
                 shared->transport->send(id, frame);
             },
         .on_data =
             [shared](std::uint64_t, std::span<const std::byte> bytes) {
                 const std::lock_guard lock{shared->mutex};
                 if (shared->done) {
                     return;
                 }
                 if (auto pushed{shared->decoder.push(bytes)}; !pushed) {
                     shared->failure = pushed.error().message;
                     shared->done = true;
                     shared->changed.notify_all();
                     return;
                 }
                 for (;;) {
                     std::vector<std::byte> body;
                     auto next{shared->decoder.next(body)};
                     if (!next) {
                         return;
                     }
                     if (!*next) {
                         shared->failure = next.error().message;
                         shared->done = true;
                         shared->changed.notify_all();
                         return;
                     }
                     net::reader in{body};
                     auto packet_id{in.read_varint()};
                     if (!packet_id || *packet_id != 0) {
                         continue;
                     }
                     auto json{in.read_string(32'767)};
                     if (!json) {
                         shared->failure = json.error().message;
                     } else {
                         shared->json = *json;
                     }
                     shared->done = true;
                     shared->changed.notify_all();
                     return;
                 }
             },
         .on_close =
             [shared](std::uint64_t, std::string_view) {
                 std::lock_guard lock{shared->mutex};
                 if (!shared->done) {
                     shared->failure = "connection closed";
                     shared->done = true;
                     shared->changed.notify_all();
                 }
             },
         .on_error =
             [shared](std::string_view message) {
                 std::lock_guard lock{shared->mutex};
                 shared->failure = std::string{message};
                 shared->done = true;
                 shared->changed.notify_all();
             }},
        1)};
    if (!transport) {
        return std::unexpected{std::move(transport.error())};
    }
    auto owned{std::move(*transport)};
    shared->transport = owned.get();
    if (auto connected{owned->connect(target)}; !connected) {
        owned->stop();
        return std::unexpected{std::move(connected.error())};
    }
    std::unique_lock lock{shared->mutex};
    if (!shared->changed.wait_for(lock, timeout,
                                  [shared] { return shared->done; })) {
        lock.unlock();
        owned->stop();
        return std::unexpected{
            refrain::make_error(refrain::error_code::io_error,
                                "timed out waiting for status response")};
    }
    auto failure{shared->failure};
    auto json{shared->json};
    lock.unlock();
    owned->stop();
    if (!failure.empty()) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::io_error, std::move(failure))};
    }
    return json;
}

[[nodiscard]] auto assert_no_signed_chat(const net::bot_report &report)
    -> bool {
    constexpr std::uint32_t signed_packets[] = {
        play_cb::player_chat::packet_id,
        play_cb::disguised_chat::packet_id,
        play_cb::delete_chat::packet_id,
    };
    for (const auto &packet : report.capture) {
        if (packet.state != 2U) {
            continue;
        }
        for (const auto id : signed_packets) {
            if (packet.id == id) {
                return false;
            }
        }
    }
    return true;
}

[[nodiscard]] auto login_forbids_secure_chat(const net::bot_report &report)
    -> bool {
    for (const auto &packet : report.capture) {
        if (packet.state != 2U || packet.id != play_cb::login::packet_id) {
            continue;
        }
        net::reader in{packet.body};
        auto id{in.read_varint()};
        if (!id || *id != play_cb::login::packet_id) {
            return false;
        }
        play_cb::login decoded{};
        if (!play_cb::decode_login(in, decoded)) {
            return false;
        }
        return !decoded.enforces_secure_chat;
    }
    return false;
}

[[nodiscard]] auto has_message(const net::bot_report &report,
                               std::string_view text) -> bool {
    for (const auto &message : report.messages) {
        if (message.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

suite chat_policy_tests = [] {
    boost::ut::tag("slow") /
        "net/chat default policy delivers unsigned system_chat"_test = [] {
        const auto dir{make_temp_dir()};
        write_network_config(dir, "");
        auto view{mount_network(dir)};
        expect(static_cast<bool>(view));
        if (!view) {
            return;
        }
        net::server_inputs inputs{};
        inputs.protocol = refrain::test::make_test_protocol();
        auto server{net::server::start(std::move(inputs), *view)};
        expect(static_cast<bool>(server));
        if (!server) {
            return;
        }
        const auto port{(*server)->local_port()};
        std::atomic<bool> ticking{true};
        std::thread ticker{[&] {
            while (ticking.load(std::memory_order_relaxed)) {
                (*server)->tick();
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
            }
        }};

        const auto status{raw_status_json({"127.0.0.1", port},
                                          std::chrono::milliseconds{5000})};
        expect(static_cast<bool>(status));
        if (status) {
            expect(status->find("\"enforcesSecureChat\":false") !=
                   std::string::npos);
        }

        std::vector<net::bot_options::play_action> actions{};
        actions.push_back({.delay = std::chrono::milliseconds{20},
                           .body = chat_session_update()});
        actions.push_back({.delay = std::chrono::milliseconds{20},
                           .body = play_body(play_sb::chat_ack{.offset = 0},
                                             play_sb::encode_chat_ack)});
        actions.push_back({.delay = std::chrono::milliseconds{250},
                           .body = unsigned_chat("hello from sender")});

        net::bot_options sender_options{net::endpoint{"127.0.0.1", port},
                                        "Sender"};
        sender_options.play_actions = actions;
        sender_options.capture = true;
        sender_options.linger = std::chrono::milliseconds{400};
        net::bot_report sender_report{};
        std::thread sender{[&] {
            auto result{net::run_bot(sender_options)};
            expect(static_cast<bool>(result));
            if (result) {
                sender_report = std::move(*result);
            }
        }};
        std::this_thread::sleep_for(std::chrono::milliseconds{150});

        net::bot_options observer_options{net::endpoint{"127.0.0.1", port},
                                          "Observer"};
        observer_options.play_actions.push_back(
            {.delay = std::chrono::milliseconds{50},
             .body = unsigned_chat("hello from observer")});
        observer_options.capture = true;
        observer_options.linger = std::chrono::milliseconds{700};
        observer_options.timeout = std::chrono::milliseconds{5000};
        auto observer{net::run_bot(observer_options)};
        sender.join();
        ticking.store(false, std::memory_order_relaxed);
        ticker.join();
        (*server)->stop();

        expect(static_cast<bool>(observer));
        if (observer) {
            expect(has_message(*observer, "<Sender> hello from sender"));
            expect(has_message(*observer, "<Observer> hello from observer"));
            expect(assert_no_signed_chat(*observer));
            expect(login_forbids_secure_chat(*observer));
        }
        expect(assert_no_signed_chat(sender_report));
        expect(login_forbids_secure_chat(sender_report));
        expect(has_message(sender_report, "<Sender> hello from sender"));
        expect(has_message(sender_report, "<Observer> hello from observer"));
        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };

    boost::ut::tag("slow") /
        "net/chat explicit enforce_secure_profile=true stays unsigned"_test =
        [] {
            const auto dir{make_temp_dir()};
            write_network_config(dir, "enforce_secure_profile = true\n");
            auto view{mount_network(dir)};
            expect(static_cast<bool>(view));
            if (!view) {
                return;
            }
            net::server_inputs inputs{};
            inputs.protocol = refrain::test::make_test_protocol();
            auto server{net::server::start(std::move(inputs), *view)};
            expect(static_cast<bool>(server));
            if (!server) {
                return;
            }
            const auto port{(*server)->local_port()};
            std::atomic<bool> ticking{true};
            std::thread ticker{[&] {
                while (ticking.load(std::memory_order_relaxed)) {
                    (*server)->tick();
                    std::this_thread::sleep_for(std::chrono::milliseconds{2});
                }
            }};

            const auto status{raw_status_json({"127.0.0.1", port},
                                              std::chrono::milliseconds{5000})};
            expect(static_cast<bool>(status));
            if (status) {
                expect(status->find("\"enforcesSecureChat\":false") !=
                       std::string::npos);
            }

            net::bot_options options{net::endpoint{"127.0.0.1", port},
                                     "Configured"};
            options.play_actions.push_back(
                {.delay = std::chrono::milliseconds{20},
                 .body = chat_session_update()});
            options.play_actions.push_back(
                {.delay = std::chrono::milliseconds{20},
                 .body = unsigned_chat("still unsigned")});
            options.capture = true;
            options.wait_messages = 1;
            options.timeout = std::chrono::milliseconds{5000};
            auto report{net::run_bot(options)};
            ticking.store(false, std::memory_order_relaxed);
            ticker.join();
            (*server)->stop();
            expect(static_cast<bool>(report));
            if (report) {
                expect(has_message(*report, "<Configured> still unsigned"));
                expect(assert_no_signed_chat(*report));
                expect(login_forbids_secure_chat(*report));
            }
            std::error_code error;
            std::filesystem::remove_all(dir, error);
        };

    boost::ut::tag("slow") /
        "net/chat imported vanilla secure-profile=true stays unsigned"_test =
        [] {
            const auto dir{make_temp_dir()};
            auto imported{refrain::server::import_server_properties(
                "enforce-secure-profile=true\n", dir.string(),
                refrain::server::server_properties_import_mode::merge, false)};
            expect(static_cast<bool>(imported));
            if (!imported) {
                return;
            }
            {
                std::ofstream stream{dir / "network.toml",
                                     std::ios::binary | std::ios::app};
                stream << "\nbind_host = \"127.0.0.1\"\nport = 0\n"
                          "online_mode = false\n";
            }
            auto view{mount_network(dir)};
            expect(static_cast<bool>(view));
            if (!view) {
                return;
            }
            net::server_inputs inputs{};
            inputs.protocol = refrain::test::make_test_protocol();
            auto server{net::server::start(std::move(inputs), *view)};
            expect(static_cast<bool>(server));
            if (!server) {
                return;
            }
            const auto port{(*server)->local_port()};
            std::atomic<bool> ticking{true};
            std::thread ticker{[&] {
                while (ticking.load(std::memory_order_relaxed)) {
                    (*server)->tick();
                    std::this_thread::sleep_for(std::chrono::milliseconds{2});
                }
            }};

            const auto status{raw_status_json({"127.0.0.1", port},
                                              std::chrono::milliseconds{5000})};
            expect(static_cast<bool>(status));
            if (status) {
                expect(status->find("\"enforcesSecureChat\":false") !=
                       std::string::npos);
            }

            net::bot_options options{net::endpoint{"127.0.0.1", port},
                                     "Imported"};
            options.play_actions.push_back(
                {.delay = std::chrono::milliseconds{20},
                 .body = unsigned_chat("imported stays unsigned")});
            options.capture = true;
            options.wait_messages = 1;
            options.timeout = std::chrono::milliseconds{5000};
            auto report{net::run_bot(options)};
            ticking.store(false, std::memory_order_relaxed);
            ticker.join();
            (*server)->stop();
            expect(static_cast<bool>(report));
            if (report) {
                expect(
                    has_message(*report, "<Imported> imported stays unsigned"));
                expect(assert_no_signed_chat(*report));
                expect(login_forbids_secure_chat(*report));
            }
            std::error_code error;
            std::filesystem::remove_all(dir, error);
        };
};

} // namespace
