// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Delivery of the composed resource pack over the network: the announcement is
// derived from the delivered bytes, so the wire identity, the archive written
// to the download directory and the packets a connection receives must agree.
// These tests drive a server through a scripted codec with no sockets and
// assert the push/pop sequence per protocol state, the required-pack hold on
// the join, the decline disconnect, and a mid-session pack replacement. The
// codec records clientbound packets by id because a push and a pop are told
// apart only by the id prefixing their body.

#include <refrain/core/config.hpp>
#include <refrain/core/io.hpp>
#include <refrain/data/resource_pack.hpp>
#include <refrain/data/vfs.hpp>
#include <refrain/net/protocol_codec.hpp>
#include <refrain/net/resource_pack.hpp>
#include <refrain/net/server.hpp>
#include <refrain/net/transport.hpp>
#include <refrain/net/wire.hpp>
#include <refrain/protocol/current.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace net = refrain::net;
namespace data = refrain::data;
namespace config_cb = refrain::protocol::current::configuration::clientbound;
namespace config_sb = refrain::protocol::current::configuration::serverbound;
namespace handshake_sb = refrain::protocol::current::handshake::serverbound;
namespace login_sb = refrain::protocol::current::login::serverbound;
namespace play_cb = refrain::protocol::current::play::clientbound;
namespace play_sb = refrain::protocol::current::play::serverbound;
namespace common = refrain::protocol::current::common;
using net::uuid;

/// A pack whose files live in a map so composition sees a fixed entry order
/// regardless of how the container would enumerate them.
class map_pack final : public data::pack {
  public:
    map_pack(std::string label,
             std::vector<std::pair<std::string, std::string>> files)
        : label_{std::move(label)} {
        for (auto &[path, text] : files) {
            const auto size{static_cast<std::uint64_t>(text.size())};
            stored_.emplace(path, text);
            infos_.push_back(data::pack_file_info{.path = path, .size = size});
        }
        std::sort(
            infos_.begin(), infos_.end(),
            [](const data::pack_file_info &a, const data::pack_file_info &b) {
                return a.path < b.path;
            });
    }

    [[nodiscard]] auto format() const noexcept -> data::pack_format override {
        return data::pack_format::memory;
    }
    [[nodiscard]] auto label() const noexcept -> std::string_view override {
        return label_;
    }
    [[nodiscard]] auto file_count() const noexcept -> std::size_t override {
        return infos_.size();
    }
    [[nodiscard]] auto entries() const noexcept
        -> std::span<const data::pack_file_info> override {
        return infos_;
    }
    [[nodiscard]] auto find(std::string_view path) const noexcept
        -> const data::pack_file_info * override {
        const auto match{std::find_if(
            infos_.begin(), infos_.end(),
            [path](const data::pack_file_info &e) { return e.path == path; })};
        return match == infos_.end() ? nullptr : &*match;
    }
    [[nodiscard]] auto read(std::string_view path) const
        -> refrain::result<std::vector<std::byte>> override {
        const auto found{stored_.find(std::string{path})};
        if (found == stored_.end()) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::not_found, "no such entry")};
        }
        const auto bytes{std::as_bytes(
            std::span<const char>{found->second.data(), found->second.size()})};
        return std::vector<std::byte>{bytes.begin(), bytes.end()};
    }

  private:
    std::string label_;
    std::map<std::string, std::string> stored_{};
    std::vector<data::pack_file_info> infos_{};
};

/// The smallest two-layer composition that merges a language key: a builtin
/// layer and a mod layer that override one shared key and add their own.
[[nodiscard]] auto make_pack(std::string_view greet)
    -> refrain::result<data::composed_resource_pack> {
    map_pack builtin{"refrain",
                     {{"assets/refrain/lang/en_us.json",
                       R"({"refrain.test.greet":"Hello"})"}}};
    map_pack mod{"example",
                 {{"assets/example/lang/en_us.json",
                   R"({"example.test.hello":"Hi","refrain.test.greet":")" +
                       std::string{greet} + R"("})"},
                  {"assets/example/lang/de_de.json",
                   R"({"example.test.hello":"Hallo"})"}}};
    data::resource_pack_options options{};
    options.layers.push_back(
        data::resource_pack_layer{&builtin, "builtin", {}, {}});
    options.layers.push_back(data::resource_pack_layer{&mod, "mod", {}, {}});
    options.description = "Refrain server resources";
    return data::compose_resource_pack(options);
}

/// A composition with no entries at all.
[[nodiscard]] auto make_empty_pack()
    -> refrain::result<data::composed_resource_pack> {
    map_pack nothing{"empty", {}};
    data::resource_pack_options options{};
    options.layers.push_back(
        data::resource_pack_layer{&nothing, "empty", {}, {}});
    return data::compose_resource_pack(options);
}

