// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Chunk lifecycle at the service seam: the streamer decides whether a column
// must come from the generator, and the runtime world decides whether a column
// survives a save and reload. A resident column is served from the world and is
// never handed to the generator again, including after its viewport is left
// and re-entered. The store half writes a generated column, reloads it and
// compares the content by state hash and block values.

#include <refrain/core/time.hpp>
#include <refrain/data/checksum.hpp>
#include <refrain/platform/process.hpp>
#include <refrain/server/chunk_service.hpp>
#include <refrain/server/chunk_streamer.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/create.hpp>
#include <refrain/world/model.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "support/scratch_directory.hpp"

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;
using boost::ut::operators::operator/;

namespace server = refrain::server;
namespace session = refrain::session;
namespace sim = refrain::sim;
namespace world = refrain::world;
namespace test_support = refrain::test_support;

/// One chunk coordinate as the fake encoder writes it into the body, so a test
/// can read the order the streamer drained without decoding a packet.
struct coordinate {
    std::int32_t x{0};
    std::int32_t z{0};

    friend auto operator==(const coordinate &, const coordinate &)
        -> bool = default;
};

/// Records the chunk batches and forgets the streamer produces.
class recording_gateway final : public server::play_gateway {
  public:
    struct batch {
        std::uint64_t connection{0};
        std::vector<std::vector<std::byte>> packets{};
    };

    struct forgotten_chunk {
        std::uint64_t connection{0};
        std::int32_t chunk_x{0};
        std::int32_t chunk_z{0};
    };

    [[nodiscard]] auto available() const -> bool override { return true; }

    void send_raw(std::uint64_t, std::span<const std::byte>) override {}

    [[nodiscard]] auto active_connections() const
        -> std::vector<std::uint64_t> override {
        return active;
    }

    [[nodiscard]] auto backlog(std::uint64_t connection) const
        -> std::size_t override {
        const auto found{backlogs.find(connection)};
        return found == backlogs.end() ? 0U : found->second;
    }

    /// Bytes the gateway reports queued per connection. A test raises one to
    /// make the streamer starve that client.
    std::unordered_map<std::uint64_t, std::size_t> backlogs{};

    void send_chunk_batch(std::uint64_t connection, std::int32_t, std::int32_t,
                          std::span<const std::vector<std::byte>> packets,
                          bool) override {
        batches.push_back(batch{
            .connection = connection,
            .packets = std::vector<std::vector<std::byte>>{packets.begin(),
                                                           packets.end()},
        });
    }

    void send_forget_chunk(std::uint64_t connection, std::int32_t chunk_x,
                           std::int32_t chunk_z) override {
        forgotten.push_back(forgotten_chunk{
            .connection = connection,
            .chunk_x = chunk_x,
            .chunk_z = chunk_z,
        });
    }

    [[nodiscard]] auto take_creative_slots()
        -> std::vector<refrain::net::creative_slot_event> override {
        return {};
    }
    [[nodiscard]] auto take_container_closes()
        -> std::vector<refrain::net::container_close_event> override {
        return {};
    }
    [[nodiscard]] auto take_container_clicks()
        -> std::vector<refrain::net::container_click_event> override {
        return {};
    }

    void send_container_content(std::uint64_t, std::int32_t, std::int32_t,
                                std::span<const refrain::net::item_stack>,
                                const refrain::net::item_stack &) override {}
    void send_container_set_slot(std::uint64_t, std::int32_t, std::int32_t,
                                 std::int16_t,
                                 const refrain::net::item_stack &) override {}
    void send_cursor_item(std::uint64_t,
                          const refrain::net::item_stack &) override {}

    std::vector<std::uint64_t> active{};
    std::vector<batch> batches{};
    std::vector<forgotten_chunk> forgotten{};
};

/// Shared counters between a test and the encoder it installs.
struct encode_log {
    std::size_t calls{0};
};

/// A minimal valid column: one stone section at y=0 with a plains biome.
[[nodiscard]] auto make_column() -> sim::storage_chunk {
    sim::storage_chunk column{};
    column.format_version = world::chunk_format_version;
    column.status = world::chunk_status::full;
    column.y_pos = 0;
    world::section_record section{};
    section.y = 0;
    section.kind = world::section_kind::single_value;
    section.bits_per_entry = 0;
    section.block_count = static_cast<std::uint16_t>(world::section_volume);
    section.biome_kind = world::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    section.palette.push_back(world::palette_entry{
        .key = "minecraft:stone",
        .count = static_cast<std::uint16_t>(world::section_volume),
        .state = 0,
    });
    column.sections.push_back(std::move(section));
    return column;
}

/// The streamed coordinates of one connection, in wire order.
[[nodiscard]] auto streamed(const recording_gateway &gateway,
                            std::uint64_t connection)
    -> std::vector<coordinate> {
    std::vector<coordinate> out{};
    for (const auto &batch : gateway.batches) {
        if (batch.connection != connection) {
            continue;
        }
        for (const auto &body : batch.packets) {
            coordinate value{};
            if (body.size() == sizeof(value)) {
                std::memcpy(&value, body.data(), sizeof(value));
            }
            out.push_back(value);
        }
    }
    return out;
}

/// A column source backed by a runtime world: a column the world holds is
/// encoded, an absent one fails with `not_found` exactly like the live source.
[[nodiscard]] auto make_encoder(sim::world &runtime,
                                std::shared_ptr<encode_log> log)
    -> server::chunk_streamer::chunk_encoder {
    return [&runtime, log](
               const server::chunk_packet_source &,
               sim::chunk_pos pos) -> refrain::result<std::vector<std::byte>> {
        ++log->calls;
        if (runtime.find_chunk(pos) == nullptr) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::not_found, "column is not resident")};
        }
        const coordinate value{pos.x, pos.z};
        std::vector<std::byte> body(sizeof(value));
        std::memcpy(body.data(), &value, sizeof(value));
        return body;
    };
}

