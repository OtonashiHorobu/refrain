// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// The configured player limit is checked at login verification and again at
// configuration finish. The scripted codec records outbound packets and lets
// several I/O threads reach each checkpoint together without sockets.

#include <refrain/core/config.hpp>
#include <refrain/net/protocol_codec.hpp>
#include <refrain/net/server.hpp>
#include <refrain/net/transport.hpp>
#include <refrain/net/wire.hpp>
#include <refrain/protocol/current.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::operators::operator/;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace net = refrain::net;
namespace config_cb = refrain::protocol::current::configuration::clientbound;
namespace config_sb = refrain::protocol::current::configuration::serverbound;
namespace handshake_sb = refrain::protocol::current::handshake::serverbound;
namespace login_cb = refrain::protocol::current::login::clientbound;
namespace login_sb = refrain::protocol::current::login::serverbound;
namespace play_cb = refrain::protocol::current::play::clientbound;

constexpr std::string_view server_full_key{
    "multiplayer.disconnect.server_full"};
constexpr std::string_view server_full_fallback{"The server is full!"};

class scripted_codec final : public net::protocol_codec {
    // The codec owns version identity: a scripted stub declares the same
    // window the real 777 codec publishes so the handshake admits its
    // simulated clients instead of relying on the base default, which
    // accepts nothing.
    [[nodiscard]] auto canonical_protocol() const noexcept
        -> std::uint32_t override {
        return refrain::protocol::protocol_number;
    }
    [[nodiscard]] auto accepts_protocol(std::uint32_t protocol) const
        -> bool override {
        return protocol == refrain::protocol::protocol_number;
    }
    [[nodiscard]] auto accepted_versions() const noexcept
        -> std::string_view override {
        return refrain::protocol::protocol_window;
    }

  public:
    using packet = std::pair<std::uint32_t, std::vector<std::byte>>;

    void create_connection(std::uint64_t connection) override {
        const std::lock_guard lock{mutex_};
        live_.insert(connection);
    }
    void close_connection(std::uint64_t connection) override {
        {
            const std::lock_guard lock{mutex_};
            ++released_[connection];
            live_.erase(connection);
            queues_.erase(connection);
            current_.erase(connection);
            closed_.insert(connection);
        }
        if (on_close_connection) {
            on_close_connection(connection);
        }
    }
    [[nodiscard]] auto set_compression(std::uint64_t, std::int32_t)
        -> refrain::status override {
        return refrain::status_ok();
    }
    [[nodiscard]] auto set_cipher(std::uint64_t, std::span<const std::byte>,
                                  std::span<const std::byte>)
        -> refrain::status override {
        return refrain::status_ok();
    }
    [[nodiscard]] auto feed(std::uint64_t, std::span<const std::byte>)
        -> refrain::status override {
        return refrain::status_ok();
    }
    [[nodiscard]] auto next_packet(std::uint64_t connection,
                                   std::uint32_t &packet_id,
                                   std::span<const std::byte> &payload)
        -> refrain::result<bool> override {
        std::function<void(std::uint64_t)> hook{};
        {
            const std::lock_guard lock{mutex_};
            const auto found{queues_.find(connection)};
            if (found == queues_.end() || found->second.empty()) {
                return false;
            }
            auto &next{found->second.front()};
            packet_id = next.first;
            // The payload must stay valid until the following call on this
            // connection, so keep it in the codec's own storage.
            auto &buffer{current_[connection]};
            buffer = std::move(next.second);
            found->second.pop_front();
            payload = buffer;
            if (packet_id == login_sb::hello::packet_id && on_hello) {
                hook = on_hello;
            }
            if (packet_id == config_sb::finish_configuration::packet_id &&
                on_finish_configuration) {
                hook = on_finish_configuration;
            }
        }
        if (hook) {
            hook(connection);
        }
        return true;
    }
    [[nodiscard]] auto send_packet(std::uint64_t connection,
                                   std::uint32_t packet_id,
                                   std::span<const std::byte> payload)
        -> refrain::status override {
        const std::lock_guard lock{mutex_};
        sent_[connection].emplace_back(
            packet_id, std::vector<std::byte>{payload.begin(), payload.end()});
        return refrain::status_ok();
    }
    [[nodiscard]] auto take_outbound(std::uint64_t,
                                     std::span<const std::byte> &)
        -> bool override {
        return false;
    }
    void notify_state(std::uint64_t, net::connection_state) override {}
    [[nodiscard]] auto transition(std::uint64_t, net::protocol_event event)
        -> net::connection_state override {
        if (event == net::protocol_event::configuration_acknowledged) {
            const std::lock_guard lock{mutex_};
            if (closed_.contains(configuration_connection_)) {
                ++transition_after_close_;
            }
        }
        switch (event) {
        case net::protocol_event::status_request:
            return net::connection_state::status;
        case net::protocol_event::login_request:
            return net::connection_state::login;
        case net::protocol_event::login_acknowledged:
            return net::connection_state::configuration;
        case net::protocol_event::configuration_acknowledged:
            return net::connection_state::play;
        }
        return net::connection_state::handshake;
    }