/// Records every clientbound packet by id and hands the server the packets a
/// client would send, so a test drives state transitions without a socket.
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
        current_.erase(connection);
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
        std::function<void(std::uint64_t, std::uint32_t)> hook{};
        {
            const std::lock_guard lock{mutex_};
            sent_[connection].emplace_back(
                packet_id,
                std::vector<std::byte>{payload.begin(), payload.end()});
            hook = on_send;
        }
        if (hook) {
            hook(connection, packet_id);
        }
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
    /// Optional per-send hook, invoked without the codec mutex so a test can
    /// coordinate a concurrent publisher while a specific packet is in flight.
    std::function<void(std::uint64_t, std::uint32_t)> on_send{};

    /// Forget the packets recorded for one connection. Packet ids restart per
    /// protocol phase, so a configuration assertion must not see the login
    /// handshake's numeric ids.
    void forget(std::uint64_t connection) {
        const std::lock_guard lock{mutex_};
        sent_.erase(connection);
    }

    [[nodiscard]] auto sent(std::uint64_t connection) const
        -> std::vector<packet> {
        const std::lock_guard lock{mutex_};
        const auto found{sent_.find(connection)};
        return found == sent_.end() ? std::vector<packet>{} : found->second;
    }
    [[nodiscard]] auto count(std::uint64_t connection,
                             std::uint32_t packet_id) const -> std::size_t {
        std::size_t total{0};
        for (const auto &entry : sent(connection)) {
            if (entry.first == packet_id) {
                ++total;
            }
        }
        return total;
    }
    /// Decode the LAST clientbound packet with `id`, or null when none was
    /// sent.
    template <typename Packet, typename Decode>
    [[nodiscard]] auto last(std::uint64_t connection, std::uint32_t packet_id,
                            Decode decode) const -> std::optional<Packet> {
        const auto packets{sent(connection)};
        for (auto it = packets.rbegin(); it != packets.rend(); ++it) {
            if (it->first != packet_id) {
                continue;
            }
            net::reader in{it->second};
            Packet value{};
            if (!decode(in, value)) {
                return std::nullopt;
            }
            return std::optional<Packet>{value};
        }
        return std::nullopt;
    }

  private:
    mutable std::mutex mutex_{};
    std::map<std::uint64_t, std::deque<packet>> queues_{};
    std::map<std::uint64_t, std::vector<packet>> sent_{};
    std::map<std::uint64_t, std::vector<std::byte>> current_{};
    std::map<std::uint64_t, int> released_{};
    std::set<std::uint64_t> live_{};
};

struct transport_record {
    std::mutex mutex{};
    net::transport_handler handler{};
};

/// Transport with the real close contract so a disconnect closes cleanly.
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

/// A server carrying one optional announcement, plus the codec so the test can
/// read what was sent.
struct harness {
    std::shared_ptr<scripted_codec> codec{std::make_shared<scripted_codec>()};
    std::shared_ptr<transport_record> wire{
        std::make_shared<transport_record>()};
    std::filesystem::path dir{};
    std::unique_ptr<net::server> running{};
    std::string error{};