/// Rows of one viewport in the order the streamer queues them: ring by ring,
/// then by z and x.
[[nodiscard]] auto viewport_order(std::int32_t radius)
    -> std::vector<coordinate> {
    std::vector<coordinate> out{};
    for (std::int32_t distance{0}; distance <= radius; ++distance) {
        for (std::int32_t dz{-distance}; dz <= distance; ++dz) {
            for (std::int32_t dx{-distance}; dx <= distance; ++dx) {
                if (std::max(std::abs(dx), std::abs(dz)) != distance) {
                    continue;
                }
                out.push_back({dx, dz});
            }
        }
    }
    return out;
}

/// Logical time of the streamer's drain budget. A test that is not about the
/// budget freezes it, so the observed stream is a function of the queued
/// columns instead of how long the host took to run an encode.
[[nodiscard]] auto frozen_time() -> server::chunk_streamer::budget_clock {
    return [] { return std::int64_t{0}; };
}

/// Streamer of the stream tests, with the frozen drain clock.
[[nodiscard]] auto make_streamer(recording_gateway &gateway,
                                 server::chunk_packet_source source)
    -> server::chunk_streamer {
    return server::chunk_streamer{gateway, std::move(source),
                                  server::chunk_streamer::backlog_limits{},
                                  frozen_time()};
}

