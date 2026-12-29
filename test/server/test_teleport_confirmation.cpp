// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// End-to-end coverage for the teleport confirmation: a client acknowledges the
// position the server sent. Only the acknowledgement that echoes the issued id
// completes the handshake. The default vanilla policy snaps to the server pose
// and validates the reported pose as movement, adopting a legal delta and
// sending a corrective teleport for an unreachable one; the hardened policy
// keeps the server position and adopts only the reported view angle. NaN
// positions are refused at the boundary, while infinite and out-of-range
// coordinates pass the vanilla boundary check and are corrected by movement
// validation (hardened rejects non-finite values at the boundary).

#include <refrain/builtin/image.hpp>
#include <refrain/core/config.hpp>
#include <refrain/mod/discovery.hpp>
#include <refrain/mod/gamepack.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/net/protocol_codec.hpp>
#include <refrain/net/server.hpp>
#include <refrain/net/transport.hpp>
#include <refrain/net/wire.hpp>
#include <refrain/protocol/current.hpp>
#include <refrain/server/server_runtime.hpp>
#include <refrain/server/world_port.hpp>
#include <refrain/sim/player.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/create.hpp>
#include <refrain/world/store.hpp>

#include <boost/ut.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;
using boost::ut::operators::operator/;

namespace config = refrain::core::config;
namespace net = refrain::net;
namespace config_sb = refrain::protocol::current::configuration::serverbound;
namespace handshake_sb = refrain::protocol::current::handshake::serverbound;
namespace login_sb = refrain::protocol::current::login::serverbound;
namespace play_cb = refrain::protocol::current::play::clientbound;
namespace play_sb = refrain::protocol::current::play::serverbound;
namespace server = refrain::server;
namespace sim = refrain::sim;
namespace storage = refrain::storage;
namespace world_ns = refrain::world;

/// Scratch directory removed when the test leaves, including on a failed
/// expectation.
struct scratch_directory {
    std::filesystem::path path{};

    scratch_directory() {
        const auto stamp{
            std::chrono::steady_clock::now().time_since_epoch().count()};
        path = std::filesystem::temp_directory_path() /
               ("refrain-teleport-confirm-" + std::to_string(stamp));
        std::error_code error{};
        std::filesystem::create_directories(path, error);
    }

    scratch_directory(const scratch_directory &) = delete;
    auto operator=(const scratch_directory &) -> scratch_directory & = delete;

    ~scratch_directory() {
        std::error_code error{};
        std::filesystem::remove_all(path, error);
    }
};

/// Stone from y=0 to y=15 in the single spawn column. The spawn position is
/// y=64, so a joining player starts in the air above the modeled floor.
[[nodiscard]] auto flat_chunk() -> storage::chunk {
    storage::chunk chunk{};
    chunk.format_version = world_ns::chunk_format_version;
    chunk.status = storage::chunk_status::full;
    chunk.y_pos = 0;
    storage::section_record section{};
    section.y = 0;
    section.kind = storage::section_kind::single_value;
    section.bits_per_entry = 0;
    section.block_count = static_cast<std::uint16_t>(world_ns::section_volume);
    section.biome_kind = storage::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    section.palette.push_back(storage::palette_entry{
        .key = "minecraft:stone",
        .count = static_cast<std::uint16_t>(world_ns::section_volume),
        .state = 0,
    });
    chunk.sections.push_back(std::move(section));
    return chunk;
}

/// Create the level record and one committed column so the runtime boots
/// without generating terrain.
[[nodiscard]] auto create_flat_world(const std::filesystem::path &root)
    -> bool {
    if (!world_ns::create_world(root.string(), 0, "world")) {
        return false;
    }
    auto store{world_ns::world_store::open(root.string())};
    if (!store) {
        return false;
    }
    auto gameplay{store->read_gameplay()};
    if (!gameplay) {
        return false;
    }
    gameplay->game_mode = 0;
    return static_cast<bool>(store->write_gameplay(*gameplay)) &&
           static_cast<bool>(store->write_chunk({0, 0}, flat_chunk())) &&
           static_cast<bool>(store->commit());
}