    void enqueue(std::uint64_t connection, std::uint32_t packet_id,
                 std::vector<std::byte> payload) {
        const std::lock_guard lock{mutex_};
        queues_[connection].emplace_back(packet_id, std::move(payload));
    }

    /// Called after a checkpoint packet body is dequeued and before the server
    /// acts on it, outside the codec lock so I/O threads can rendezvous there.
    std::function<void(std::uint64_t)> on_hello{};
    std::function<void(std::uint64_t)> on_finish_configuration{};
    /// Called after the codec session is released, while the server's
    /// connection teardown is still in progress.
    std::function<void(std::uint64_t)> on_close_connection{};

    void configuration_connection(std::uint64_t connection) {
        configuration_connection_ = connection;
    }
    [[nodiscard]] auto transition_after_close() const -> int {
        return transition_after_close_;
    }

    [[nodiscard]] auto live(std::uint64_t connection) -> bool {
        const std::lock_guard lock{mutex_};
        return live_.contains(connection);
    }
    [[nodiscard]] auto released(std::uint64_t connection) -> int {
        const std::lock_guard lock{mutex_};
        const auto found{released_.find(connection)};
        return found == released_.end() ? 0 : found->second;
    }
    [[nodiscard]] auto sent(std::uint64_t connection) -> std::vector<packet> {
        const std::lock_guard lock{mutex_};
        const auto found{sent_.find(connection)};
        return found == sent_.end() ? std::vector<packet>{} : found->second;
    }

  private:
    std::mutex mutex_{};
    std::unordered_map<std::uint64_t, int> released_{};
    std::unordered_map<std::uint64_t, std::deque<packet>> queues_{};
    std::unordered_map<std::uint64_t, std::vector<std::byte>> current_{};
    std::unordered_map<std::uint64_t, std::vector<packet>> sent_{};
    std::set<std::uint64_t> live_{};
    std::set<std::uint64_t> closed_{};
    std::uint64_t configuration_connection_{0};
    int transition_after_close_{0};
};

struct transport_record {
    net::transport_handler handler{};
    std::atomic<int> close_calls{0};
};

class recording_transport final : public net::transport {
  public:
    explicit recording_transport(std::shared_ptr<transport_record> record)
        : record_{std::move(record)} {}

    [[nodiscard]] auto listen(const net::endpoint &)
        -> refrain::status override {
        return refrain::status_ok();
    }
    [[nodiscard]] auto connect(const net::endpoint &)
        -> refrain::result<std::uint64_t> override {
        return 1;
    }
    void send(std::uint64_t, std::span<const std::byte>) override {}
    void close(std::uint64_t connection) override {
        record_->close_calls.fetch_add(1, std::memory_order_relaxed);
        if (record_->handler.on_close) {
            record_->handler.on_close(connection, "closed locally");
        }
    }
    void stop() noexcept override {}
    [[nodiscard]] auto connection_count() const -> std::size_t override {
        return 0;
    }
    [[nodiscard]] auto local_port() const -> std::uint16_t override {
        return 25565;
    }
    [[nodiscard]] auto descriptor() const
        -> net::transport_descriptor override {
        return net::transport_descriptor{.provider = "recording"};
    }