suite<"server/chunk-service"> chunk_service_tests = [] {
    "server/chunk stream serves a resident column without generating it"_test =
        [] {
            test_support::scratch_directory scratch;
            const auto path{(scratch.path() / "world").string()};
            expect(static_cast<bool>(world::create_world(path, 7, "probe")));
            auto opened{sim::world::open(path)};
            expect(static_cast<bool>(opened));
            if (!opened) {
                return;
            }
            auto &runtime{*opened};
            for (std::int32_t z{-1}; z <= 1; ++z) {
                for (std::int32_t x{-1}; x <= 1; ++x) {
                    auto inserted{runtime.insert_chunk(sim::chunk_pos{x, z},
                                                       make_column())};
                    expect(static_cast<bool>(inserted))
                        << (inserted ? std::string{}
                                     : inserted.error().message);
                }
            }

            recording_gateway gateway;
            gateway.active = {1};
            auto log{std::make_shared<encode_log>()};
            auto streamer{
                make_streamer(gateway, server::chunk_packet_source{})};
            streamer.set_encoder(make_encoder(runtime, log));
            std::vector<coordinate> requested{};
            streamer.set_chunk_requester(
                [&requested](std::int32_t x, std::int32_t z) {
                    requested.push_back({x, z});
                    return true;
                });
            session::chunk_tracker views;
            static_cast<void>(views.update(1, 0, 0, 1));

            const auto expected{viewport_order(1)};
            for (std::size_t guard{0};
                 streamed(gateway, 1).size() < expected.size() && guard < 8;
                 ++guard) {
                streamer.tick(views);
            }
            expect(streamed(gateway, 1) == expected);
            expect(requested.empty());

            // Walk one viewport away and back. The destination columns are
            // absent and may be generated; the origin columns are resident and
            // must be served again without asking the generator.
            static_cast<void>(views.update(1, 8, 8, 1));
            streamer.tick(views);
            const auto sent_after_leaving{streamed(gateway, 1).size()};
            static_cast<void>(views.update(1, 0, 0, 1));
            for (std::size_t guard{0};
                 streamed(gateway, 1).size() <
                     sent_after_leaving + expected.size() &&
                 guard < 8;
                 ++guard) {
                streamer.tick(views);
            }
            expect(streamed(gateway, 1).size() ==
                   sent_after_leaving + expected.size());
            // The origin bodies were still in the encoded cache, so the return
            // trip is served without a single new encode.
            expect(streamer.cache_hits() == expected.size());
            expect(streamer.cache_misses() == expected.size());
            for (const auto &position : requested) {
                const auto in_origin_view{
                    std::max(std::abs(position.x), std::abs(position.z)) <= 1};
                expect(!in_origin_view);
            }
        };

    "server/chunk stream asks for a missing column once while it is in flight"_test =
        [] {
            test_support::scratch_directory scratch;
            const auto path{(scratch.path() / "world").string()};
            expect(static_cast<bool>(world::create_world(path, 7, "probe")));
            auto opened{sim::world::open(path)};
            expect(static_cast<bool>(opened));
            if (!opened) {
                return;
            }
            auto &runtime{*opened};

            recording_gateway gateway;
            gateway.active = {2};
            auto log{std::make_shared<encode_log>()};
            auto streamer{
                make_streamer(gateway, server::chunk_packet_source{})};
            streamer.set_encoder(make_encoder(runtime, log));
            std::vector<coordinate> requested{};
            streamer.set_chunk_requester(
                [&requested](std::int32_t x, std::int32_t z) {
                    requested.push_back({x, z});
                    return true;
                });
            session::chunk_tracker views;
            static_cast<void>(views.update(2, 20, 20, 0));

            // The column is not resident and the requester never answers: the
            // streamer must not encode it again on every tick.
            for (int tick{0}; tick < 5; ++tick) {
                streamer.tick(views);
            }
            expect(requested == std::vector<coordinate>{{20, 20}});
            expect(log->calls == 1U);
            // A failed lookup for a column that is still generating is not a
            // cache miss; the cache never held a body the world could give.
            expect(streamer.cache_misses() == 0U);
            expect(streamed(gateway, 2).empty());

            // The generator answered and the world adopted the column.
            auto inserted{
                runtime.insert_chunk(sim::chunk_pos{20, 20}, make_column())};
            expect(static_cast<bool>(inserted));
            streamer.chunk_ready(20, 20);
            streamer.tick(views);
            expect(streamed(gateway, 2) == std::vector<coordinate>{{20, 20}});
            expect(requested.size() == 1U);
        };

    "server/chunk stream clears the in-flight marker when a column arrives off screen"_test =
        [] {
            test_support::scratch_directory scratch;
            const auto path{(scratch.path() / "world").string()};
            expect(static_cast<bool>(world::create_world(path, 7, "probe")));
            auto opened{sim::world::open(path)};
            expect(static_cast<bool>(opened));
            if (!opened) {
                return;
            }
            auto &runtime{*opened};

            recording_gateway gateway;
            gateway.active = {3};
            auto log{std::make_shared<encode_log>()};
            auto streamer{
                make_streamer(gateway, server::chunk_packet_source{})};
            streamer.set_encoder(make_encoder(runtime, log));
            std::vector<coordinate> requested{};
            streamer.set_chunk_requester(
                [&requested](std::int32_t x, std::int32_t z) {
                    requested.push_back({x, z});
                    return true;
                });
            session::chunk_tracker views;
            static_cast<void>(views.update(3, 0, 0, 0));
            streamer.tick(views);
            expect(requested == std::vector<coordinate>{{0, 0}});

            // The player is two viewports away when the column arrives.
            static_cast<void>(views.update(3, 40, 40, 0));
            streamer.tick(views);
            auto inserted{
                runtime.insert_chunk(sim::chunk_pos{0, 0}, make_column())};
            expect(static_cast<bool>(inserted));
            streamer.chunk_ready(0, 0);

            static_cast<void>(views.update(3, 0, 0, 0));
            streamer.tick(views);
            expect(streamed(gateway, 3) == std::vector<coordinate>{{0, 0}});
            expect(std::count(requested.begin(), requested.end(),
                              coordinate{0, 0}) == 1);
        };

    "server/chunk residency follows the viewport and reloads left columns from disk"_test =
        [] {
            test_support::scratch_directory scratch;
            const auto path{(scratch.path() / "world").string()};
            expect(static_cast<bool>(world::create_world(path, 7, "probe")));
            // Every column of every viewport the walk visits exists on disk
            // before the walk starts; the world keeps none of them resident.
            {
                auto writer{sim::world::open(path)};
                expect(static_cast<bool>(writer));
                if (!writer) {
                    return;
                }
                for (std::int32_t x{-10}; x <= 10; ++x) {
                    for (std::int32_t z{-1}; z <= 1; ++z) {
                        auto inserted{writer->insert_chunk(sim::chunk_pos{x, z},
                                                           make_column())};
                        expect(static_cast<bool>(inserted))
                            << (inserted ? std::string{}
                                         : inserted.error().message);
                    }
                }
                expect(static_cast<bool>(writer->flush()));
                writer->unload_all();
                expect(writer->loaded_chunks() == 0U);
            }

            auto opened{sim::world::open(path)};
            expect(static_cast<bool>(opened));
            if (!opened) {
                return;
            }
            auto &runtime{*opened};
            const auto port{server::make_borrowed_world_port(runtime)};
            recording_gateway gateway;
            gateway.active = {9};
            server::chunk_service service;
            service.attach(
                gateway, server::chunk_packet_source{.world = port.get()},
                server::chunk_streamer::backlog_limits{}, frozen_time());
            auto *streamer{service.streamer()};
            expect(streamer != nullptr);
            if (streamer == nullptr) {
                return;
            }
            auto log{std::make_shared<encode_log>()};
            // Encode through the port, like the packet encoder does: a column
            // that left the world is loaded from the store here.
            streamer->set_encoder(
                [&port, log](const server::chunk_packet_source &,
                             sim::chunk_pos pos)
                    -> refrain::result<std::vector<std::byte>> {
                    ++log->calls;
                    auto loaded{port->chunk_load(pos)};
                    if (!loaded) {
                        return std::unexpected{std::move(loaded.error())};
                    }
                    const coordinate value{pos.x, pos.z};
                    std::vector<std::byte> body(sizeof(value));
                    std::memcpy(body.data(), &value, sizeof(value));
                    return body;
                });
            std::vector<coordinate> requested{};
            streamer->set_chunk_requester(
                [&requested](std::int32_t x, std::int32_t z) {
                    requested.push_back({x, z});
                    return false;
                });
            session::play_session players{};
            session::chunk_tracker views;
            const auto tick_start{refrain::core::now_ns()};
            const auto tick_once{
                [&] { service.tick(*port, players, views, tick_start); }};
            const auto streamed_after_walk{
                [](std::int32_t center_x) -> std::size_t {
                    // A step of one column adds the three columns of the new
                    // edge; the rest of the square was already streamed.
                    return static_cast<std::size_t>(9 + 3 * (center_x + 8));
                }};

            // Walk one viewport at a time across a corridor much longer than
            // the resident bound.
            for (std::int32_t center_x{-8}; center_x <= 8; ++center_x) {
                static_cast<void>(views.update(9, center_x, 0, 1));
                const auto expected{streamed_after_walk(center_x)};
                for (int guard{0};
                     guard < 8 && streamed(gateway, 9).size() < expected;
                     ++guard) {
                    tick_once();
                }
                expect(streamed(gateway, 9).size() == expected);
                // The resident set follows the viewport: never more than the
                // nine columns one viewport holds.
                expect(runtime.loaded_chunks() <= 9U);
                expect(service.residency().resident_chunks <= 9U);
                expect(port->resident_chunks().size() ==
                       runtime.loaded_chunks());
                expect(port->ticket_count(sim::chunk_pos{center_x, 0}) == 1U);
                if (center_x >= -6) {
                    expect(port->ticket_count(
                               sim::chunk_pos{center_x - 2, 0}) == 0U);
                }
                // Everything came from the store: no column was handed to the
                // generator on the way out.
                expect(requested.empty());
            }
            expect(service.residency().peak_resident_chunks <= 9U);
            expect(service.residency().unloaded_chunks > 0U);

            // Walk back. The origin columns were unloaded long ago, so they
            // come back through a disk load and still never reach the
            // generator.
            auto expected{streamed(gateway, 9).size()};
            for (std::int32_t center_x{7}; center_x >= -8; --center_x) {
                static_cast<void>(views.update(9, center_x, 0, 1));
                expected += 3;
                for (int guard{0};
                     guard < 8 && streamed(gateway, 9).size() < expected;
                     ++guard) {
                    tick_once();
                }
                expect(streamed(gateway, 9).size() == expected);
                expect(runtime.loaded_chunks() <= 9U);
                expect(requested.empty());
            }
            expect(streamed(gateway, 9).size() == 105U);
            // Every body was encoded exactly once: the return trip needed no
            // re-encode of a body the cache still held, and no body came from
            // the generator, so the encodes read the evicted columns back from
            // the store.
            expect(log->calls == 105U);
            expect(streamer->cache_misses() == 105U);
            expect(requested.empty());
        };

    "server/chunk detach releases viewport tickets and allows unload"_test =
        [] {
            test_support::scratch_directory scratch;
            const auto path{(scratch.path() / "world").string()};
            expect(static_cast<bool>(world::create_world(path, 7, "probe")));
            auto opened{sim::world::open(path)};
            expect(static_cast<bool>(opened));
            if (!opened) {
                return;
            }
            auto &runtime{*opened};
            auto inserted{
                runtime.insert_chunk(sim::chunk_pos{0, 0}, make_column())};
            expect(static_cast<bool>(inserted))
                << (inserted ? std::string{} : inserted.error().message);
            const auto port{server::make_borrowed_world_port(runtime)};
            recording_gateway gateway;
            gateway.active = {1};
            server::chunk_service service;
            service.attach(
                gateway, server::chunk_packet_source{.world = port.get()},
                server::chunk_streamer::backlog_limits{}, frozen_time());
            auto *streamer{service.streamer()};
            expect(streamer != nullptr);
            if (streamer == nullptr) {
                return;
            }
            streamer->set_encoder(
                [](const server::chunk_packet_source &, sim::chunk_pos pos)
                    -> refrain::result<std::vector<std::byte>> {
                    const coordinate value{pos.x, pos.z};
                    std::vector<std::byte> body(sizeof(value));
                    std::memcpy(body.data(), &value, sizeof(value));
                    return body;
                });
            streamer->set_chunk_requester(
                [](std::int32_t, std::int32_t) { return false; });
            session::play_session players{};
            session::chunk_tracker views;
            static_cast<void>(views.update(1, 0, 0, 0));
            const auto tick_start{refrain::core::now_ns()};
            service.tick(*port, players, views, tick_start);
            expect(port->ticket_count(sim::chunk_pos{0, 0}) == 1U);
            expect(runtime.loaded_chunks() == 1U);

            service.detach(*port);
            expect(port->ticket_count(sim::chunk_pos{0, 0}) == 0U);
            expect(service.streamer() == nullptr);

            // Reattaching with no players leaves the pin set empty; the same
            // tick's residency sweep must unload the column the old viewport
            // ticket kept resident.
            recording_gateway idle_gateway;
            service.attach(
                idle_gateway, server::chunk_packet_source{.world = port.get()},
                server::chunk_streamer::backlog_limits{}, frozen_time());
            session::play_session no_players{};
            session::chunk_tracker no_views;
            service.tick(*port, no_players, no_views, tick_start);
            expect(port->ticket_count(sim::chunk_pos{0, 0}) == 0U);
            expect(runtime.loaded_chunks() == 0U);
        };

    "server/chunk stream retries a failed column a bounded number of times"_test =
        [] {
            recording_gateway gateway;
            gateway.active = {5};
            auto log{std::make_shared<encode_log>()};
            bool serve{false};
            auto streamer{
                make_streamer(gateway, server::chunk_packet_source{})};
            streamer.set_encoder(
                [log, &serve](const server::chunk_packet_source &,
                              sim::chunk_pos pos)
                    -> refrain::result<std::vector<std::byte>> {
                    ++log->calls;
                    if (!serve) {
                        return std::unexpected{
                            refrain::make_error(refrain::error_code::not_found,
                                                "column is not resident")};
                    }
                    const coordinate value{pos.x, pos.z};
                    std::vector<std::byte> body(sizeof(value));
                    std::memcpy(body.data(), &value, sizeof(value));
                    return body;
                });
            std::vector<coordinate> requested{};
            streamer.set_chunk_requester(
                [&requested](std::int32_t x, std::int32_t z) {
                    requested.push_back({x, z});
                    return true;
                });
            session::chunk_tracker views;
            static_cast<void>(views.update(5, 0, 0, 0));
            streamer.tick(views);
            expect(requested.size() == 1U);

            // Each reported failure clears the in-flight marker and makes the
            // streamer ask again, up to the attempt bound.
            for (std::uint32_t attempt{1};
                 attempt < server::chunk_streamer::max_chunk_attempts;
                 ++attempt) {
                streamer.chunk_failed(0, 0);
                streamer.tick(views);
                expect(requested.size() == attempt + 1);
            }
            streamer.chunk_failed(0, 0);
            for (int tick{0}; tick < 5; ++tick) {
                streamer.tick(views);
            }
            // The bound stops the retry loop: a permanently failing column is
            // not requested once per tick.
            expect(requested.size() ==
                   server::chunk_streamer::max_chunk_attempts);

            // The column arriving later is still streamed, so the client is
            // not left with a hole because of the earlier failures.
            serve = true;
            streamer.chunk_ready(0, 0);
            streamer.tick(views);
            expect(streamed(gateway, 5) == std::vector<coordinate>{{0, 0}});
        };

    "server/chunk service reports a failed generation and stops waiting"_test =
        [] {
            test_support::scratch_directory scratch;
            const auto path{(scratch.path() / "world").string()};
            expect(static_cast<bool>(world::create_world(path, 7, "probe")));
            auto opened{sim::world::open(path)};
            expect(static_cast<bool>(opened));
            if (!opened) {
                return;
            }
            const auto port{server::make_borrowed_world_port(*opened)};
            recording_gateway gateway;
            gateway.active = {11};
            server::chunk_service service;
            server::chunk_generation::config settings{};
            // A data root that does not exist: the workers cannot create a
            // generator, which is the failure mode that used to leave every
            // requested column in flight for the session.
            settings.data_root = "/refrain/no-such-datapack";
            settings.worker_count = 1;
            settings.tile_size = 1;
            settings.max_pending = 64;
            expect(service.start_generation(settings).has_value());
            service.attach(gateway,
                           server::chunk_packet_source{.world = port.get()});
            auto *streamer{service.streamer()};
            auto *generation{service.generation()};
            expect(streamer != nullptr);
            expect(generation != nullptr);
            if (streamer == nullptr || generation == nullptr) {
                return;
            }
            streamer->set_encoder(
                [](const server::chunk_packet_source &,
                   sim::chunk_pos) -> refrain::result<std::vector<std::byte>> {
                    return std::unexpected{
                        refrain::make_error(refrain::error_code::not_found,
                                            "column is not resident")};
                });
            std::uint64_t requests{0};
            streamer->set_chunk_requester(
                [generation, &requests](std::int32_t x, std::int32_t z) {
                    ++requests;
                    return generation->request({x, z});
                });
            session::play_session players{};
            session::chunk_tracker views;
            static_cast<void>(views.update(11, 0, 0, 0));
            const auto tick_start{refrain::core::now_ns()};
            const auto run_ticks{[&](int count) {
                for (int tick{0}; tick < count; ++tick) {
                    service.tick(*port, players, views, tick_start);
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                }
            }};
            for (int tick{0};
                 tick < 400 &&
                 requests < server::chunk_streamer::max_chunk_attempts;
                 ++tick) {
                run_ticks(1);
            }
            expect(requests == server::chunk_streamer::max_chunk_attempts);
            // The failure is reported and bounded: the streamer stops asking
            // after the allowance instead of looping for the session.
            const auto settled{requests};
            run_ticks(20);
            expect(requests == settled);
        };

    "server/chunk service does not load a column for an update no client holds"_test =
        [] {
            test_support::scratch_directory scratch;
            const auto path{(scratch.path() / "world").string()};
            expect(static_cast<bool>(world::create_world(path, 7, "probe")));
            auto opened{sim::world::open(path)};
            expect(static_cast<bool>(opened));
            if (!opened) {
                return;
            }
            expect(static_cast<bool>(
                opened->insert_chunk(sim::chunk_pos{0, 0}, make_column())));
            const auto torch{opened->registry().intern("minecraft:torch")};
            expect(static_cast<bool>(opened->set_block(
                sim::block_pos{0, static_cast<std::int16_t>(0), 0}, torch)));
            // Keep only the light changes: block edits are drained here so the
            // update under test is the one the unloaded column left behind.
            static_cast<void>(opened->take_block_edits());
            expect(
                static_cast<bool>(opened->unload_chunk(sim::chunk_pos{0, 0})));
            expect(opened->loaded_chunks() == 0U);

            const auto port{server::make_borrowed_world_port(*opened)};
            recording_gateway gateway;
            // No active connection holds the column, so no packet is sent and
            // the column must not be reloaded just to encode one.
            server::chunk_service service;
            service.attach(gateway,
                           server::chunk_packet_source{.world = port.get()});
            service.broadcast_updates(*port);
            expect(opened->loaded_chunks() == 0U);
        };

    "server/chunk store reload returns the same content"_test = [] {
        test_support::scratch_directory scratch;
        const auto path{(scratch.path() / "world").string()};
        expect(static_cast<bool>(world::create_world(path, 7, "probe")));

        refrain::data::digest32 saved{};
        {
            auto opened{sim::world::open(path)};
            expect(static_cast<bool>(opened));
            if (!opened) {
                return;
            }
            auto inserted{
                opened->insert_chunk(sim::chunk_pos{0, 0}, make_column())};
            expect(static_cast<bool>(inserted));
            const auto dirt{opened->registry().intern("minecraft:dirt")};
            expect(static_cast<bool>(opened->set_block(
                sim::block_pos{0, static_cast<std::int16_t>(0), 0}, dirt)));
            expect(static_cast<bool>(opened->set_block(
                sim::block_pos{3, static_cast<std::int16_t>(5), 4}, dirt)));
            saved = opened->state_hash();
            expect(static_cast<bool>(opened->flush()));
        }

        auto reopened{sim::world::open(path)};
        expect(static_cast<bool>(reopened));
        if (!reopened) {
            return;
        }
        auto loaded{reopened->ensure_chunk(sim::chunk_pos{0, 0})};
        expect(static_cast<bool>(loaded))
            << (loaded ? std::string{} : loaded.error().message);
        expect(loaded && *loaded != nullptr);
        expect(reopened->state_hash() == saved);
        const auto dirt{reopened->registry().find("minecraft:dirt")};
        const auto stone{reopened->registry().find("minecraft:stone")};
        expect(dirt.has_value());
        expect(stone.has_value());
        if (dirt && stone) {
            expect(reopened->block_at(sim::block_pos{
                       0, static_cast<std::int16_t>(0), 0}) == *dirt);
            expect(reopened->block_at(sim::block_pos{
                       3, static_cast<std::int16_t>(5), 4}) == *dirt);
            expect(reopened->block_at(sim::block_pos{
                       5, static_cast<std::int16_t>(5), 5}) == *stone);
        }

        auto absent{reopened->ensure_chunk(sim::chunk_pos{3, 3})};
        expect(!absent);
        if (!absent) {
            expect(absent.error().code == refrain::error_code::not_found);
        }
    };

    "server/chunk service reads resident memory through the platform layer"_test =
        [] {
            const auto reading{server::chunk_service::process_resident_bytes()};
            const auto platform_reading{
                refrain::platform::process_resident_bytes()};
            // The resident set changes between live probes, so compare within
            // a bounded drift instead of requiring two equal readings.
            if (platform_reading == 0U) {
                expect(reading == 0U);
            } else {
                expect(reading > 0U);
                const auto difference{reading > platform_reading
                                          ? reading - platform_reading
                                          : platform_reading - reading};
                const auto tolerance{std::max<std::uint64_t>(
                    64U * 1024U * 1024U, platform_reading / 4U)};
                expect(difference <= tolerance);
            }
        };

    "server/chunk stream starves a client over its backlog limit"_test = [] {
        recording_gateway gateway;
        gateway.active = {1, 2};
        // Connection 1 is over the per-connection limit and connection 2 is
        // not, so one viewport must pause while the other drains.
        gateway.backlogs[1] = 8U;
        server::chunk_streamer streamer{gateway, server::chunk_packet_source{},
                                        server::chunk_streamer::backlog_limits{
                                            .max_connection_bytes = 4U,
                                            .max_total_bytes = 1'000U,
                                        },
                                        frozen_time()};
        streamer.set_encoder(
            [](const server::chunk_packet_source &,
               sim::chunk_pos pos) -> refrain::result<std::vector<std::byte>> {
                const coordinate value{pos.x, pos.z};
                std::vector<std::byte> body(sizeof(value));
                std::memcpy(body.data(), &value, sizeof(value));
                return body;
            });
        session::chunk_tracker views;
        static_cast<void>(views.update(1, 0, 0, 1));
        static_cast<void>(views.update(2, 0, 0, 1));
        const auto expected{viewport_order(1)};
        for (std::size_t guard{0};
             streamed(gateway, 2).size() < expected.size() && guard < 8;
             ++guard) {
            streamer.tick(views);
        }
        expect(streamed(gateway, 2) == expected);
        // The starved connection keeps its pending viewport instead of
        // dropping it, and receives nothing while it stays behind.
        expect(streamed(gateway, 1).empty());
        // Draining the queue lets it catch up with the same columns, not a
        // regenerated set.
        gateway.backlogs[1] = 0;
        for (std::size_t guard{0};
             streamed(gateway, 1).size() < expected.size() && guard < 8;
             ++guard) {
            streamer.tick(views);
        }
        expect(streamed(gateway, 1) == expected);
    };

    "server/chunk stream limits clamp to one byte"_test = [] {
        const auto limits{
            server::chunk_streamer::backlog_limits::from_config(0, -1)};
        expect(limits.max_connection_bytes == 1U);
        expect(limits.max_total_bytes == 1U);
        const auto clamped{server::chunk_streamer::backlog_limits{
            .max_connection_bytes = 0U, .max_total_bytes = 0U}
                               .clamped()};
        expect(clamped.max_connection_bytes == 1U);
        expect(clamped.max_total_bytes == 1U);
    };

    "server/chunk service defers the next column when the drain budget "
    "expires"_test = [] {
        test_support::scratch_directory scratch;
        const auto path{(scratch.path() / "world").string()};
        expect(static_cast<bool>(world::create_world(path, 7, "probe")));
        auto opened{sim::world::open(path)};
        expect(static_cast<bool>(opened));
        if (!opened) {
            return;
        }
        auto &runtime{*opened};
        // The streamer queues the centre column first, then the ring around
        // it. Only these two are resident, so the budget expires before the
        // second one is reached.
        for (const sim::chunk_pos position :
             {sim::chunk_pos{0, 0}, sim::chunk_pos{-1, -1}}) {
            auto inserted{runtime.insert_chunk(position, make_column())};
            expect(static_cast<bool>(inserted));
        }
        const auto port{server::make_borrowed_world_port(runtime)};
        recording_gateway gateway;
        gateway.active = {15};
        // The columns the encoder actually produced, in encode order. A
        // lookup that fails for a missing column is not a produced body.
        std::vector<coordinate> encoded{};
        // A tick that stalls after computing its deadline sees the clock at
        // zero for the deadline, zero for the first packet and past the budget
        // for everything after it. The first column leaves, the second one
        // must stay queued instead of being sent late or dropped.
        auto reads{std::make_shared<std::size_t>(0)};
        const auto budget_passed{static_cast<std::int64_t>(
            server::chunk_streamer::tick_budget_ns + 1U)};
        auto clock{[reads, budget_passed]() -> std::int64_t {
            return (*reads)++ < 2U ? 0 : budget_passed;
        }};
        server::chunk_service service;
        service.attach(gateway,
                       server::chunk_packet_source{.world = port.get()},
                       server::chunk_streamer::backlog_limits{}, clock);
        auto *streamer{service.streamer()};
        expect(streamer != nullptr);
        if (streamer == nullptr) {
            return;
        }
        streamer->set_encoder(
            [&runtime, &encoded](
                const server::chunk_packet_source &,
                sim::chunk_pos pos) -> refrain::result<std::vector<std::byte>> {
                if (runtime.find_chunk(pos) == nullptr) {
                    return std::unexpected{
                        refrain::make_error(refrain::error_code::not_found,
                                            "column is not resident")};
                }
                encoded.push_back({pos.x, pos.z});
                const coordinate value{pos.x, pos.z};
                std::vector<std::byte> body(sizeof(value));
                std::memcpy(body.data(), &value, sizeof(value));
                return body;
            });
        session::play_session players{};
        session::chunk_tracker views;
        static_cast<void>(views.update(15, 0, 0, 1));
        const auto tick_start{refrain::core::now_ns()};
        service.tick(*port, players, views, tick_start);

        // The budget expired after the first packet: that column was encoded
        // and sent, the second one was not even encoded.
        expect(encoded == std::vector<coordinate>{{0, 0}})
            << "the expired drain encoded past its budget";
        expect(streamed(gateway, 15) == std::vector<coordinate>{{0, 0}});

        // The next tick has the whole budget again, so the deferred column is
        // encoded and sent once, and the column that already went is not sent
        // twice.
        service.tick(*port, players, views, tick_start);
        expect(encoded == (std::vector<coordinate>{{0, 0}, {-1, -1}}));
        expect(streamed(gateway, 15) ==
               (std::vector<coordinate>{{0, 0}, {-1, -1}}));
    };

    "server/chunk service defers a column when the drain budget expires before "
    "its first packet"_test = [] {
        test_support::scratch_directory scratch;
        const auto path{(scratch.path() / "world").string()};
        expect(static_cast<bool>(world::create_world(path, 7, "probe")));
        auto opened{sim::world::open(path)};
        expect(static_cast<bool>(opened));
        if (!opened) {
            return;
        }
        auto &runtime{*opened};
        expect(static_cast<bool>(
            runtime.insert_chunk(sim::chunk_pos{0, 0}, make_column())));
        const auto port{server::make_borrowed_world_port(runtime)};
        recording_gateway gateway;
        gateway.active = {16};
        // The clock reports zero for the deadline and a value past the budget
        // for the check, which is what a tick that stalls after computing its
        // deadline looks like to the streamer. The queued column must stay
        // pending for the next tick, not be dropped.
        auto reads{std::make_shared<std::size_t>(0)};
        const auto budget_passed{static_cast<std::int64_t>(
            server::chunk_streamer::tick_budget_ns + 1U)};
        auto clock{[reads, budget_passed]() -> std::int64_t {
            return (*reads)++ == 0U ? 0 : budget_passed;
        }};
        server::chunk_service service;
        service.attach(gateway,
                       server::chunk_packet_source{.world = port.get()},
                       server::chunk_streamer::backlog_limits{}, clock);
        auto *streamer{service.streamer()};
        expect(streamer != nullptr);
        if (streamer == nullptr) {
            return;
        }
        std::vector<coordinate> encoded{};
        streamer->set_encoder(
            [&runtime, &encoded](
                const server::chunk_packet_source &,
                sim::chunk_pos pos) -> refrain::result<std::vector<std::byte>> {
                if (runtime.find_chunk(pos) == nullptr) {
                    return std::unexpected{
                        refrain::make_error(refrain::error_code::not_found,
                                            "column is not resident")};
                }
                encoded.push_back({pos.x, pos.z});
                const coordinate value{pos.x, pos.z};
                std::vector<std::byte> body(sizeof(value));
                std::memcpy(body.data(), &value, sizeof(value));
                return body;
            });
        session::play_session players{};
        session::chunk_tracker views;
        static_cast<void>(views.update(16, 0, 0, 0));
        const auto tick_start{refrain::core::now_ns()};
        service.tick(*port, players, views, tick_start);

        expect(encoded.empty())
            << "the expired drain encoded the column before its first packet";
        expect(streamed(gateway, 16).empty());

        // The next tick has the whole budget again and sends the column, so
        // the expiry deferred the send instead of losing the column.
        service.tick(*port, players, views, tick_start);
        expect(encoded == std::vector<coordinate>{{0, 0}});
        expect(streamed(gateway, 16) == std::vector<coordinate>{{0, 0}});
    };
};

