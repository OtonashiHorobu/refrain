// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Dispatch coverage for the play packet families. Every family carries its
// own decoding, connection-state mutation and hook delivery; this test sends
// one packet from each family over the real listener and checks that the
// gameplay callbacks, queued events and clientbound answers keep their order.

#include <refrain/core/config.hpp>
#include <refrain/net/bot.hpp>
#include <refrain/net/primitives.hpp>
#include <refrain/net/server.hpp>
#include <refrain/net/wire.hpp>
#include <refrain/protocol/current.hpp>

#include <boost/ut.hpp>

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
#include <thread>
#include <utility>
#include <vector>

#include "test_protocol.hpp"

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;
using boost::ut::operators::operator/;

namespace config = refrain::core::config;
namespace net = refrain::net;
namespace common = refrain::protocol::v777::common;
namespace play_cb = refrain::protocol::current::play::clientbound;
namespace play_sb = refrain::protocol::current::play::serverbound;

/// Encode one serverbound play packet with its VarInt id prefix, the format
/// `bot_options::play_actions` sends on the wire.
template <typename Packet, typename Encoder>
[[nodiscard]] auto play_body(const Packet &packet, Encoder encode)
    -> std::vector<std::byte> {
    std::vector<std::byte> body{};
    net::writer out{body};
    out.write_varint(Packet::packet_id);
    expect(static_cast<bool>(encode(out, packet)));
    return body;
}

[[nodiscard]] auto pack_pos(std::int32_t x, std::int32_t y, std::int32_t z)
    -> std::int64_t {
    return (static_cast<std::int64_t>(x) & 0x3FFFFFFLL) << 38 |
           (static_cast<std::int64_t>(z) & 0x3FFFFFFLL) << 12 |
           (static_cast<std::int64_t>(y) & 0xFFFLL);
}

/// Latch that wakes the ticker as soon as all expected hooks have fired.
struct event_latch {
    std::mutex mutex{};
    std::condition_variable cv{};
    std::vector<std::string> entries{};
    std::size_t expected{0};

    void add(std::string entry) {
        {
            const std::lock_guard lock{mutex};
            entries.push_back(std::move(entry));
        }
        cv.notify_all();
    }
    [[nodiscard]] auto wait_for(std::size_t count,
                                std::chrono::milliseconds timeout)
        -> std::vector<std::string> {
        std::unique_lock lock{mutex};
        cv.wait_for(lock, timeout, [&] { return entries.size() >= count; });
        return entries;
    }
};