    explicit harness(std::optional<net::resource_pack_announcement> pack,
                     bool with_registries = false,
                     net::join_state_provider join_state = {}) {
        static std::atomic<std::uint64_t> sequence{0};
        dir =
            std::filesystem::temp_directory_path() /
            ("refrain-net-pack-" +
             std::to_string(static_cast<unsigned long long>(
                 std::chrono::steady_clock::now().time_since_epoch().count())) +
             "-" + std::to_string(sequence.fetch_add(1)));
        std::filesystem::create_directories(dir);
        {
            std::ofstream stream{dir / "network.toml",
                                 std::ios::binary | std::ios::trunc};
            stream
                << "bind_host = \"127.0.0.1\"\nport = 0\nonline_mode = false\n";
        }
        if (with_registries) {
            std::ofstream stream{dir / "registry.json",
                                 std::ios::binary | std::ios::trunc};
            stream << R"({"registries":[{"registry":"minecraft:test",)"
                      R"("entries":[{"name":"minecraft:a","id":0}]}]})";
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
        inputs.resource_pack = std::move(pack);
        inputs.join_state = std::move(join_state);
        if (with_registries) {
            inputs.registry_catalog_path = (dir / "registry.json").string();
        }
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

    ~harness() {
        if (running) {
            running->stop();
        }
        std::error_code ignored{};
        std::filesystem::remove_all(dir, ignored);
    }

    harness(const harness &) = delete;
    auto operator=(const harness &) -> harness & = delete;

    void open(std::uint64_t connection) { wire->handler.on_open(connection); }

    void feed(std::uint64_t connection, std::uint32_t packet_id,
              std::vector<std::byte> payload) {
        codec->enqueue(connection, packet_id, std::move(payload));
        wire->handler.on_data(connection, {});
    }

    /// Drive a connection to configuration with no pack answer yet.
    void join_configuration(std::uint64_t connection,
                            std::int64_t profile = 0) {
        handshake_sb::intention intention{};
        intention.protocol = 777;
        intention.host = "localhost";
        intention.port = 25565;
        intention.next = 2;
        feed(connection, handshake_sb::intention::packet_id,
             encode_payload(intention, handshake_sb::encode_intention));
        login_sb::hello hello{};
        // Only [A-Za-z0-9_] is a legal Java Edition name, so a hyphen here
        // would end the session during login before any configuration packet
        // exists.
        hello.name = "packtester" + std::to_string(connection);
        hello.profile_high = profile;
        hello.profile_low = profile;
        feed(connection, login_sb::hello::packet_id,
             encode_payload(hello, login_sb::encode_hello));
        feed(connection, login_sb::login_acknowledged::packet_id, {});
        // Packet ids restart per phase: the login handshake uses the same
        // numbers as configuration, so the recording is cleared at the boundary
        // and each phase is asserted on its own packets.
        codec->forget(connection);
    }

    /// Answer the pack-selection step. The reference server queues the pack
    /// announcement as a configuration task behind the registry
    /// synchronisation, so this is the first point a push can appear.
    void select_packs(std::uint64_t connection) {
        config_sb::select_known_packs known{};
        known.packs.push_back(common::known_pack{
            .pack_namespace = "minecraft", .id = "core", .version = "26.3"});
        feed(connection, config_sb::select_known_packs::packet_id,
             encode_payload(known, config_sb::encode_select_known_packs));
    }

    /// Drive a connection to play, answering the pack-selection step on the way
    /// so a queued announcement is delivered in configuration first.
    void join_play(std::uint64_t connection, std::int64_t profile = 0) {
        join_configuration(connection, profile);
        select_packs(connection);
        feed(connection, config_sb::finish_configuration::packet_id, {});
    }

    /// Send a configuration-phase acknowledgement for `id`.
    void ack_configuration(std::uint64_t connection, uuid id,
                           common::resource_pack_action action) {
        config_sb::resource_pack packet{.id = id, .action = action};
        feed(connection, config_sb::resource_pack::packet_id,
             encode_payload(packet, config_sb::encode_resource_pack));
    }
};

suite<"net/resource-pack"> net_resource_pack_tests = [] {
    "describe derives identity from the delivered bytes"_test = [] {
        const auto pack{make_pack("Overridden")};
        expect(static_cast<bool>(pack));
        if (!pack) {
            return;
        }
        const auto descriptor{net::resource_pack_descriptor::describe(*pack)};
        expect(descriptor.hash == data::resource_pack_hash(pack->bytes()));
        expect(descriptor.hash.size() == 40U);
        // The same content composes to the same identity on every rebuild,
        // which is what lets a client cache a pack by hash.
        const auto again{make_pack("Overridden")};
        expect(again && net::resource_pack_descriptor::describe(*again).id ==
                            descriptor.id);
        // Different content is a different pack.
        const auto changed{make_pack("Changed")};
        expect(changed &&
               net::resource_pack_descriptor::describe(*changed).id !=
                   descriptor.id);
        // An empty composition has no digest to compare, so it carries no
        // identity; the publisher withdraws rather than push it.
        const auto empty{make_empty_pack()};
        expect(static_cast<bool>(empty));
        if (empty) {
            const auto blank{net::resource_pack_descriptor::describe(*empty)};
            expect(blank.hash.empty());
            expect(blank.id == uuid{});
        }
    };

    "announcements carry a body for both protocol states"_test = [] {
        const auto pack{make_pack("Hello")};
        expect(static_cast<bool>(pack));
        if (!pack) {
            return;
        }
        auto descriptor{net::resource_pack_descriptor::describe(*pack)};
        descriptor.url = "https://cdn.test/" + descriptor.hash + ".zip";
        descriptor.required = true;
        const auto announcement{
            net::make_resource_pack_announcement(descriptor)};
        expect(static_cast<bool>(announcement));
        if (!announcement) {
            return;
        }
        // A stored body carries the VarInt packet id that the transport
        // strips, so a decode test consumes it first.
        net::reader config_in{announcement->push.configuration};
        static_cast<void>(config_in.read_varint());
        config_cb::resource_pack_push config{};
        expect(static_cast<bool>(
            config_cb::decode_resource_pack_push(config_in, config)));
        expect(config.id == descriptor.id);
        expect(config.hash == descriptor.hash);
        expect(config.url == descriptor.url);
        expect(config.required);
        expect(!config.prompt);
        net::reader play_in{announcement->push.play};
        static_cast<void>(play_in.read_varint());
        play_cb::resource_pack_push play{};
        expect(static_cast<bool>(
            play_cb::decode_resource_pack_push(play_in, play)));
        expect(play.id == descriptor.id);
        expect(play.hash == descriptor.hash);
        // A withdrawal names the pack so a client that has several discards
        // the right one.
        const auto pop{net::encode_resource_pack_pop(descriptor.id)};
        expect(static_cast<bool>(pop));
        if (pop) {
            net::reader pop_in{pop->configuration};
            static_cast<void>(pop_in.read_varint());
            config_cb::resource_pack_pop popped{};
            expect(static_cast<bool>(
                config_cb::decode_resource_pack_pop(pop_in, popped)));
            expect(popped.id && *popped.id == descriptor.id);
        }
        // An id-less pop is still encodable for the empty-pack case.
        const auto clear{net::encode_resource_pack_pop(std::nullopt)};
        expect(static_cast<bool>(clear));
    };

    "url derives from the digest and rejects traversal"_test = [] {
        const std::filesystem::path file{"a1b2c3d4e5f6a7b8c9d0.zip"};
        const auto named{net::resource_pack_url({}, "example.org", file)};
        expect(static_cast<bool>(named) &&
               *named == "https://example.org/a1b2c3d4e5f6a7b8c9d0.zip");
        // An explicit base wins and keeps its scheme and port; a trailing
        // separator must not produce a doubled slash.
        const auto base{
            net::resource_pack_url("https://cdn.test:8443/packs/", {}, file)};
        expect(static_cast<bool>(base) &&
               *base == "https://cdn.test:8443/packs/a1b2c3d4e5f6a7b8c9d0.zip");
        // A base url with no scheme cannot be fetched by a client.
        expect(!net::resource_pack_url("cdn.test", {}, file));
        // Any path separator in the file name would let a caller aim the
        // download at an arbitrary location on the host.
        expect(!net::resource_pack_url({}, "cdn.test", "sub/../../etc.zip"));
        expect(!net::resource_pack_url({}, "cdn.test", ""));
        expect(!net::resource_pack_url({}, "cdn.test", "bad\\name.zip"));
    };

    "publisher writes one archive per digest then replaces it"_test = [] {
        const auto directory{std::filesystem::temp_directory_path() /
                             ("refrain-pack-dir-" +
                              std::to_string(static_cast<unsigned long long>(
                                  std::chrono::steady_clock::now()
                                      .time_since_epoch()
                                      .count())))};
        net::resource_pack_publisher publisher{directory, "https://cdn.test",
                                               true, std::nullopt};
        const auto first{make_pack("Hello")};
        expect(static_cast<bool>(first));
        if (!first) {
            return;
        }
        const auto published{publisher.publish(*first)};
        expect(static_cast<bool>(published));
        if (!published) {
            return;
        }
        expect(static_cast<bool>(published->push));
        expect(!published->replaced);
        expect(published->hash == first->hash());
        expect(publisher.path() == directory / (first->hash() + ".zip"));
        // The file on disk is byte-identical to the archive the digest
        // describes, so a client that fetches it reproduces the identity.
        std::ifstream on_disk{publisher.path(), std::ios::binary};
        const std::string raw{std::istreambuf_iterator<char>(on_disk),
                              std::istreambuf_iterator<char>()};
        on_disk.close();
        const std::span<const std::byte> written{
            std::as_bytes(std::span<const char>{raw.data(), raw.size()})};
        expect(written.size() == first->bytes().size());
        expect(std::ranges::equal(written, first->bytes()));
        const auto descriptor{publisher.descriptor()};
        expect(descriptor.has_value() &&
               descriptor->url.starts_with("https://cdn.test/"));
        expect(descriptor.has_value() &&
               descriptor->url.find(first->hash()) != std::string::npos);
        expect(descriptor.has_value() && descriptor->required);
        // The file a client downloads carries both locale tables at the
        // archive root, with the higher-priority layer's value merged in.
        {
            auto delivered{
                data::open_zip_pack(publisher.path().string(), "published")};
            expect(delivered.has_value());
            if (delivered) {
                const auto english{
                    (*delivered)->read_text("assets/refrain/lang/en_us.json")};
                const auto example{
                    (*delivered)->read_text("assets/example/lang/en_us.json")};
                const auto german{
                    (*delivered)->read_text("assets/example/lang/de_de.json")};
                expect(english.has_value() && example.has_value() &&
                       german.has_value());
                if (english && example && german) {
                    expect(english->find("refrain.test.greet") !=
                           std::string::npos);
                    expect(english->find("Hello") != std::string::npos);
                    expect(example->find("example.test.hello") !=
                           std::string::npos);
                    expect(example->find("refrain.test.greet") !=
                           std::string::npos);
                    expect(example->find("Hello") != std::string::npos);
                    expect(german->find("example.test.hello") !=
                           std::string::npos);
                    expect(german->find("Hallo") != std::string::npos);
                }
                expect((*delivered)->find("assets/example/lang/en_us.json") !=
                       nullptr);
            }
        }

        // Republishing identical content neither rewrites the file nor
        // withdraws the pack: clients already hold the right bytes.
        const auto again{publisher.publish(*first)};
        expect(again && !again->replaced);

        // Different content is a new pack: the superseded archive is removed
        // and the caller is told to pop the old id before the push.
        const auto second{make_pack("Changed")};
        expect(second && second->hash() != first->hash());
        const auto replaced{publisher.publish(*second)};
        expect(static_cast<bool>(replaced));
        if (replaced) {
            expect(static_cast<bool>(replaced->replaced));
            expect(static_cast<bool>(replaced->push));
            expect(replaced->hash == second->hash());
            expect(replaced->announcement && descriptor &&
                   replaced->announcement->descriptor.id != descriptor->id);
            expect(not std::filesystem::exists(directory /
                                               (first->hash() + ".zip")));
            expect(
                std::filesystem::exists(directory / (second->hash() + ".zip")));
            net::reader pop_in{replaced->replaced->configuration};
            static_cast<void>(pop_in.read_varint());
            config_cb::resource_pack_pop popped{};
            expect(static_cast<bool>(
                config_cb::decode_resource_pack_pop(pop_in, popped)));
            expect(popped.id && descriptor && *popped.id == descriptor->id);
        }

        const auto withdrawn{publisher.withdraw()};
        expect(static_cast<bool>(withdrawn));
        expect(publisher.path().empty());
        expect(!publisher.descriptor());
        std::filesystem::remove_all(directory);
    };

    "an empty composition withdraws instead of pushing"_test = [] {
        net::resource_pack_publisher publisher{
            {}, "https://cdn.test", true, std::nullopt};
        const auto empty{make_empty_pack()};
        expect(static_cast<bool>(empty));
        if (!empty) {
            return;
        }
        const auto published{publisher.publish(*empty)};
        expect(static_cast<bool>(published));
        if (published) {
            expect(!published->push);
            expect(!published->announcement);
            expect(published->hash.empty());
            expect(publisher.path().empty());
        }
    };

    "a failed publish keeps the old identity clear"_test = [] {
        // A directory whose parent is a regular file cannot hold an archive, so
        // the write must fail with nothing published rather than announce bytes
        // no client could download.
        const auto blocker{std::filesystem::temp_directory_path() /
                           ("refrain-pack-blocker-" +
                            std::to_string(static_cast<unsigned long long>(
                                std::chrono::steady_clock::now()
                                    .time_since_epoch()
                                    .count())))};
        {
            std::ofstream as_file{blocker};
            as_file << "not a directory\n";
        }
        net::resource_pack_publisher publisher{
            blocker / "nested", "https://cdn.test", false, std::nullopt};
        const auto pack{make_pack("Hello")};
        expect(static_cast<bool>(pack));
        if (pack) {
            const auto failed{publisher.publish(*pack)};
            expect(!static_cast<bool>(failed));
            expect(publisher.path().empty());
            expect(!publisher.descriptor());
        }
        std::filesystem::remove(blocker);
    };

    "acknowledgements are terminal or declining by action"_test = [] {
        using action = common::resource_pack_action;
        const auto accepted{
            net::classify_resource_pack_ack(uuid{}, action::accepted)};
        expect(!accepted.terminal);
        expect(!accepted.declined);
        const auto downloaded{
            net::classify_resource_pack_ack(uuid{}, action::downloaded)};
        expect(!downloaded.terminal);
        const auto loaded{net::classify_resource_pack_ack(
            uuid{}, action::successfully_loaded)};
        expect(loaded.terminal);
        expect(!loaded.declined);
        const auto declined{
            net::classify_resource_pack_ack(uuid{}, action::declined)};
        expect(declined.terminal);
        expect(declined.declined);
        // A raw play-phase value outside the defined range is treated as a
        // terminal discard so the server stops waiting on it.
        const auto unknown{net::classify_resource_pack_ack(uuid{}, 999U)};
        expect(unknown.terminal);
        expect(!unknown.declined);
        net::resource_pack_descriptor required{};
        required.required = true;
        net::resource_pack_descriptor optional{};
        optional.required = false;
        expect(net::resource_pack_refusal_disconnects(required, declined));
        expect(!net::resource_pack_refusal_disconnects(optional, declined));
        expect(!net::resource_pack_refusal_disconnects(
            required,
            net::classify_resource_pack_ack(
                uuid{}, common::resource_pack_action::failed_download)));
    };

    "required pack pushes at configuration and holds finish"_test = [] {
        const auto pack{make_pack("Hello")};
        expect(static_cast<bool>(pack));
        if (!pack) {
            return;
        }
        auto descriptor{net::resource_pack_descriptor::describe(*pack)};
        descriptor.url = "https://cdn.test/" + descriptor.hash + ".zip";
        descriptor.required = true;
        const auto announcement{
            net::make_resource_pack_announcement(descriptor)};
        expect(static_cast<bool>(announcement));
        if (!announcement) {
            return;
        }
        harness test{net::resource_pack_announcement{*announcement}};
        expect(static_cast<bool>(test.running));
        if (!test.running) {
            return;
        }
        const std::uint64_t id{5100};
        test.open(id);
        test.join_configuration(id, 5100);
        // Entering configuration alone sends nothing yet: the announcement is
        // queued as a task behind the registry synchronisation, exactly as the
        // reference server orders its configuration tasks.
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 0U);

        // The selection step reaches the registry task, which pushes the pack
        // and withholds the finish while a required pack is unanswered.
        test.select_packs(id);
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 1U);
        // The first push of a session accompanies no pop: the client holds
        // nothing to discard.
        expect(test.codec->count(id, config_cb::resource_pack_pop::packet_id) ==
               0U);
        expect(test.codec->count(
                   id, config_cb::finish_configuration::packet_id) == 0U);
        // A non-terminal acknowledgement keeps the hold open.
        test.ack_configuration(id, descriptor.id,
                               common::resource_pack_action::accepted);
        expect(test.codec->count(
                   id, config_cb::finish_configuration::packet_id) == 0U);
        // The terminal acknowledgement releases it and the join proceeds.
        test.ack_configuration(
            id, descriptor.id,
            common::resource_pack_action::successfully_loaded);
        expect(test.codec->count(
                   id, config_cb::finish_configuration::packet_id) == 1U);
    };