/// Handles that select the first-party world, simulation and storage
/// implementations. The runtime never routes a call through the vtables on
/// that path, so a dummy pointer carries the selection.
struct direct_handles {
    int dummy{0};
    server::server_service_handles handles{
        .world =
            reinterpret_cast<const refrain_services_world_vtable *>(&dummy),
        .world_self = &dummy,
        .sim = reinterpret_cast<const refrain_services_sim_vtable *>(&dummy),
        .sim_self = &dummy,
        .storage =
            reinterpret_cast<const refrain_services_storage_vtable *>(&dummy),
        .storage_self = &dummy,
        .world_provider = "refrain.world.vanilla",
        .sim_provider = "refrain.sim.vanilla",
        .storage_provider = "refrain.storage.rwf",
    };
};

[[nodiscard]] auto contract_handles(const refrain::mod::host &host)
    -> std::optional<server::server_service_handles> {
    const auto world{host.services().active_provider("refrain:world")};
    const auto sim_provider{host.services().active_provider("refrain:sim")};
    const auto storage{host.services().active_provider("refrain:storage")};
    if (!world || !sim_provider || !storage || world->instance == nullptr ||
        sim_provider->instance == nullptr || storage->instance == nullptr) {
        return std::nullopt;
    }
    const auto *world_api{
        static_cast<const refrain::mod::provider_api *>(world->instance)};
    const auto *sim_api{static_cast<const refrain::mod::provider_api *>(
        sim_provider->instance)};
    const auto *storage_api{
        static_cast<const refrain::mod::provider_api *>(storage->instance)};
    if (world_api == nullptr || sim_api == nullptr || storage_api == nullptr) {
        return std::nullopt;
    }
    return server::server_service_handles{
        .world = static_cast<const refrain_services_world_vtable *>(
            world_api->vtable),
        .world_self = world_api->self,
        .sim =
            static_cast<const refrain_services_sim_vtable *>(sim_api->vtable),
        .sim_self = sim_api->self,
        .storage = static_cast<const refrain_services_storage_vtable *>(
            storage_api->vtable),
        .storage_self = storage_api->self,
        .world_provider = "test.contract.world",
        .sim_provider = "test.contract.sim",
        .storage_provider = "test.contract.storage",
    };
}

/// Test double for the protocol provider: the test queues the packets a client
/// would send and records the packets the server sends, without framing or
/// sockets.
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
        ++released_[connection];
        live_.erase(connection);
        queues_.erase(connection);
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

    [[nodiscard]] auto has_sent(std::uint64_t connection,
                                std::uint32_t packet_id) -> bool {
        const std::lock_guard lock{mutex_};
        const auto found{sent_.find(connection)};
        if (found == sent_.end()) {
            return false;
        }
        for (const auto &entry : found->second) {
            if (entry.first == packet_id) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] auto count_sent(std::uint64_t connection,
                                  std::uint32_t packet_id) -> std::size_t {
        const std::lock_guard lock{mutex_};
        const auto found{sent_.find(connection)};
        if (found == sent_.end()) {
            return 0U;
        }
        std::size_t count{0U};
        for (const auto &entry : found->second) {
            if (entry.first == packet_id) {
                ++count;
            }
        }
        return count;
    }

    /// Teleport id of the last position packet the connection received.
    [[nodiscard]] auto issued_teleport_id(std::uint64_t connection)
        -> std::optional<std::uint32_t> {
        const std::lock_guard lock{mutex_};
        const auto found{sent_.find(connection)};
        if (found == sent_.end()) {
            return std::nullopt;
        }
        std::optional<std::uint32_t> issued{};
        for (const auto &[packet_id, payload] : found->second) {
            if (packet_id != play_cb::player_position::packet_id) {
                continue;
            }
            net::reader in{payload};
            play_cb::player_position position{};
            if (play_cb::decode_player_position(in, position)) {
                issued = position.id;
            }
        }
        return issued;
    }

  private:
    std::mutex mutex_{};
    std::unordered_map<std::uint64_t, int> released_{};
    std::unordered_map<std::uint64_t, std::deque<packet>> queues_{};
    std::unordered_map<std::uint64_t, std::vector<packet>> sent_{};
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

/// Transport with the real close contract: `close` reports `on_close` once for
/// the connection, the way a socket does.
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

struct client_wire {
    std::shared_ptr<scripted_codec> codec{};
    std::shared_ptr<transport_record> record{};
};

void feed(const client_wire &wire, std::uint64_t connection,
          std::uint32_t packet_id, std::vector<std::byte> payload) {
    wire.codec->enqueue(connection, packet_id, std::move(payload));
    wire.record->handler.on_data(connection, {});
}

/// The four packets a client sends to enter play on an offline-mode server.
void join_play(const client_wire &wire, std::uint64_t connection,
               std::string_view name) {
    handshake_sb::intention intention{};
    intention.protocol = 777;
    intention.host = "localhost";
    intention.port = 25565;
    intention.next = 2;
    feed(wire, connection, handshake_sb::intention::packet_id,
         encode_payload(intention, handshake_sb::encode_intention));

    login_sb::hello hello{};
    hello.name = std::string{name};
    feed(wire, connection, login_sb::hello::packet_id,
         encode_payload(hello, login_sb::encode_hello));

    feed(wire, connection, login_sb::login_acknowledged::packet_id, {});
    feed(wire, connection, config_sb::finish_configuration::packet_id, {});
}

void confirm_teleport(const client_wire &wire, std::uint64_t connection,
                      std::uint32_t teleport_id, double x, double y, double z,
                      float yaw, float pitch) {
    play_sb::accept_teleportation ack{};
    ack.id = teleport_id;
    ack.x = x;
    ack.y = y;
    ack.z = z;
    ack.y_rot = yaw;
    ack.x_rot = pitch;
    feed(wire, connection, play_sb::accept_teleportation::packet_id,
         encode_payload(ack, play_sb::encode_accept_teleportation));
}

} // namespace

