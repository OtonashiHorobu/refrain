// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Network hook migration: the packet filter is a `decide` event and the
// movement/teleport pose transforms are `pipeline` events dispatched through
// the server's typed hook bus, preserving the existing callback behavior when
// no event bus is attached.

#include <refrain/contracts/services/hooks.hpp>
#include <refrain/core/config.hpp>
#include <refrain/core/event.hpp>
#include <refrain/net/protocol_codec.hpp>
#include <refrain/net/server.hpp>
#include <refrain/net/transport.hpp>
#include <refrain/net/wire.hpp>
#include <refrain/protocol/current.hpp>

#include <support/scratch_directory.hpp>

#include <boost/ut.hpp>

#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace net = ::refrain::net;
namespace hooks = ::refrain::services::hooks;
namespace events = ::refrain::core::events;
namespace handshake_sb = ::refrain::protocol::current::handshake::serverbound;
namespace login_sb = ::refrain::protocol::current::login::serverbound;
namespace config_sb = ::refrain::protocol::current::configuration::serverbound;
namespace play_sb = ::refrain::protocol::current::play::serverbound;

/// Codec handing the server scripted packets without sockets.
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
        const std::lock_guard lock{mutex_};
        live_.erase(connection);
        queues_.erase(connection);
        current_.erase(connection);
    }
    [[nodiscard]] auto set_compression(std::uint64_t, std::int32_t)
        -> ::refrain::status override {
        return ::refrain::status_ok();
    }
    [[nodiscard]] auto set_cipher(std::uint64_t, std::span<const std::byte>,
                                  std::span<const std::byte>)
        -> ::refrain::status override {
        return ::refrain::status_ok();
    }
    [[nodiscard]] auto feed(std::uint64_t, std::span<const std::byte>)
        -> ::refrain::status override {
        return ::refrain::status_ok();
    }
    [[nodiscard]] auto next_packet(std::uint64_t connection,
                                   std::uint32_t &packet_id,
                                   std::span<const std::byte> &payload)
        -> ::refrain::result<bool> override {
        const std::lock_guard lock{mutex_};
        const auto found{queues_.find(connection)};
        if (found == queues_.end() || found->second.empty()) {
            return false;
        }
        auto &next{found->second.front()};
        packet_id = next.first;
        auto &buffer{current_[connection]};
        buffer = std::move(next.second);
        found->second.pop_front();
        payload = buffer;
        return true;
    }
    [[nodiscard]] auto send_packet(std::uint64_t, std::uint32_t,
                                   std::span<const std::byte>)
        -> ::refrain::status override {
        return ::refrain::status_ok();
    }
    [[nodiscard]] auto take_outbound(std::uint64_t,
                                     std::span<const std::byte> &)
        -> bool override {
        return false;
    }
    void notify_state(std::uint64_t, net::connection_state) override {}
    [[nodiscard]] auto transition(std::uint64_t, net::protocol_event event)
        -> net::connection_state override {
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

    [[nodiscard]] auto live(std::uint64_t connection) -> bool {
        const std::lock_guard lock{mutex_};
        return live_.contains(connection);
    }

  private:
    std::mutex mutex_{};
    std::unordered_map<std::uint64_t, std::deque<packet>> queues_{};
    std::unordered_map<std::uint64_t, std::vector<std::byte>> current_{};
    std::set<std::uint64_t> live_{};
};

struct transport_record {
    std::mutex mutex{};
    std::size_t closes{0};
    net::transport_handler handler{};

    [[nodiscard]] auto close_calls() -> std::size_t {
        const std::lock_guard lock{mutex};
        return closes;
    }
};

class recording_transport final : public net::transport {
  public:
    explicit recording_transport(std::shared_ptr<transport_record> record)
        : record_{std::move(record)} {}