  private:
    std::shared_ptr<transport_record> record_;
};

template <typename Packet, typename Encoder>
[[nodiscard]] auto encode_payload(const Packet &packet, Encoder encoder)
    -> std::vector<std::byte> {
    std::vector<std::byte> payload;
    net::writer out{payload};
    static_cast<void>(encoder(out, packet));
    return payload;
}

/// Returns true when the recorded packets contain the server_full translatable
/// reason at the expected checkpoint.
[[nodiscard]] auto
has_server_full(const std::vector<scripted_codec::packet> &packets,
                std::uint32_t packet_id) -> bool {
    for (const auto &packet : packets) {
        if (packet.first != packet_id) {
            continue;
        }
        net::reader in{packet.second};
        if (packet_id == login_cb::login_disconnect::packet_id) {
            login_cb::login_disconnect decoded{};
            if (static_cast<bool>(
                    login_cb::decode_login_disconnect(in, decoded))) {
                return decoded.reason ==
                       R"({"translate":"multiplayer.disconnect.server_full","fallback":"The server is full!"})";
            }
        }
        if (packet_id == config_cb::disconnect::packet_id) {
            config_cb::disconnect decoded{};
            if (static_cast<bool>(config_cb::decode_disconnect(in, decoded))) {
                return decoded.payload.translatable &&
                       decoded.payload.translatable->key == server_full_key &&
                       decoded.payload.translatable->fallback ==
                           server_full_fallback;
            }
        }
    }
    return false;
}

struct fixture {
    std::shared_ptr<transport_record> wire{
        std::make_shared<transport_record>()};
    std::shared_ptr<scripted_codec> codec{std::make_shared<scripted_codec>()};
    std::unique_ptr<net::server> running{};
    std::filesystem::path dir{};
    std::vector<std::string> events{};
    std::vector<std::string> join_names{};
    std::vector<std::string> leave_names{};
    std::string error{};

    explicit fixture(int max_players = 1) {
        dir =
            std::filesystem::temp_directory_path() /
            ("refrain-net-max-players-" +
             std::to_string(static_cast<unsigned long long>(
                 std::chrono::steady_clock::now().time_since_epoch().count())) +
             "-" + std::to_string(max_players));
        std::filesystem::create_directories(dir);
        {
            std::ofstream stream{dir / "network.toml",
                                 std::ios::binary | std::ios::trunc};
            stream << "bind_host = \"127.0.0.1\"\nport = 0\n"
                      "online_mode = false\nmax_connections = 512\n"
                      "[status]\nmax_players = "
                   << max_players << "\n";
        }
        auto store{refrain::core::config::store::empty()};
        static_cast<void>(store.mount(
            {.name = "network", .path = (dir / "network.toml").string()}));
        static_cast<void>(store.load_all());
        auto view{store.module("network")};
        if (!view) {
            error = "network.toml did not load";
            return;
        }
        net::server_inputs inputs{};
        inputs.protocol = codec;
        inputs.player_join = [this](const net::player_identity &identity) {
            events.push_back("join");
            join_names.emplace_back(identity.name);
        };
        inputs.play_ready = [this](const net::player_identity &) {
            events.push_back("ready");
        };
        inputs.player_leave = [this](const net::player_identity &identity) {
            events.push_back("leave");
            leave_names.emplace_back(identity.name);
        };
        const auto wire_copy{wire};
        inputs.make_transport = [wire_copy](net::transport_handler handler,
                                            std::size_t) {
            wire_copy->handler = std::move(handler);
            return refrain::result<std::unique_ptr<net::transport>>{
                std::make_unique<recording_transport>(wire_copy)};
        };
        auto started{net::server::start(std::move(inputs), *view)};
        if (!started) {
            error = started.error().message;
            return;
        }
        running = std::move(*started);
    }