suite play_packet_family_tests = [] {
    boost::ut::tag("slow") /
        "net/play packet families preserve hook and response ordering"_test =
        [] {
            const auto stamp{
                std::chrono::steady_clock::now().time_since_epoch().count()};
            const auto dir{std::filesystem::temp_directory_path() /
                           ("refrain-play-families-" + std::to_string(stamp))};
            std::filesystem::create_directories(dir);
            {
                std::ofstream stream{dir / "network.toml",
                                     std::ios::binary | std::ios::trunc};
                stream << "bind_host = \"127.0.0.1\"\nport = 0\n"
                          "online_mode = false\nview_distance = 10\n";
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

            event_latch events{};
            net::server_inputs inputs{};
            inputs.protocol = refrain::test::make_test_protocol();
            inputs.join_state = [](const net::player_identity &) {
                return net::join_state{.mode = net::game_mode::creative};
            };
            auto tree{std::make_shared<net::command_tree>()};
            tree->nodes.push_back(net::command_node{});
            tree->root_index = 0;
            inputs.commands.tree = [tree](const net::player_identity &) {
                return tree;
            };
            inputs.commands.execute = [&events](const net::player_identity &,
                                                std::string_view command) {
                events.add("command:" + std::string{command});
                return net::command_feedback{.handled = true};
            };
            inputs.commands.suggest = [&events](const net::player_identity &,
                                                std::string_view,
                                                std::int32_t) {
                events.add("suggest");
                net::suggestion_result result{};
                result.start = 0;
                result.length = 1;
                result.entries.push_back(
                    net::suggestion_entry{.text = "help", .tooltip = ""});
                return result;
            };
            inputs.tab = [](const net::player_identity &) {
                return net::tab_view{};
            };
            inputs.movement = [&events](const net::movement_event &event) {
                events.add("move:" + std::to_string(static_cast<int>(event.x)));
            };
            inputs.start_destroy_block =
                [&events](const net::break_action_event &event) {
                    events.add("start_destroy:" + std::to_string(event.x));
                };
            inputs.place_block = [&events](std::uint64_t, std::int32_t x,
                                           std::int32_t y, std::int32_t z) {
                events.add("place:" + std::to_string(x) + ":" +
                           std::to_string(y) + ":" + std::to_string(z));
                return true;
            };
            inputs.view_distance =
                [&events](const net::view_distance_event &event) {
                    events.add("view:" + std::to_string(event.distance));
                };
            inputs.attack = [&events](const net::attack_event &event) {
                events.add("attack:" + std::to_string(event.target_entity));
            };
            inputs.held_slot = [&events](std::uint64_t, std::uint8_t slot) {
                events.add("held:" + std::to_string(slot));
            };
            inputs.respawn_request = [](std::uint64_t) { return false; };

            auto started{net::server::start(std::move(inputs), *view)};
            expect(static_cast<bool>(started));
            if (!started) {
                std::error_code error;
                std::filesystem::remove_all(dir, error);
                return;
            }
            auto running{std::move(*started)};
            const auto port{running->local_port()};

            // Ticks are driven until every expected hook has been observed,
            // rather than for a fixed linger duration.
            std::atomic<bool> done{false};
            constexpr std::size_t expected_hooks{8};
            auto ticker{std::thread{[&] {
                while (!done.load(std::memory_order_relaxed)) {
                    running->tick();
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                }
            }}};

            std::vector<net::bot_options::play_action> actions{};
            const auto push = [&](std::vector<std::byte> body) {
                actions.push_back(net::bot_options::play_action{
                    .delay = std::chrono::milliseconds{4},
                    .body = std::move(body)});
            };
            push(play_body(play_sb::keep_alive{.id = 42},
                           play_sb::encode_keep_alive));
            push(play_body(
                play_sb::move_player_pos{
                    .x = 3.0, .y = 64.0, .z = 5.0, .flags = 1},
                play_sb::encode_move_player_pos));
            push(play_body(play_sb::player_action{.action = 0,
                                                  .position = pack_pos(1, 2, 3),
                                                  .direction = 0,
                                                  .sequence = 7},
                           play_sb::encode_player_action));
            push(play_body(play_sb::use_item_on{.hand = 0,
                                                .position = pack_pos(4, 5, 6),
                                                .face = 1,
                                                .click_x = 0.0F,
                                                .click_y = 0.0F,
                                                .click_z = 0.0F,
                                                .inside = true,
                                                .world_border = false,
                                                .sequence = 9},
                           play_sb::encode_use_item_on));
            push(play_body(play_sb::chat_command{.command = "help"},
                           play_sb::encode_chat_command));
            push(play_body(play_sb::command_suggestion{.id = 5, .command = "h"},
                           play_sb::encode_command_suggestion));
            push(play_body(
                play_sb::set_creative_mode_slot{
                    .slot_num = 1,
                    .item_stack = net::item_stack{.count = 1, .item_id = 1}},
                play_sb::encode_set_creative_mode_slot));
            push(play_body(play_sb::set_carried_item{.slot = 4},
                           play_sb::encode_set_carried_item));
            push(play_body(play_sb::container_close{.container_id = 0},
                           play_sb::encode_container_close));
            push(play_body(
                play_sb::container_click{
                    .payload = net::container_click_data{.container_id = 0,
                                                         .state_id = 3,
                                                         .slot_num = 7,
                                                         .button_num = 0,
                                                         .container_input = 0}},
                play_sb::encode_container_click));
            common::client_information_data info{};
            info.view_distance = 40;
            push(play_body(play_sb::client_information{.information = info},
                           play_sb::encode_client_information));
            push(play_body(play_sb::attack{.entity_id = 17},
                           play_sb::encode_attack));
            // Parse-only and client-state packets that carry no hook: their
            // survival is proven by the pong response that follows them.
            push(play_body(play_sb::player_loaded{},
                           play_sb::encode_player_loaded));
            push(play_body(play_sb::client_tick_end{},
                           play_sb::encode_client_tick_end));
            push(play_body(play_sb::ping_request{.time = 99},
                           play_sb::encode_ping_request));

            net::bot_options bot_options{net::endpoint{"127.0.0.1", port},
                                         "FamilyBot"};
            bot_options.play_actions = std::move(actions);
            bot_options.capture = true;
            bot_options.linger = std::chrono::milliseconds{250};
            auto report{net::run_bot(bot_options)};
            const auto observed{
                events.wait_for(expected_hooks, std::chrono::seconds{2})};
            done.store(true, std::memory_order_relaxed);
            ticker.join();
            std::error_code error;
            std::filesystem::remove_all(dir, error);

            expect(static_cast<bool>(report));
            if (!report) {
                return;
            }
            // The ordered hooks prove each packet family reached its own
            // handler; the clamped viewport proves policy stayed in place.
            expect(observed == std::vector<std::string>{
                                   "move:3", "start_destroy:1", "place:4:6:6",
                                   "command:help", "suggest", "held:4",
                                   "view:10", "attack:17"});
            expect(observed.size() == expected_hooks);
            // Client-state packets are queued for the simulation thread; check
            // their contents rather than only their arrival.
            const auto creative{running->take_creative_slots()};
            expect(creative.size() == 1U);
            if (creative.size() == 1U) {
                expect(creative[0].slot == 1);
                expect(creative[0].item_id == 1U);
                expect(creative[0].count == 1U);
            }
            const auto closes{running->take_container_closes()};
            expect(closes.size() == 1U);
            if (closes.size() == 1U) {
                expect(closes[0].container_id == 0);
            }
            const auto clicks{running->take_container_clicks()};
            expect(clicks.size() == 1U);
            if (clicks.size() == 1U) {
                expect(clicks[0].state_id == 3);
                expect(clicks[0].slot == 7);
            }
            // The five clientbound answers from the block, command and ping
            // families must arrive in the same order as their triggering
            // packets, including after the parse-only packets.
            running->stop();
            std::vector<std::uint32_t> answers{};
            for (const auto &packet : report->capture) {
                if (packet.state == 2U && // bot_state::play
                    (packet.id == play_cb::block_changed_ack::packet_id ||
                     packet.id == play_cb::block_update::packet_id ||
                     packet.id == play_cb::command_suggestions::packet_id ||
                     packet.id == play_cb::pong_response::packet_id)) {
                    answers.push_back(packet.id);
                }
            }
            expect(answers == std::vector<std::uint32_t>{
                                  play_cb::block_changed_ack::packet_id,
                                  play_cb::block_update::packet_id,
                                  play_cb::block_changed_ack::packet_id,
                                  play_cb::command_suggestions::packet_id,
                                  play_cb::pong_response::packet_id});
        };
};

} // namespace