    [[nodiscard]] auto listen(const net::endpoint &)
        -> ::refrain::status override {
        return ::refrain::status_ok();
    }
    [[nodiscard]] auto connect(const net::endpoint &)
        -> ::refrain::result<std::uint64_t> override {
        return std::uint64_t{1};
    }
    void send(std::uint64_t, std::span<const std::byte>) override {}
    void close(std::uint64_t connection) override {
        {
            const std::lock_guard lock{record_->mutex};
            ++record_->closes;
        }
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

struct fixture {
    ::refrain::test_support::scratch_directory directory{};
    std::shared_ptr<scripted_codec> codec{std::make_shared<scripted_codec>()};
    std::shared_ptr<transport_record> wire{
        std::make_shared<transport_record>()};
    std::unique_ptr<net::server> running{};
    events::typed_bus hooks{};
    std::string error{};

    fixture(bool attach_hooks, net::movement_handler movement = {},
            net::teleport_confirm_handler teleport = {},
            std::string_view extra_config = {}) {
        const auto config_path{directory.path() / "network.toml"};
        {
            std::ofstream stream{config_path,
                                 std::ios::binary | std::ios::trunc};
            stream << "bind_host = \"127.0.0.1\"\nport = 0\n"
                      "online_mode = false\n";
            stream << extra_config;
        }
        auto store{::refrain::core::config::store::empty()};
        static_cast<void>(
            store.mount({.name = "network", .path = config_path.string()}));
        static_cast<void>(store.load_all());
        auto view{store.module("network")};
        if (!view) {
            error = "network.toml did not load";
            return;
        }
        net::server_inputs inputs{};
        inputs.protocol = codec;
        inputs.hook_events = attach_hooks ? &hooks : nullptr;
        inputs.movement = std::move(movement);
        inputs.teleport_confirm = std::move(teleport);
        const auto wire_copy{wire};
        inputs.make_transport = [wire_copy](net::transport_handler handler,
                                            std::size_t) {
            wire_copy->handler = std::move(handler);
            return ::refrain::result<std::unique_ptr<net::transport>>{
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
    }

    fixture(const fixture &) = delete;
    auto operator=(const fixture &) -> fixture & = delete;

    void open(std::uint64_t connection) { wire->handler.on_open(connection); }

    void feed(std::uint64_t connection, std::uint32_t packet_id,
              std::vector<std::byte> payload) {
        codec->enqueue(connection, packet_id, std::move(payload));
        wire->handler.on_data(connection, {});
    }

    void join_play(std::uint64_t connection, std::string_view name) {
        handshake_sb::intention intention{};
        intention.protocol = 777;
        intention.host = "localhost";
        intention.port = 25565;
        intention.next = 2;
        feed(connection, handshake_sb::intention::packet_id,
             encode_payload(intention, handshake_sb::encode_intention));

        login_sb::hello hello{};
        hello.name = std::string{name};
        feed(connection, login_sb::hello::packet_id,
             encode_payload(hello, login_sb::encode_hello));

        feed(connection, login_sb::login_acknowledged::packet_id, {});
        feed(connection, config_sb::finish_configuration::packet_id, {});
    }
};

bool handshake_payload(fixture &test, std::uint64_t connection) {
    handshake_sb::intention intention{};
    intention.protocol = 777;
    intention.host = "localhost";
    intention.port = 25565;
    intention.next = 2;
    test.feed(connection, handshake_sb::intention::packet_id,
              encode_payload(intention, handshake_sb::encode_intention));
    return test.codec->live(connection);
}

const suite net_hook_event_tests = [] {
    "hooks/packet filter is a decide event before packet handlers"_test = [] {
        fixture test{true};
        expect(test.running != nullptr);
        if (test.running == nullptr) {
            return;
        }
        enum class mode { pass, reject, allow, throw_error };
        struct observed {
            mode current{mode::pass};
            std::vector<std::uint32_t> high_calls{};
            std::uint64_t last_size{0};
            std::size_t low_calls{0};
        };
        observed state{};
        auto high{test.hooks.subscribe<hooks::packet_filter>(
            [&state](const hooks::packet_filter &event) {
                state.high_calls.push_back(event.packet_id);
                state.last_size = event.payload_size;
                if (state.current == mode::reject) {
                    return ::refrain::contracts::event_decision{
                        .decided = true,
                        .outcome = std::unexpected{::refrain::make_error(
                            ::refrain::error_code::permission_denied,
                            "blocked by packet filter")}};
                }
                if (state.current == mode::allow) {
                    return ::refrain::contracts::event_decision{
                        .decided = true, .outcome = ::refrain::status_ok()};
                }
                if (state.current == mode::throw_error) {
                    throw std::runtime_error{"packet filter failed"};
                }
                return ::refrain::contracts::event_decision{.decided = false};
            },
            events::event_priority::high, "refrain.test.net", 0)};
        auto low{test.hooks.subscribe<hooks::packet_filter>(
            [&state](const hooks::packet_filter &) {
                ++state.low_calls;
                return ::refrain::contracts::event_decision{.decided = false};
            },
            events::event_priority::normal, "refrain.test.net", 1)};

        // A passing decision lets the handshake packet reach its handler.
        test.open(1);
        expect(handshake_payload(test, 1));
        expect(state.high_calls.size() == 1U);
        expect(state.low_calls == 1U);
        expect(state.high_calls.front() == handshake_sb::intention::packet_id);
        expect(state.last_size > 0U);
        expect(test.wire->close_calls() == 0U);

        // A veto rejects the packet before the state handler runs and skips
        // the lower-priority listener.
        state.current = mode::reject;
        test.open(2);
        static_cast<void>(handshake_payload(test, 2)); // closes connection 2
        expect(state.high_calls.size() == 2U);
        expect(state.low_calls == 1U);
        expect(test.wire->close_calls() == 1U);

        // An explicit accept decision stops the decision chain as well.
        state.current = mode::allow;
        test.open(3);
        expect(handshake_payload(test, 3));
        expect(state.high_calls.size() == 3U);
        expect(state.low_calls == 1U);
        expect(test.wire->close_calls() == 1U);

        // A throwing listener fails closed: the packet is rejected and the
        // lower-priority listener does not run.
        state.current = mode::throw_error;
        test.open(5);
        static_cast<void>(handshake_payload(test, 5)); // closes connection 5
        expect(state.high_calls.size() == 4U);
        expect(state.low_calls == 1U);
        expect(test.wire->close_calls() == 2U);

        // No listener decision accepts, matching the pre-filter behavior.
        test.hooks.unsubscribe(high);
        test.hooks.unsubscribe(low);
        test.open(4);
        expect(handshake_payload(test, 4));
        expect(test.wire->close_calls() == 2U);
    };

    "hooks/movement transform pipeline matches the direct callback"_test = [] {
        // Baseline: the direct callback receives the raw packet pose.
        std::vector<net::movement_event> direct{};
        // Start a second server with the callback attached.
        fixture with_callback{false,
                              [&direct](const net::movement_event &event) {
                                  direct.push_back(event);
                              }};
        expect(with_callback.running != nullptr);
        if (with_callback.running == nullptr) {
            return;
        }
        with_callback.open(1);
        with_callback.join_play(1, "Mover");
        with_callback.running->tick();
        play_sb::accept_teleportation accept{};
        accept.id = 1;
        accept.x = 1.0;
        accept.y = 65.0;
        accept.z = 1.0;
        accept.y_rot = 0.0F;
        accept.x_rot = 0.0F;
        with_callback.feed(
            1, play_sb::accept_teleportation::packet_id,
            encode_payload(accept, play_sb::encode_accept_teleportation));
        with_callback.running->tick();
        play_sb::move_player_pos move{};
        move.x = 4.0;
        move.y = 65.0;
        move.z = 2.0;
        move.flags = 1;
        with_callback.feed(
            1, play_sb::move_player_pos::packet_id,
            encode_payload(move, play_sb::encode_move_player_pos));
        with_callback.running->tick();
        expect(direct.size() == 1U);
        if (direct.empty()) {
            return;
        }
        expect(direct.front().connection == 1U);
        expect(direct.front().x == 4.0);
        expect(direct.front().y == 65.0);
        expect(direct.front().z == 2.0);

        // Pipeline: listeners are ordered by `(submod_id, declaration index)`
        // for equal priority; the callback is the terminal consumer and must
        // receive the final transformed pose.
        std::vector<net::movement_event> applied{};
        fixture piped{true, [&applied](const net::movement_event &event) {
                          applied.push_back(event);
                      }};
        expect(piped.running != nullptr);
        if (piped.running == nullptr) {
            return;
        }
        std::vector<std::string> order{};
        std::vector<double> observed_x{};
        auto a_mod{piped.hooks.subscribe<hooks::movement_transform>(
            [&order, &observed_x](const hooks::movement_transform &event)
                -> ::refrain::result<hooks::movement_transform> {
                order.push_back("a.mod");
                observed_x.push_back(event.x);
                hooks::movement_transform next{event};
                next.x += 1.0;
                return next;
            },
            events::event_priority::normal, "a.mod", 0)};
        auto z_mod{piped.hooks.subscribe<hooks::movement_transform>(
            [&order, &observed_x](const hooks::movement_transform &event)
                -> ::refrain::result<hooks::movement_transform> {
                order.push_back("z.mod");
                observed_x.push_back(event.x);
                hooks::movement_transform next{event};
                next.x *= 2.0;
                return next;
            },
            events::event_priority::normal, "z.mod", 0)};
        piped.open(1);
        piped.join_play(1, "Mover");
        piped.running->tick();
        piped.feed(
            1, play_sb::accept_teleportation::packet_id,
            encode_payload(accept, play_sb::encode_accept_teleportation));
        piped.running->tick();
        piped.feed(1, play_sb::move_player_pos::packet_id,
                   encode_payload(move, play_sb::encode_move_player_pos));
        piped.running->tick();
        expect(order == (std::vector<std::string>{"a.mod", "z.mod"}));
        expect(observed_x == (std::vector<double>{4.0, 5.0}));
        expect(applied.size() == 1U);
        if (!applied.empty()) {
            // (4 + 1) * 2: the final value of the pipeline is applied.
            expect(applied.front().connection == 1U);
            expect(applied.front().x == 10.0);
            expect(applied.front().y == 65.0);
            expect(applied.front().z == 2.0);
            expect(applied.front().on_ground);
        }
        piped.hooks.unsubscribe(a_mod);
        piped.hooks.unsubscribe(z_mod);
    };

    "hooks/teleport transform pipeline applies the final pose"_test = [] {
        std::vector<net::teleport_confirm_event> applied{};
        fixture test{
            true, {}, [&applied](const net::teleport_confirm_event &event) {
                applied.push_back(event);
            }};
        expect(test.running != nullptr);
        if (test.running == nullptr) {
            return;
        }
        std::vector<std::string> order{};
        auto a_mod{test.hooks.subscribe<hooks::teleport_transform>(
            [&order](const hooks::teleport_transform &event)
                -> ::refrain::result<hooks::teleport_transform> {
                order.push_back("a.mod");
                hooks::teleport_transform next{event};
                next.reported_x += 1.0;
                return next;
            },
            events::event_priority::normal, "a.mod", 0)};
        auto z_mod{test.hooks.subscribe<hooks::teleport_transform>(
            [&order](const hooks::teleport_transform &event)
                -> ::refrain::result<hooks::teleport_transform> {
                order.push_back("z.mod");
                hooks::teleport_transform next{event};
                next.reported_z *= 2.0;
                return next;
            },
            events::event_priority::normal, "z.mod", 0)};
        test.open(1);
        test.join_play(1, "Mover");
        test.running->tick();
        play_sb::accept_teleportation accept{};
        accept.id = 1;
        accept.x = 4.0;
        accept.y = 65.0;
        accept.z = 2.0;
        accept.y_rot = 0.0F;
        accept.x_rot = 0.0F;
        test.feed(1, play_sb::accept_teleportation::packet_id,
                  encode_payload(accept, play_sb::encode_accept_teleportation));
        test.running->tick();
        expect(order == (std::vector<std::string>{"a.mod", "z.mod"}));
        expect(applied.size() == 1U);
        if (!applied.empty()) {
            const auto &event{applied.front()};
            expect(event.connection == 1U);
            expect(event.reported_x == 5.0);
            expect(event.reported_y == 65.0);
            expect(event.reported_z == 4.0);
            expect(event.mode == net::teleport_confirmation_mode::vanilla);
        }
        test.hooks.unsubscribe(a_mod);
        test.hooks.unsubscribe(z_mod);
    };
};

} // namespace