    ~fixture() {
        if (running) {
            running->stop();
        }
        std::error_code error_code;
        std::filesystem::remove_all(dir, error_code);
    }

    fixture(const fixture &) = delete;
    auto operator=(const fixture &) -> fixture & = delete;

    void open(std::uint64_t connection) { wire->handler.on_open(connection); }
    void drop(std::uint64_t connection) {
        wire->handler.on_close(connection, "connection reset by peer");
    }
    void feed(std::uint64_t connection, std::uint32_t packet_id,
              std::vector<std::byte> payload) {
        codec->enqueue(connection, packet_id, std::move(payload));
        wire->handler.on_data(connection, {});
    }

    void handshake(std::uint64_t connection) {
        handshake_sb::intention intention{};
        intention.protocol = 777;
        intention.host = "localhost";
        intention.port = 25565;
        intention.next = 2;
        feed(connection, handshake_sb::intention::packet_id,
             encode_payload(intention, handshake_sb::encode_intention));
    }

    void enqueue_hello(std::uint64_t connection, std::string_view name,
                       std::uint64_t profile = 0) {
        login_sb::hello hello{};
        hello.name = std::string{name};
        hello.profile_high = 0;
        hello.profile_low = profile == 0 ? connection : profile;
        codec->enqueue(connection, login_sb::hello::packet_id,
                       encode_payload(hello, login_sb::encode_hello));
    }

    void hello(std::uint64_t connection, std::string_view name,
               std::uint64_t profile = 0) {
        enqueue_hello(connection, name, profile);
        wire->handler.on_data(connection, {});
    }

    void acknowledge_login(std::uint64_t connection) {
        feed(connection, login_sb::login_acknowledged::packet_id, {});
    }

    void enqueue_finish_configuration(std::uint64_t connection) {
        codec->enqueue(connection, config_sb::finish_configuration::packet_id,
                       {});
    }

    void finish_configuration(std::uint64_t connection) {
        enqueue_finish_configuration(connection);
        wire->handler.on_data(connection, {});
    }

    void join_play(std::uint64_t connection, std::string_view name,
                   std::uint64_t profile = 0) {
        handshake(connection);
        hello(connection, name, profile);
        acknowledge_login(connection);
        finish_configuration(connection);
    }
};