    "declining a required pack disconnects in configuration"_test = [] {
        const auto pack{make_pack("Hello")};
        expect(static_cast<bool>(pack));
        if (!pack) {
            return;
        }
        auto descriptor{net::resource_pack_descriptor::describe(*pack)};
        descriptor.url = "https://cdn.test/" + descriptor.hash + ".zip";
        descriptor.required = true;
        const auto announcement{
            net::make_resource_pack_announcement(descriptor)};
        expect(static_cast<bool>(announcement));
        if (!announcement) {
            return;
        }
        harness test{net::resource_pack_announcement{*announcement}};
        expect(static_cast<bool>(test.running));
        if (!test.running) {
            return;
        }
        const std::uint64_t id{5101};
        test.open(id);
        test.join_configuration(id, 5101);
        // The decline is answered only for a pack the connection was actually
        // given, so the announcement must have been delivered first.
        test.select_packs(id);
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 1U);
        test.ack_configuration(id, descriptor.id,
                               common::resource_pack_action::declined);
        // A decline of a required pack ends the session with a disconnect,
        // not a finish; the join never completes.
        expect(test.codec->count(id, config_cb::disconnect::packet_id) == 1U);
        expect(test.codec->count(
                   id, config_cb::finish_configuration::packet_id) == 0U);
    };

    "an optional pack never holds the join"_test = [] {
        const auto pack{make_pack("Hello")};
        expect(static_cast<bool>(pack));
        if (!pack) {
            return;
        }
        auto descriptor{net::resource_pack_descriptor::describe(*pack)};
        descriptor.url = "https://cdn.test/" + descriptor.hash + ".zip";
        descriptor.required = false;
        const auto announcement{
            net::make_resource_pack_announcement(descriptor)};
        expect(static_cast<bool>(announcement));
        if (!announcement) {
            return;
        }
        harness test{net::resource_pack_announcement{*announcement}};
        expect(static_cast<bool>(test.running));
        if (!test.running) {
            return;
        }
        const std::uint64_t id{5102};
        test.open(id);
        test.join_configuration(id, 5102);
        test.select_packs(id);
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 1U);
        // A client may finish without ever answering an optional pack: the
        // finish packet is not withheld, so the join needs no acknowledgement
        // at all.
        test.feed(id, config_sb::finish_configuration::packet_id, {});
        expect(test.codec->count(
                   id, config_cb::finish_configuration::packet_id) == 1U);
        // Entering play must not re-push the pack already delivered in
        // configuration; the same identity is idempotent.
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 1U);
        expect(test.codec->count(id, play_cb::resource_pack_push::packet_id) ==
               0U);
    };

    "a client that skips selection still gets the pack at finish"_test = [] {
        const auto pack{make_pack("Hello")};
        expect(static_cast<bool>(pack));
        if (!pack) {
            return;
        }
        auto descriptor{net::resource_pack_descriptor::describe(*pack)};
        descriptor.url = "https://cdn.test/" + descriptor.hash + ".zip";
        descriptor.required = true;
        const auto announcement{
            net::make_resource_pack_announcement(descriptor)};
        expect(static_cast<bool>(announcement));
        if (!announcement) {
            return;
        }
        harness test{net::resource_pack_announcement{*announcement}};
        expect(static_cast<bool>(test.running));
        if (!test.running) {
            return;
        }
        const std::uint64_t id{5103};
        test.open(id);
        test.join_configuration(id, 5103);
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 0U);
        // Going straight to finish (no select_known_packs) must still push
        // the pack and must not let a required pack be bypassed: the finish
        // request is the last pre-play point a change can reach.
        test.feed(id, config_sb::finish_configuration::packet_id, {});
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 1U);
        expect(test.codec->count(
                   id, config_cb::finish_configuration::packet_id) == 0U);
        test.ack_configuration(
            id, descriptor.id,
            common::resource_pack_action::successfully_loaded);
        expect(test.codec->count(
                   id, config_cb::finish_configuration::packet_id) == 1U);
        // The answer releases the held join; no second push is emitted.
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 1U);
    };

    "set_resource_pack pops the old and pushes the new in play"_test = [] {
        const auto first{make_pack("Hello")};
        const auto second{make_pack("Changed")};
        expect(first && second);
        if (!first || !second) {
            return;
        }
        auto a{net::resource_pack_descriptor::describe(*first)};
        auto b{net::resource_pack_descriptor::describe(*second)};
        a.url = "https://cdn.test/a.zip";
        b.url = "https://cdn.test/b.zip";
        const auto pack_a{net::make_resource_pack_announcement(a)};
        const auto pack_b{net::make_resource_pack_announcement(b)};
        expect(pack_a && pack_b);
        if (!pack_a || !pack_b) {
            return;
        }
        harness test{net::resource_pack_announcement{*pack_a}};
        expect(static_cast<bool>(test.running));
        if (!test.running) {
            return;
        }
        const std::uint64_t id{5104};
        test.open(id);
        test.join_play(id, 5104);
        const auto config_pushes{
            test.codec->count(id, config_cb::resource_pack_push::packet_id)};
        // A mid-session replacement in play pops the held pack then pushes
        // the replacement, in that order, so a client never holds two.
        test.running->set_resource_pack(
            net::resource_pack_announcement{*pack_b});
        expect(test.codec->count(id, play_cb::resource_pack_pop::packet_id) ==
               1U);
        expect(test.codec->count(id, play_cb::resource_pack_push::packet_id) ==
               1U);
        const auto popped{test.codec->last<play_cb::resource_pack_pop>(
            id, play_cb::resource_pack_pop::packet_id,
            play_cb::decode_resource_pack_pop)};
        const auto pushed{test.codec->last<play_cb::resource_pack_push>(
            id, play_cb::resource_pack_push::packet_id,
            play_cb::decode_resource_pack_push)};
        expect(popped && *popped->id == a.id);
        expect(pushed && pushed->id == b.id && pushed->hash == b.hash);
        // Re-publishing the identical announcement changes nothing.
        test.running->set_resource_pack(
            net::resource_pack_announcement{*pack_b});
        expect(test.codec->count(id, play_cb::resource_pack_push::packet_id) ==
               1U);
        expect(test.codec->count(id, play_cb::resource_pack_pop::packet_id) ==
               1U);
        // Removing the pack pops it and pushes nothing.
        test.running->set_resource_pack(std::nullopt);
        expect(test.codec->count(id, play_cb::resource_pack_pop::packet_id) ==
               2U);
        expect(test.codec->count(id, play_cb::resource_pack_push::packet_id) ==
               1U);
        expect(
            test.codec->count(id, config_cb::resource_pack_push::packet_id) ==
            config_pushes);
    };

    "no announcement delivers no pack packets"_test = [] {
        harness test{std::nullopt};
        expect(static_cast<bool>(test.running));
        if (!test.running) {
            return;
        }
        const std::uint64_t id{5105};
        test.open(id);
        test.join_play(id, 5105);
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 0U);
        expect(test.codec->count(id, config_cb::resource_pack_pop::packet_id) ==
               0U);
        expect(test.codec->count(id, play_cb::resource_pack_push::packet_id) ==
               0U);
        expect(test.codec->count(id, play_cb::resource_pack_pop::packet_id) ==
               0U);
    };

    "published mid-configuration reaches the client once"_test = [] {
        const auto pack{make_pack("Hello")};
        expect(static_cast<bool>(pack));
        if (!pack) {
            return;
        }
        auto descriptor{net::resource_pack_descriptor::describe(*pack)};
        descriptor.url = "https://cdn.test/" + descriptor.hash + ".zip";
        descriptor.required = false;
        const auto announcement{
            net::make_resource_pack_announcement(descriptor)};
        expect(static_cast<bool>(announcement));
        if (!announcement) {
            return;
        }
        harness test{std::nullopt};
        expect(static_cast<bool>(test.running));
        if (!test.running) {
            return;
        }
        const std::uint64_t id{5106};
        test.open(id);
        test.join_configuration(id, 5106);
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 0U);
        // A late publication during configuration pushes once in that phase.
        test.running->set_resource_pack(
            net::resource_pack_announcement{*announcement});
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 1U);
        // An optional pack does not hold the join, so finishing moves to
        // play without a duplicate push.
        config_sb::select_known_packs known{};
        known.packs.push_back(common::known_pack{
            .pack_namespace = "minecraft", .id = "core", .version = "26.3"});
        test.feed(id, config_sb::select_known_packs::packet_id,
                  encode_payload(known, config_sb::encode_select_known_packs));
        test.feed(id, config_sb::finish_configuration::packet_id, {});
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 1U);
        expect(test.codec->count(id, play_cb::resource_pack_push::packet_id) ==
               0U);
    };

    "a pack published before selection waits for the registries"_test = [] {
        const auto pack{make_pack("Hello")};
        expect(static_cast<bool>(pack));
        if (!pack) {
            return;
        }
        auto descriptor{net::resource_pack_descriptor::describe(*pack)};
        descriptor.url = "https://cdn.test/" + descriptor.hash + ".zip";
        descriptor.required = false;
        const auto announcement{
            net::make_resource_pack_announcement(descriptor)};
        expect(static_cast<bool>(announcement));
        if (!announcement) {
            return;
        }
        harness test{std::nullopt, true};
        expect(static_cast<bool>(test.running));
        if (!test.running) {
            return;
        }
        const std::uint64_t id{5107};
        test.open(id);
        test.join_configuration(id, 5107);
        // The client has not selected its known packs yet, so no registry
        // data was sent. A pack published now may be pushed, but the
        // finish packet must wait for the registry synchronisation that
        // the selection step triggers.
        test.running->set_resource_pack(
            net::resource_pack_announcement{*announcement});
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 0U);
        expect(test.codec->count(
                   id, config_cb::finish_configuration::packet_id) == 0U);
        test.select_packs(id);
        expect(test.codec->count(
                   id, config_cb::resource_pack_push::packet_id) == 1U);
        expect(test.codec->count(
                   id, config_cb::finish_configuration::packet_id) == 1U);
        const auto packets{test.codec->sent(id)};
        const auto registry{std::find_if(
            packets.begin(), packets.end(),
            [](const scripted_codec::packet &entry) {
                return entry.first == config_cb::registry_data::packet_id;
            })};
        const auto finish{
            std::find_if(packets.begin(), packets.end(),
                         [](const scripted_codec::packet &entry) {
                             return entry.first ==
                                    config_cb::finish_configuration::packet_id;
                         })};
        const auto push{std::find_if(
            packets.begin(), packets.end(),
            [](const scripted_codec::packet &entry) {
                return entry.first == config_cb::resource_pack_push::packet_id;
            })};
        expect(registry != packets.end());
        expect(push != packets.end());
        expect(finish != packets.end());
        expect(registry < push);
        expect(push < finish);
    };

    "a pack published during registry transmission waits until registries finish"_test =
        [] {
            const auto pack{make_pack("During registries")};
            expect(static_cast<bool>(pack));
            if (!pack) {
                return;
            }
            auto descriptor{net::resource_pack_descriptor::describe(*pack)};
            descriptor.url = "https://cdn.test/" + descriptor.hash + ".zip";
            descriptor.required = false;
            const auto announcement{
                net::make_resource_pack_announcement(descriptor)};
            expect(static_cast<bool>(announcement));
            if (!announcement) {
                return;
            }
            harness test{std::nullopt, true};
            expect(static_cast<bool>(test.running));
            if (!test.running) {
                return;
            }
            const std::uint64_t id{5110};
            test.open(id);
            test.join_configuration(id, 5110);
            std::mutex gate_mutex{};
            std::condition_variable gate_cv{};
            bool entered_registry{false};
            bool release_registry{false};
            test.codec->on_send = [&](std::uint64_t connection,
                                      std::uint32_t packet_id) {
                if (connection != id ||
                    packet_id != config_cb::registry_data::packet_id) {
                    return;
                }
                std::unique_lock lock{gate_mutex};
                entered_registry = true;
                gate_cv.notify_all();
                gate_cv.wait(lock, [&] { return release_registry; });
            };
            std::thread selector{[&] { test.select_packs(id); }};
            {
                std::unique_lock lock{gate_mutex};
                gate_cv.wait(lock, [&] { return entered_registry; });
            }
            std::atomic<bool> publisher_started{false};
            std::thread publisher{[&] {
                publisher_started.store(true);
                test.running->set_resource_pack(
                    net::resource_pack_announcement{*announcement});
            }};
            while (!publisher_started.load()) {
                std::this_thread::yield();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            {
                const auto during{test.codec->sent(id)};
                expect(std::none_of(
                    during.begin(), during.end(),
                    [](const scripted_codec::packet &entry) {
                        return entry.first ==
                                   config_cb::resource_pack_push::packet_id ||
                               entry.first ==
                                   config_cb::finish_configuration::packet_id;
                    }));
            }
            {
                const std::lock_guard lock{gate_mutex};
                release_registry = true;
                gate_cv.notify_all();
            }
            selector.join();
            publisher.join();
            const auto packets{test.codec->sent(id)};
            std::size_t last_registry{0};
            std::size_t push_index{0};
            std::size_t finish_index{0};
            bool saw_registry{false};
            bool saw_push{false};
            bool saw_finish{false};
            for (std::size_t index = 0; index < packets.size(); ++index) {
                const auto packet_id{packets[index].first};
                if (packet_id == config_cb::registry_data::packet_id ||
                    packet_id == config_cb::update_tags::packet_id) {
                    last_registry = index;
                    saw_registry = true;
                } else if (packet_id ==
                           config_cb::resource_pack_push::packet_id) {
                    push_index = index;
                    saw_push = true;
                } else if (packet_id ==
                           config_cb::finish_configuration::packet_id) {
                    finish_index = index;
                    saw_finish = true;
                }
            }
            expect(saw_registry);
            expect(saw_push);
            expect(saw_finish);
            expect(last_registry < push_index);
            expect(push_index < finish_index);
        };

    "a pack published before play login is delivered after the login packet"_test =
        [] {
            const auto first{make_pack("Before login")};
            const auto second{make_pack("Published during login")};
            expect(first && second);
            if (!first || !second) {
                return;
            }
            auto a{net::resource_pack_descriptor::describe(*first)};
            auto b{net::resource_pack_descriptor::describe(*second)};
            a.url = "https://cdn.test/a.zip";
            b.url = "https://cdn.test/b.zip";
            a.required = false;
            const auto pack_a{net::make_resource_pack_announcement(a)};
            const auto pack_b{net::make_resource_pack_announcement(b)};
            expect(pack_a && pack_b);
            if (!pack_a || !pack_b) {
                return;
            }
            std::mutex gate_mutex{};
            std::condition_variable gate_cv{};
            bool entered_login{false};
            bool release_login{false};
            auto join_state = [&](const net::player_identity &) {
                std::unique_lock lock{gate_mutex};
                entered_login = true;
                gate_cv.notify_all();
                gate_cv.wait(lock, [&] { return release_login; });
                return net::join_state{.mode = net::game_mode::creative};
            };
            harness test{net::resource_pack_announcement{*pack_a}, true,
                         std::move(join_state)};
            expect(static_cast<bool>(test.running));
            if (!test.running) {
                return;
            }
            const std::uint64_t id{5111};
            test.open(id);
            test.join_configuration(id, 5111);
            test.select_packs(id);
            std::thread finisher{[&] {
                test.feed(id, config_sb::finish_configuration::packet_id, {});
            }};
            {
                std::unique_lock lock{gate_mutex};
                gate_cv.wait(lock, [&] { return entered_login; });
            }
            // The connection is in play and its login burst is paused. A pack
            // published now must not reach the play stream before the login
            // packet; it is delivered once the burst completes.
            test.running->set_resource_pack(
                net::resource_pack_announcement{*pack_b});
            expect(test.codec->count(
                       id, play_cb::resource_pack_push::packet_id) == 0U);
            expect(test.codec->count(
                       id, play_cb::resource_pack_pop::packet_id) == 0U);
            {
                const std::lock_guard lock{gate_mutex};
                release_login = true;
                gate_cv.notify_all();
            }
            finisher.join();
            const auto packets{test.codec->sent(id)};
            std::size_t login_index{0};
            std::size_t pop_index{0};
            std::size_t push_index{0};
            bool saw_login{false};
            bool saw_pop{false};
            bool saw_push{false};
            for (std::size_t index = 0; index < packets.size(); ++index) {
                if (packets[index].first == play_cb::login::packet_id) {
                    login_index = index;
                    saw_login = true;
                } else if (packets[index].first ==
                           play_cb::resource_pack_pop::packet_id) {
                    pop_index = index;
                    saw_pop = true;
                } else if (packets[index].first ==
                           play_cb::resource_pack_push::packet_id) {
                    push_index = index;
                    saw_push = true;
                }
            }
            expect(saw_login);
            expect(saw_pop);
            expect(saw_push);
            expect(login_index < pop_index);
            expect(pop_index < push_index);
        };

    "finish request before the answer emits one finish before play login"_test =
        [] {
            const auto pack{make_pack("Hello")};
            expect(static_cast<bool>(pack));
            if (!pack) {
                return;
            }
            auto descriptor{net::resource_pack_descriptor::describe(*pack)};
            descriptor.url = "https://cdn.test/" + descriptor.hash + ".zip";
            descriptor.required = true;
            const auto announcement{
                net::make_resource_pack_announcement(descriptor)};
            expect(static_cast<bool>(announcement));
            if (!announcement) {
                return;
            }
            harness test{net::resource_pack_announcement{*announcement}, true};
            expect(static_cast<bool>(test.running));
            if (!test.running) {
                return;
            }
            const std::uint64_t id{5108};
            test.open(id);
            test.join_configuration(id, 5108);
            test.select_packs(id);
            // The client asks to finish twice while still owing the required
            // pack answer. Neither request may send a finish or enter play, and
            // the duplicate request must not cause a second finish later.
            test.feed(id, config_sb::finish_configuration::packet_id, {});
            test.feed(id, config_sb::finish_configuration::packet_id, {});
            expect(test.codec->count(
                       id, config_cb::finish_configuration::packet_id) == 0U);
            expect(test.codec->count(id, play_cb::login::packet_id) == 0U);
            test.ack_configuration(
                id, descriptor.id,
                common::resource_pack_action::successfully_loaded);
            expect(test.codec->count(
                       id, config_cb::finish_configuration::packet_id) == 1U);
            expect(test.codec->count(id, play_cb::login::packet_id) == 1U);
            const auto packets{test.codec->sent(id)};
            const auto finish{std::find_if(
                packets.begin(), packets.end(),
                [](const scripted_codec::packet &entry) {
                    return entry.first ==
                           config_cb::finish_configuration::packet_id;
                })};
            const auto login{std::find_if(
                packets.begin(), packets.end(),
                [](const scripted_codec::packet &entry) {
                    return entry.first == play_cb::login::packet_id;
                })};
            expect(finish != packets.end());
            expect(login != packets.end());
            expect(finish < login);
        };

    "a pack replaced after finish is delivered in play, not after finish"_test =
        [] {
            const auto first{make_pack("Hello")};
            const auto second{make_pack("Changed")};
            expect(first && second);
            if (!first || !second) {
                return;
            }
            auto a{net::resource_pack_descriptor::describe(*first)};
            auto b{net::resource_pack_descriptor::describe(*second)};
            a.url = "https://cdn.test/a.zip";
            b.url = "https://cdn.test/b.zip";
            a.required = true;
            const auto pack_a{net::make_resource_pack_announcement(a)};
            const auto pack_b{net::make_resource_pack_announcement(b)};
            expect(pack_a && pack_b);
            if (!pack_a || !pack_b) {
                return;
            }
            harness test{net::resource_pack_announcement{*pack_a}, true};
            expect(static_cast<bool>(test.running));
            if (!test.running) {
                return;
            }
            const std::uint64_t id{5109};
            test.open(id);
            test.join_configuration(id, 5109);
            test.select_packs(id);
            test.ack_configuration(
                id, a.id, common::resource_pack_action::successfully_loaded);
            expect(test.codec->count(
                       id, config_cb::finish_configuration::packet_id) == 1U);
            // The finish packet has gone out. Replacing the pack now must not
            // emit another configuration packet after it; the client learns
            // about the replacement once it enters play.
            test.running->set_resource_pack(
                net::resource_pack_announcement{*pack_b});
            expect(test.codec->count(
                       id, config_cb::resource_pack_push::packet_id) == 1U);
            expect(test.codec->count(
                       id, config_cb::resource_pack_pop::packet_id) == 0U);
            expect(test.codec->count(
                       id, config_cb::finish_configuration::packet_id) == 1U);
            test.feed(id, config_sb::finish_configuration::packet_id, {});
            expect(test.codec->count(
                       id, play_cb::resource_pack_pop::packet_id) == 1U);
            expect(test.codec->count(
                       id, play_cb::resource_pack_push::packet_id) == 1U);
        };
};

} // namespace