suite<"server/chunk-service-progressive"> chunk_service_progressive_tests = [] {
    "server/chunk service adopts a finished tile within the tick budget"_test =
        [] {
            test_support::scratch_directory scratch;
            const auto path{(scratch.path() / "world").string()};
            expect(static_cast<bool>(world::create_world(path, 7, "probe")));
            auto opened{sim::world::open(path)};
            expect(static_cast<bool>(opened));
            if (!opened) {
                return;
            }
            auto &runtime{*opened};
            const auto port{server::make_borrowed_world_port(runtime)};
            recording_gateway gateway;
            gateway.active = {1};
            server::chunk_service service;
            service.attach(
                gateway, server::chunk_packet_source{.world = port.get()},
                server::chunk_streamer::backlog_limits{}, frozen_time());
            auto *streamer{service.streamer()};
            expect(streamer != nullptr);
            if (streamer == nullptr) {
                return;
            }
            auto log{std::make_shared<encode_log>()};
            streamer->set_encoder(make_encoder(runtime, log));

            // One generation tile answering in the same tick: 64 columns.
            auto columns{
                std::vector<std::pair<sim::chunk_pos, sim::storage_chunk>>{}};
            for (std::int32_t x{0}; x < 8; ++x) {
                for (std::int32_t z{0}; z < 8; ++z) {
                    columns.emplace_back(sim::chunk_pos{x, z}, make_column());
                }
            }
            service.queue_generated(std::move(columns));
            session::play_session players{};
            session::chunk_tracker views;
            // The viewport covers the whole synthetic tile, so every adopted
            // column is pinned and the load count measures adoption only.
            static_cast<void>(views.update(1, 0, 0, 8));
            const auto tick_start{refrain::core::now_ns()};
            service.tick(*port, players, views, tick_start);
            // A whole tile never lands in one tick: the first tick adopts the
            // budget and leaves the rest queued.
            expect(port->loaded_chunks() ==
                   server::chunk_service::max_adopted_columns_per_tick);
            expect(streamed(gateway, 1).size() <=
                   server::chunk_service::max_adopted_columns_per_tick);
            // ...but the first chunks of the tile already reach the client in
            // that tick, which is the join latency the budget must keep.
            expect(!streamed(gateway, 1).empty());

            std::size_t previous{port->loaded_chunks()};
            std::size_t adoption_ticks{0};
            for (int tick{0}; tick < 32 && previous < 64U; ++tick) {
                service.tick(*port, players, views, tick_start);
                ++adoption_ticks;
                const auto loaded{port->loaded_chunks()};
                expect(loaded - previous <=
                       server::chunk_service::max_adopted_columns_per_tick);
                previous = loaded;
            }
            expect(port->loaded_chunks() == 64U);
            // The whole tile is adopted in ceil(64 / budget) ticks: the
            // progress is bounded per tick and still completes promptly.
            const auto expected_ticks{
                (64U + server::chunk_service::max_adopted_columns_per_tick -
                 1U) /
                server::chunk_service::max_adopted_columns_per_tick};
            expect(adoption_ticks <= expected_ticks)
                << "the tile needed " << adoption_ticks
                << " ticks, expected at most " << expected_ticks;
        };

    boost::ut::tag("slow") /
        "server/chunk service keeps a look-ahead column resident until the viewport reaches it"_test =
        [] {
            test_support::scratch_directory scratch;
            const auto path{(scratch.path() / "world").string()};
            expect(static_cast<bool>(world::create_world(path, 7, "probe")));
            auto opened{sim::world::open(path)};
            expect(static_cast<bool>(opened));
            if (!opened) {
                return;
            }
            auto &runtime{*opened};
            const auto port{server::make_borrowed_world_port(runtime)};
            recording_gateway gateway;
            gateway.active = {1};
            server::chunk_service service;
            service.attach(gateway,
                           server::chunk_packet_source{.world = port.get()});
            auto *streamer{service.streamer()};
            expect(streamer != nullptr);
            if (streamer == nullptr) {
                return;
            }
            auto log{std::make_shared<encode_log>()};
            streamer->set_encoder(make_encoder(runtime, log));

            session::play_session players{};
            session::chunk_tracker views;
            const auto tick_start{refrain::core::now_ns()};
            const auto tick_once{
                [&] { service.tick(*port, players, views, tick_start); }};
            const auto move{[&views](std::int32_t center_x) {
                std::this_thread::sleep_for(std::chrono::milliseconds{120});
                static_cast<void>(views.update(1, center_x, 0, 1));
            }};
            static_cast<void>(views.update(1, 0, 0, 1));
            tick_once();
            move(1);
            tick_once();
            move(2);
            tick_once();

            // The look-ahead centre is (4, 0) and its band is pinned while it
            // waits for the player.
            const auto prefetch{streamer->prefetch_columns()};
            expect(prefetch.size() == 6U);
            const auto prefetched{std::find_if(prefetch.begin(), prefetch.end(),
                                               [](const sim::chunk_pos &pos) {
                                                   return pos.x == 4 &&
                                                          pos.z == 0;
                                               })};
            expect(prefetched != prefetch.end());
            if (prefetched == prefetch.end()) {
                return;
            }
            expect(port->ticket_count(*prefetched) == 1U);

            // The generator answers and the column is inserted outside the
            // accepted viewport. The residency pass must not drop work the
            // prediction is waiting on.
            auto inserted{
                runtime.insert_chunk(sim::chunk_pos{4, 0}, make_column())};
            expect(static_cast<bool>(inserted));
            streamer->chunk_ready(4, 0);
            tick_once();
            expect(runtime.find_chunk(sim::chunk_pos{4, 0}) != nullptr);
            tick_once();
            expect(runtime.find_chunk(sim::chunk_pos{4, 0}) != nullptr);

            // A reversed estimate clears the band, so the column loses its
            // ticket and the next sweep unloads it instead of pinning it for
            // the rest of the session.
            move(1);
            tick_once();
            expect(streamer->prefetch_columns().empty());
            expect(port->ticket_count(sim::chunk_pos{4, 0}) == 0U);
            expect(runtime.find_chunk(sim::chunk_pos{4, 0}) == nullptr);
        };

    "server/chunk service reports an insert failure and retries the column"_test =
        [] {
            test_support::scratch_directory scratch;
            const auto path{(scratch.path() / "world").string()};
            expect(static_cast<bool>(world::create_world(path, 7, "probe")));
            auto opened{sim::world::open(path)};
            expect(static_cast<bool>(opened));
            if (!opened) {
                return;
            }
            auto &runtime{*opened};
            const auto port{server::make_borrowed_world_port(runtime)};
            recording_gateway gateway;
            gateway.active = {13};
            server::chunk_service service;
            service.attach(
                gateway, server::chunk_packet_source{.world = port.get()},
                server::chunk_streamer::backlog_limits{}, frozen_time());
            auto *streamer{service.streamer()};
            expect(streamer != nullptr);
            if (streamer == nullptr) {
                return;
            }
            auto log{std::make_shared<encode_log>()};
            streamer->set_encoder(make_encoder(runtime, log));
            std::vector<coordinate> requested{};
            streamer->set_chunk_requester(
                [&requested](std::int32_t x, std::int32_t z) {
                    requested.push_back({x, z});
                    return true;
                });
            session::play_session players{};
            session::chunk_tracker views;
            const auto tick_start{refrain::core::now_ns()};
            const auto tick_once{
                [&] { service.tick(*port, players, views, tick_start); }};

            static_cast<void>(views.update(13, 0, 0, 0));
            tick_once();
            expect(requested.size() == 1U);

            // A column whose record the world rejects is a failed answer. The
            // streamer has to learn about it, or the column stays in flight for
            // the whole session and the client keeps a hole.
            const auto queue_bad_column = [&service] {
                auto column{make_column()};
                column.format_version =
                    static_cast<std::uint16_t>(world::chunk_format_version + 1);
                service.queue_generated(
                    {{sim::chunk_pos{0, 0}, std::move(column)}});
            };
            queue_bad_column();
            tick_once();
            expect(requested.size() == 2U)
                << "the failed insert did not re-request the column";

            // The retry stays bounded like a generator failure.
            for (std::uint32_t attempt{1};
                 attempt < server::chunk_streamer::max_chunk_attempts - 1;
                 ++attempt) {
                queue_bad_column();
                tick_once();
            }
            queue_bad_column();
            for (int tick{0}; tick < 4; ++tick) {
                tick_once();
            }
            expect(requested.size() ==
                   server::chunk_streamer::max_chunk_attempts);

            // A column the world does accept still reaches the client after
            // the earlier failures, so the hole is repaired.
            service.queue_generated({{sim::chunk_pos{0, 0}, make_column()}});
            for (int tick{0}; tick < 4 && streamed(gateway, 13).empty();
                 ++tick) {
                tick_once();
            }
            expect(streamed(gateway, 13) == std::vector<coordinate>{{0, 0}});
        };
};

} // namespace