suite<"net/max-players"> server_max_players_tests = [] {
    "net/server refuses logins and configuration finishes above max_players"_test =
        [] {
            fixture test{2};
            expect(static_cast<bool>(test.running));
            if (!test.running) {
                return;
            }
            constexpr std::uint64_t first{1};
            test.open(first);
            test.join_play(first, "FirstPlayer");
            expect(test.codec->live(first));
            test.running->tick();
            expect(test.events == std::vector<std::string>{"join", "ready"});

            // A login admitted while a slot is free enters configuration.
            constexpr std::uint64_t second{2};
            test.open(second);
            test.handshake(second);
            test.hello(second, "SecondPlayer");
            expect(test.codec->live(second));
            test.acknowledge_login(second);
            expect(test.codec->live(second));

            // Filling the last slot with another play session makes the
            // already-configured connection fail at configuration finish,
            // without ever entering play.
            constexpr std::uint64_t third{3};
            test.open(third);
            test.join_play(third, "ThirdPlayer");
            expect(test.codec->live(third));

            test.finish_configuration(second);
            expect(!test.codec->live(second));
            expect(test.codec->released(second) == 1);
            expect(has_server_full(test.codec->sent(second),
                                   config_cb::disconnect::packet_id));

            // Once every slot is occupied, a new login is refused during login
            // verification, before configuration starts.
            constexpr std::uint64_t fourth{4};
            test.open(fourth);
            test.handshake(fourth);
            test.hello(fourth, "FourthPlayer");
            expect(!test.codec->live(fourth));
            expect(test.codec->released(fourth) == 1);
            expect(has_server_full(test.codec->sent(fourth),
                                   login_cb::login_disconnect::packet_id));

            test.running->tick();
            expect(test.events ==
                   std::vector<std::string>{"join", "ready", "join", "ready"});
            expect(test.codec->live(first));
            expect(test.codec->live(third));
        };

    "net/server refuses a relogin above max_players without displacing a player"_test =
        [] {
            fixture test{1};
            expect(static_cast<bool>(test.running));
            if (!test.running) {
                return;
            }
            constexpr std::uint64_t first{10};
            test.open(first);
            test.join_play(first, "SamePlayer");
            expect(test.codec->live(first));

            constexpr std::uint64_t second{11};
            test.open(second);
            test.handshake(second);
            test.hello(second, "SamePlayer");
            expect(test.codec->live(first));
            expect(!test.codec->live(second));
            expect(has_server_full(test.codec->sent(second),
                                   login_cb::login_disconnect::packet_id));
        };

    "net/server reuses a player slot immediately after a disconnect"_test = [] {
        fixture test{1};
        expect(static_cast<bool>(test.running));
        if (!test.running) {
            return;
        }
        constexpr std::uint64_t first{20};
        test.open(first);
        test.join_play(first, "LeavingPlayer");
        expect(test.codec->live(first));

        test.drop(first);
        expect(!test.codec->live(first));

        constexpr std::uint64_t second{21};
        test.open(second);
        // Reconnecting with the same identity must still deliver the old
        // player's leave before the new player's join.
        test.join_play(second, "LeavingPlayer");
        expect(test.codec->live(second));
        expect(test.codec->sent(second).empty() ||
               !has_server_full(test.codec->sent(second),
                                login_cb::login_disconnect::packet_id));
        expect(std::ranges::any_of(
            test.codec->sent(second), [](const auto &packet) {
                return packet.first == play_cb::login::packet_id;
            }));
        test.running->tick();
        expect(test.events == std::vector<std::string>{"join", "ready", "leave",
                                                       "join", "ready"});
    };

    boost::ut::tag("slow") /
        "net/server admits only max_players from a concurrent login burst"_test =
        [] {
            constexpr int max_players{2};
            constexpr std::uint64_t first_connection{100};
            constexpr std::uint64_t resident_connection{90};
            constexpr std::size_t burst{6};
            constexpr std::size_t rounds{8};
            for (std::size_t round{0}; round < rounds; ++round) {
                fixture test{max_players};
                expect(static_cast<bool>(test.running));
                if (!test.running) {
                    return;
                }
                for (int index{0}; index < max_players; ++index) {
                    test.open(resident_connection +
                              static_cast<std::uint64_t>(index));
                    test.join_play(resident_connection +
                                       static_cast<std::uint64_t>(index),
                                   "Resident" + std::to_string(index));
                }
                std::vector<std::thread> threads{};
                threads.reserve(burst);
                for (std::size_t index{0}; index < burst; ++index) {
                    const auto connection{first_connection + index};
                    test.open(connection);
                    test.handshake(connection);
                    test.enqueue_hello(connection,
                                       "Burst" + std::to_string(index));
                }
                // Arm the rendezvous only after setup: the handshake packet and
                // the login hello share packet id 0, so an earlier hook would
                // fire during setup as well.
                std::barrier arrive{burst};
                test.codec->on_hello = [&arrive](std::uint64_t) {
                    arrive.arrive_and_wait();
                };
                for (std::size_t index{0}; index < burst; ++index) {
                    const auto connection{first_connection + index};
                    threads.emplace_back([&test, connection] {
                        test.wire->handler.on_data(connection, {});
                    });
                }
                for (auto &thread : threads) {
                    thread.join();
                }

                std::size_t refused{0};
                for (std::size_t index{0}; index < burst; ++index) {
                    const auto connection{first_connection + index};
                    expect(!test.codec->live(connection));
                    expect(test.codec->released(connection) == 1);
                    refused += !test.codec->live(connection) ? 1U : 0U;
                    expect(
                        has_server_full(test.codec->sent(connection),
                                        login_cb::login_disconnect::packet_id));
                }
                expect(refused == burst);
                test.running->tick();
                expect(test.events.size() ==
                       2U * static_cast<std::size_t>(max_players));
                for (int index{0}; index < max_players; ++index) {
                    expect(test.codec->live(resident_connection +
                                            static_cast<std::uint64_t>(index)));
                }
            }
        };

    boost::ut::tag("slow") /
        "net/server admits only max_players from a concurrent configuration burst"_test =
        [] {
            constexpr int max_players{2};
            constexpr std::uint64_t first_connection{200};
            constexpr std::size_t burst{6};
            constexpr std::size_t rounds{8};
            for (std::size_t round{0}; round < rounds; ++round) {
                fixture test{max_players};
                expect(static_cast<bool>(test.running));
                if (!test.running) {
                    return;
                }
                for (std::size_t index{0}; index < burst; ++index) {
                    const auto connection{first_connection + index};
                    test.open(connection);
                    test.handshake(connection);
                    test.hello(connection, "Finish" + std::to_string(index));
                    test.acknowledge_login(connection);
                    expect(test.codec->live(connection));
                    test.enqueue_finish_configuration(connection);
                }
                std::barrier arrive{burst};
                test.codec->on_finish_configuration = [&arrive](std::uint64_t) {
                    arrive.arrive_and_wait();
                };
                std::vector<std::thread> threads{};
                threads.reserve(burst);
                for (std::size_t index{0}; index < burst; ++index) {
                    const auto connection{first_connection + index};
                    threads.emplace_back([&test, connection] {
                        test.wire->handler.on_data(connection, {});
                    });
                }
                for (auto &thread : threads) {
                    thread.join();
                }

                std::size_t admitted{0};
                std::size_t refused{0};
                for (std::size_t index{0}; index < burst; ++index) {
                    const auto connection{first_connection + index};
                    const bool live{test.codec->live(connection)};
                    admitted += live ? 1U : 0U;
                    refused += !live ? 1U : 0U;
                    expect(live == (test.codec->released(connection) == 0));
                    if (live) {
                        expect(std::ranges::any_of(
                            test.codec->sent(connection),
                            [](const auto &packet) {
                                return packet.first ==
                                       play_cb::login::packet_id;
                            }));
                    } else {
                        expect(
                            has_server_full(test.codec->sent(connection),
                                            config_cb::disconnect::packet_id));
                    }
                }
                expect(admitted == static_cast<std::size_t>(max_players));
                expect(refused ==
                       burst - static_cast<std::size_t>(max_players));
                test.running->tick();
                expect(test.events.size() ==
                       2U * static_cast<std::size_t>(max_players));
            }
        };

    "net/server queues a leave before a replacement join during a slow teardown"_test =
        [] {
            fixture test{2};
            expect(static_cast<bool>(test.running));
            if (!test.running) {
                return;
            }
            constexpr std::uint64_t leaving{300};
            constexpr std::uint64_t replacement{301};
            test.open(leaving);
            test.join_play(leaving, "SamePlayer");
            test.running->tick();
            expect(test.events == std::vector<std::string>{"join", "ready"});

            // The replacement authenticates while the old slot is still
            // occupied, then waits in configuration.
            test.open(replacement);
            test.handshake(replacement);
            test.hello(replacement, "Replacement");
            test.acknowledge_login(replacement);
            test.enqueue_finish_configuration(replacement);

            std::promise<void> teardown_entered{};
            std::promise<void> release_teardown{};
            auto entered{teardown_entered.get_future()};
            auto release{release_teardown.get_future().share()};
            test.codec->on_close_connection = [&](std::uint64_t connection) {
                if (connection != leaving) {
                    return;
                }
                teardown_entered.set_value();
                release.wait();
            };

            // An abrupt drop pauses inside codec teardown while the
            // configuration finish runs on another thread. The leave must be
            // queued before `closed` frees the slot, so the replacement join
            // cannot overtake it.
            std::thread drop_thread{[&] { test.drop(leaving); }};
            entered.wait();
            test.wire->handler.on_data(replacement, {});
            expect(test.codec->live(replacement));
            expect(std::ranges::any_of(
                test.codec->sent(replacement), [](const auto &packet) {
                    return packet.first == play_cb::login::packet_id;
                }));
            release_teardown.set_value();
            drop_thread.join();
            test.running->tick();
            expect(test.events == std::vector<std::string>{"join", "ready",
                                                           "leave", "join",
                                                           "ready"});
            expect(test.leave_names == std::vector<std::string>{"SamePlayer"});
            expect(test.join_names ==
                   std::vector<std::string>{"SamePlayer", "Replacement"});
        };

    boost::ut::tag("slow") /
        "net/server does not transition a configuration whose transport closed during teardown"_test =
        [] {
            // Race configuration finish against an abrupt close: whichever
            // wins, the codec must never be transitioned after teardown has
            // released its session, and any admitted join must be paired with
            // its leave.
            for (std::uint64_t round{0}; round < 12; ++round) {
                constexpr std::uint64_t leaving{310};
                fixture test{1};
                expect(static_cast<bool>(test.running));
                if (!test.running) {
                    return;
                }
                test.open(leaving);
                test.handshake(leaving);
                test.hello(leaving, "CloseInConfiguration");
                test.acknowledge_login(leaving);
                test.enqueue_finish_configuration(leaving);
                test.codec->configuration_connection(leaving);

                std::barrier start{2};
                std::thread finish_thread{[&] {
                    start.arrive_and_wait();
                    test.wire->handler.on_data(leaving, {});
                }};
                std::thread drop_thread{[&] {
                    start.arrive_and_wait();
                    test.drop(leaving);
                }};
                finish_thread.join();
                drop_thread.join();
                test.running->tick();
                expect(test.codec->transition_after_close() == 0);
                expect(!test.codec->live(leaving));
                expect(test.codec->released(leaving) == 1);
                // A close that lands after admission but before the login
                // burst finishes skips the ready signal; one that lands after
                // ready still pairs the admitted join with its leave.
                expect(test.events.empty() ||
                       test.events ==
                           std::vector<std::string>{"join", "leave"} ||
                       test.events ==
                           std::vector<std::string>{"join", "ready", "leave"});
            }
        };

    boost::ut::tag("slow") /
        "net/server releases a replaced connection once when an abrupt drop races with relogin"_test =
        [] {
            for (std::uint64_t round{0}; round < 8; ++round) {
                constexpr std::uint64_t old_connection{320};
                constexpr std::uint64_t relogin{321};
                fixture test{2};
                expect(static_cast<bool>(test.running));
                if (!test.running) {
                    return;
                }
                test.open(old_connection);
                test.join_play(old_connection, "SamePlayer");
                test.running->tick();
                expect(test.events ==
                       std::vector<std::string>{"join", "ready"});

                test.open(relogin);
                test.handshake(relogin);
                // Match the existing play connection's profile so duplicate
                // detachment considers it the same identity.
                test.enqueue_hello(relogin, "SamePlayer", old_connection);

                std::barrier start{2};
                test.codec->on_hello = [&](std::uint64_t connection) {
                    if (connection == relogin) {
                        start.arrive_and_wait();
                    }
                };
                std::thread relogin_thread{
                    [&] { test.wire->handler.on_data(relogin, {}); }};
                std::thread drop_thread{[&] {
                    start.arrive_and_wait();
                    test.drop(old_connection);
                }};
                relogin_thread.join();
                drop_thread.join();
                test.codec->on_hello = nullptr;
                test.running->tick();

                expect(!test.codec->live(old_connection));
                expect(test.codec->released(old_connection) == 1);
                expect(test.leave_names ==
                       std::vector<std::string>{"SamePlayer"});
                expect(test.codec->live(relogin));
            }
        };
};

} // namespace