suite<"server/teleport-confirmation"> teleport_confirmation_tests = [] {
    boost::ut::tag("slow") /
        "server/teleport confirmation follows vanilla validation by default and hardened mode ignores the reported position"_test =
        [] {
            const auto run_case = [](std::string_view policy, bool hardened,
                                     bool contract) {
                const scratch_directory scratch{};
                constexpr std::uint64_t non_finite{1};
                constexpr std::uint64_t infinite{2};
                constexpr std::uint64_t out_of_range{3};
                constexpr std::uint64_t valid{4};
                constexpr std::uint64_t forged_position{5};
                constexpr std::uint64_t wrong_id{6};
                const auto world_root{scratch.path / "world"};
                expect(create_flat_world(world_root));
                if (!std::filesystem::exists(world_root)) {
                    return;
                }
                {
                    std::ofstream stream{scratch.path / "network.toml",
                                         std::ios::binary | std::ios::trunc};
                    stream << "bind_host = \"127.0.0.1\"\nport = 0\n"
                              "online_mode = false\nview_distance = 3\n"
                              "simulation_distance = 3\n";
                    if (hardened) {
                        stream << "teleport_confirmation = \"" << policy
                               << "\"\n";
                    }
                }
                auto store{config::store::empty()};
                static_cast<void>(store.mount(
                    {.name = "network",
                     .path = (scratch.path / "network.toml").string()}));
                static_cast<void>(store.load_all());
                auto view{store.module("network")};
                expect(view.has_value());
                if (!view) {
                    return;
                }
                std::unique_ptr<refrain::mod::host> host{};
                direct_handles direct{};
                auto handles{server::server_service_handles{}};
                handles = direct.handles;
                if (contract) {
                    auto spec{refrain::mod::load_gamepack_spec(
                        std::string{REFRAIN_SOURCE_DIR} +
                            "/gamepack/gamepack.toml",
                        "server")};
                    expect(static_cast<bool>(spec));
                    if (!spec) {
                        return;
                    }
                    auto plan{refrain::mod::preview_composition(*spec)};
                    expect(static_cast<bool>(plan));
                    if (!plan) {
                        return;
                    }
                    host = std::make_unique<refrain::mod::host>();
                    const std::span<const std::byte> image{
                        refrain::builtin::image_data(),
                        refrain::builtin::image_size()};
                    expect(static_cast<bool>(host->load(*plan, image)));
                    const auto selected{contract_handles(*host)};
                    expect(selected.has_value());
                    if (!selected) {
                        return;
                    }
                    handles = *selected;
                }
                auto port{server::make_world_port(handles)};
                expect(port != nullptr);
                if (port == nullptr) {
                    return;
                }
                auto wire{client_wire{
                    .codec = std::make_shared<scripted_codec>(),
                    .record = std::make_shared<transport_record>()}};
                const auto wire_copy{wire.record};
                const auto codec{wire.codec};
                // The runtime writes the authoritative record on its tick
                // thread; the test only reads the last copy after the run
                // returned.
                std::map<std::uint64_t, server::player_projection>
                    last_record{};
                std::map<std::uint64_t, std::size_t> positions_before{};
                std::array<std::atomic<std::uint32_t>, 7> entity_ids{};
                const auto capture = [&port, &last_record,
                                      &entity_ids](std::uint64_t connection) {
                    auto projected{port->player(connection)};
                    if (!projected) {
                        return;
                    }
                    last_record.insert_or_assign(connection, *projected);
                    entity_ids[connection].store(
                        static_cast<std::uint32_t>(projected->entity_id),
                        std::memory_order_release);
                };
                // The runtime resolves its data paths from the process working
                // directory by default; the test names the checkout snapshot so
                // it behaves the same from the build directory and from the
                // source root. The flat world already holds its column, so the
                // datapack under `data/` is not needed for generation.
                const std::string data_root{std::string{REFRAIN_SOURCE_DIR} +
                                            "/content/vanilla/26.3"};
                server::server_run_options options{};
                options.world_path = world_root.string();
                options.data_dir = data_root;
                options.tables_path = data_root + "/tables.rvtb";
                options.protocol_registry_path =
                    data_root + "/protocol_registry.json";
                options.ticks = 20;
                options.network = *view;
                options.protocol = wire.codec;
                options.make_transport =
                    [wire_copy](net::transport_handler handler, std::size_t) {
                        wire_copy->handler = std::move(handler);
                        return refrain::result<std::unique_ptr<net::transport>>{
                            std::make_unique<recording_transport>(wire_copy)};
                    };
                std::atomic<bool> listening{false};
                std::atomic<bool> finished{false};
                options.on_listening = [&listening](std::uint16_t) {
                    listening.store(true, std::memory_order_release);
                };
                options.on_tick = [&capture](std::uint64_t) {
                    capture(1);
                    capture(2);
                    capture(3);
                    capture(4);
                    capture(5);
                    capture(6);
                };
                int exit_code{1};
                std::thread runtime{[&] {
                    exit_code = server::run_server(options, handles, *port);
                    finished.store(true, std::memory_order_release);
                }};
                const auto deadline{std::chrono::steady_clock::now() +
                                    std::chrono::seconds{30}};
                while (!listening.load(std::memory_order_acquire) &&
                       !finished.load(std::memory_order_acquire) &&
                       std::chrono::steady_clock::now() < deadline) {
                    std::this_thread::sleep_for(std::chrono::milliseconds{2});
                }
                expect(listening.load(std::memory_order_acquire));
                if (listening.load(std::memory_order_acquire)) {
                    for (const auto connection : std::array<std::uint64_t, 6>{
                             non_finite, infinite, out_of_range, valid,
                             forged_position, wrong_id}) {
                        wire.record->handler.on_open(connection);
                    }
                    join_play(wire, non_finite, "NonFinite");
                    join_play(wire, infinite, "Infinite");
                    join_play(wire, out_of_range, "OutOfRange");
                    join_play(wire, valid, "Valid");
                    join_play(wire, forged_position, "Forged");
                    join_play(wire, wrong_id, "WrongId");
                    const auto issued = [&codec](std::uint64_t connection) {
                        const auto id{codec->issued_teleport_id(connection)};
                        expect(id.has_value()) << "connection " << connection;
                        return id.value_or(0U);
                    };
                    for (const auto connection : std::array<std::uint64_t, 6>{
                             non_finite, infinite, out_of_range, valid,
                             forged_position, wrong_id}) {
                        positions_before[connection] = codec->count_sent(
                            connection, play_cb::player_position::packet_id);
                    }
                    const auto nan{std::numeric_limits<double>::quiet_NaN()};
                    const auto inf{std::numeric_limits<double>::infinity()};
                    confirm_teleport(wire, non_finite, issued(non_finite), nan,
                                     64.0, 0.5, 0.0F, 0.0F);
                    confirm_teleport(wire, infinite, issued(infinite), 0.5, inf,
                                     0.5, 0.0F, 0.0F);
                    confirm_teleport(wire, out_of_range, issued(out_of_range),
                                     1.0e300, 64.0, 0.5, 0.0F, 0.0F);
                    // The view angle belongs to the client, so a confirmation
                    // carries it into the record. The reported position is a
                    // small legal delta from the server-sent position: vanilla
                    // accepts it as movement and hardened keeps the server
                    // position.
                    confirm_teleport(wire, valid, issued(valid), 0.6, 64.0, 0.5,
                                     90.0F, 0.0F);
                    // The next rotation/status-only report must continue from
                    // the pose the vanilla confirmation accepted, not from the
                    // pre-confirmation server snap pose.
                    play_sb::move_player_rot rotation{};
                    rotation.y_rot = 90.0F;
                    rotation.x_rot = 0.0F;
                    rotation.flags = 0;
                    feed(wire, valid, play_sb::move_player_rot::packet_id,
                         encode_payload(rotation,
                                        play_sb::encode_move_player_rot));
                    play_sb::move_player_status_only status{};
                    status.flags = 0;
                    feed(wire, valid,
                         play_sb::move_player_status_only::packet_id,
                         encode_payload(
                             status, play_sb::encode_move_player_status_only));
                    // An addressable place the server never sent.
                    confirm_teleport(wire, forged_position,
                                     issued(forged_position), 9.5, 80.0, 9.5,
                                     90.0F, 0.0F);
                    // An id the server never issued.
                    confirm_teleport(wire, wrong_id, issued(wrong_id) + 1U, 0.5,
                                     64.0, 0.5, 90.0F, 0.0F);
                    const auto wait_entity_id =
                        [&entity_ids](std::uint64_t connection) {
                            const auto wait_deadline{
                                std::chrono::steady_clock::now() +
                                std::chrono::seconds{5}};
                            while (std::chrono::steady_clock::now() <
                                   wait_deadline) {
                                const auto id{entity_ids[connection].load(
                                    std::memory_order_acquire)};
                                if (id != 0U) {
                                    return id;
                                }
                                std::this_thread::sleep_for(
                                    std::chrono::milliseconds{2});
                            }
                            return std::uint32_t{0};
                        };
                    const auto valid_entity{wait_entity_id(valid)};
                    const auto target_entity{wait_entity_id(forged_position)};
                    expect(valid_entity != 0U);
                    expect(target_entity != 0U);
                    expect(!finished.load(std::memory_order_acquire));
                    const auto send_attack = [&wire,
                                              valid](std::uint32_t target) {
                        play_sb::attack attack{};
                        attack.entity_id = static_cast<std::int32_t>(target);
                        feed(wire, valid, play_sb::attack::packet_id,
                             encode_payload(attack, play_sb::encode_attack));
                    };
                    if (valid_entity != 0U && target_entity != 0U) {
                        // Self-attacks and attacks on unknown entities change
                        // nothing; a nearby player target takes exactly one
                        // bare-handed point of damage.
                        send_attack(valid_entity);
                        send_attack(9999U);
                        send_attack(target_entity);
                    }
                }
                runtime.join();
                expect(exit_code == 0) << exit_code;
                const auto captured = [&](std::uint64_t connection)
                    -> const server::player_projection * {
                    const auto found{last_record.find(connection)};
                    expect(found != last_record.end())
                        << "connection " << connection;
                    return found == last_record.end() ? nullptr
                                                      : &found->second;
                };
                const auto extra_positions = [&](std::uint64_t connection) {
                    return codec->count_sent(
                               connection,
                               play_cb::player_position::packet_id) -
                           positions_before.at(connection);
                };
                const auto disconnected = [&](std::uint64_t connection) {
                    return codec->has_sent(connection,
                                           play_cb::disconnect::packet_id);
                };
                // A confirmation with a NaN position is refused in both modes,
                // independently of the teleport id.
                expect(disconnected(non_finite));
                expect(extra_positions(non_finite) == 0U);
                if (const auto *record{captured(non_finite)};
                    record != nullptr) {
                    expect(std::isfinite(record->x) &&
                           std::isfinite(record->y) &&
                           std::isfinite(record->z));
                    expect(std::fabs(record->x - 0.5) < 1.0e-9) << record->x;
                    expect(std::fabs(record->z - 0.5) < 1.0e-9) << record->z;
                    expect(std::fabs(record->y - 64.0) < 1.0) << record->y;
                    expect(record->yaw == 0.0F);
                    expect(record->pitch == 0.0F);
                }
                // An infinite coordinate passes the vanilla reference check and
                // is rejected by the movement validator with a corrective
                // teleport; hardened mode refuses it at the boundary.
                expect(disconnected(infinite) == hardened);
                expect(extra_positions(infinite) == (hardened ? 0U : 1U));
                if (const auto *record{captured(infinite)}; record != nullptr) {
                    expect(std::fabs(record->x - 0.5) < 1.0e-9) << record->x;
                    expect(std::fabs(record->z - 0.5) < 1.0e-9) << record->z;
                    expect(std::fabs(record->y - 64.0) < 1.0) << record->y;
                    expect(record->yaw == 0.0F);
                }
                // A finite position outside the reachable envelope stays
                // connected. Vanilla validates it as movement and sends a
                // correction at the server-sent position and rotation; hardened
                // ignores the position and keeps the reported view angle.
                expect(!disconnected(out_of_range));
                expect(extra_positions(out_of_range) == (hardened ? 0U : 1U));
                if (const auto *record{captured(out_of_range)};
                    record != nullptr) {
                    expect(std::fabs(record->x - 0.5) < 1.0e-9) << record->x;
                    expect(std::fabs(record->z - 0.5) < 1.0e-9) << record->z;
                    expect(record->yaw == 0.0F) << record->yaw;
                }
                // A small legal delta in the acknowledgement is adopted by the
                // vanilla movement validation and ignored by hardened mode.
                expect(!disconnected(valid));
                expect(extra_positions(valid) == 0U);
                if (const auto *record{captured(valid)}; record != nullptr) {
                    const auto expected_x{hardened ? 0.5 : 0.6};
                    expect(std::fabs(record->x - expected_x) < 1.0e-9)
                        << record->x;
                    expect(std::fabs(record->z - 0.5) < 1.0e-9) << record->z;
                    expect(std::fabs(record->yaw - 90.0F) < 1.0e-9)
                        << record->yaw;
                }
                // A forged position stays at the server-sent position. Vanilla
                // rejects it as movement with a fresh corrective teleport;
                // hardened ignores it without a correction.
                expect(!disconnected(forged_position));
                expect(extra_positions(forged_position) ==
                       (hardened ? 0U : 1U));
                if (const auto *record{captured(forged_position)};
                    record != nullptr) {
                    expect(std::fabs(record->x - 0.5) < 1.0e-9) << record->x;
                    expect(std::fabs(record->z - 0.5) < 1.0e-9) << record->z;
                    expect(record->y <= 64.0) << record->y;
                    expect(std::fabs(record->yaw - 90.0F) < 1.0e-9)
                        << record->yaw;
                }
                // A confirmation with another id is ignored as a whole.
                expect(!disconnected(wrong_id));
                expect(extra_positions(wrong_id) == 0U);
                if (const auto *record{captured(wrong_id)}; record != nullptr) {
                    expect(record->yaw == 0.0F) << record->yaw;
                    expect(record->pitch == 0.0F) << record->pitch;
                }
                if (const auto *record{captured(forged_position)};
                    record != nullptr) {
                    expect(record->health < 20.0F) << record->health;
                    expect(record->health >= 19.0F) << record->health;
                    expect(record->last_attacker == valid);
                    expect(record->last_damage ==
                           static_cast<std::uint32_t>(
                               sim::damage_source::player_attack));
                }
            };
            run_case("vanilla", false, false);
            run_case("hardened", true, false);
            run_case("vanilla", false, true);
            run_case("hardened", true, true);
        };

    "sim/wrap_degrees uses the reference half-turn boundary"_test = [] {
        expect(sim::wrap_degrees(180.0F) == -180.0F);
        expect(sim::wrap_degrees(-180.0F) == -180.0F);
        expect(sim::wrap_degrees(540.0F) == -180.0F);
        expect(sim::wrap_degrees(-540.0F) == -180.0F);
    };
};
