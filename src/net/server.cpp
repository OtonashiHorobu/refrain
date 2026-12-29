// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/net/server.hpp>

#include <refrain/contracts/services/hooks.hpp>
#include <refrain/core/event.hpp>
#include <refrain/core/log.hpp>
#include <refrain/core/time.hpp>
#include <refrain/data/nbt.hpp>
#include <refrain/data/resource_location.hpp>
#include <refrain/net/auth.hpp>
#include <refrain/net/base.hpp>
#include <refrain/net/crypto.hpp>
#include <refrain/net/frame.hpp>
#include <refrain/net/primitives.hpp>
#include <refrain/net/protocol_current.hpp>
#include <refrain/net/rate_limit.hpp>
#include <refrain/net/registry.hpp>
#include <refrain/net/resource_pack.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace {

constexpr refrain::log::logger log_net{"net"};

} // namespace

namespace refrain::net {
namespace {

namespace handshake_sb = ::refrain::protocol::current::handshake::serverbound;
namespace status_sb = ::refrain::protocol::current::status::serverbound;
namespace login_cb = ::refrain::protocol::current::login::clientbound;
namespace login_sb = ::refrain::protocol::current::login::serverbound;
namespace config_cb = ::refrain::protocol::current::configuration::clientbound;
namespace config_sb = ::refrain::protocol::current::configuration::serverbound;
namespace play_cb = ::refrain::protocol::current::play::clientbound;
namespace play_sb = ::refrain::protocol::current::play::serverbound;

/// Packets whose payload contains NBT keep hand-written codecs; only their
/// protocol ids are shared with the schema-generated packet table.

/// Teleport id of the login position packet. Zero is never issued.
constexpr std::uint32_t initial_teleport_id{1U};

[[nodiscard]] auto overworld() -> const data::resource_location & {
    static const auto location{
        *data::resource_location::parse("minecraft:overworld")};
    return location;
}

[[nodiscard]] auto brand_channel() -> const data::resource_location & {
    static const auto location{
        *data::resource_location::parse("minecraft:brand")};
    return location;
}

[[nodiscard]] auto vanilla_feature() -> const data::resource_location & {
    static const auto location{
        *data::resource_location::parse("minecraft:vanilla")};
    return location;
}

[[nodiscard]] auto valid_name(std::string_view name) noexcept -> bool {
    if (name.size() < 3 || name.size() > 16) {
        return false;
    }
    for (const char character : name) {
        const bool valid = (character >= 'A' && character <= 'Z') ||
                           (character >= 'a' && character <= 'z') ||
                           (character >= '0' && character <= '9') ||
                           character == '_';
        if (!valid) {
            return false;
        }
    }
    return true;
}

/// Vanilla's fallback ceiling for the payload of one `custom_payload`, by
/// direction: the bytes after the channel identifier. A registered payload
/// channel may define its own ceiling, but the server registers no payload
/// codec, so every channel it reads is a fallback.
inline constexpr std::size_t clientbound_custom_payload_limit{1U << 20U};
inline constexpr std::size_t serverbound_custom_payload_limit{32'767U};

/// True when the rest of a `custom_payload` body fits `limit` after its
/// channel identifier. The probe reader is a copy, so the caller still
/// decodes the packet from the original reader; this check runs first and
/// keeps the generated decoder from copying an oversized payload.
[[nodiscard]] auto custom_payload_fits(reader probe, std::size_t limit)
    -> bool {
    auto channel{probe.read_identifier()};
    if (!channel) {
        return false;
    }
    return probe.remaining() <= limit;
}

[[nodiscard]] auto brand_payload() -> std::vector<std::byte> {
    constexpr std::string_view name{"refrain"};
    std::vector<std::byte> bytes;
    writer out{bytes};
    out.write_varint(static_cast<std::uint32_t>(name.size()));
    out.write_bytes(std::as_bytes(std::span{name}));
    return bytes;
}

} // namespace

/// Concrete network settings resolved from the `network` namespace view at
/// startup. The store remains the source of truth; this snapshot keeps the I/O
/// threads independent of it.
struct server_settings {
    endpoint bind{};
    status_info status{};
    int compression_threshold{256};
    std::int32_t view_distance{10};
    std::int32_t simulation_distance{10};
    bool online_mode{false};
    double spawn_x{0.0};
    double spawn_y{64.0};
    double spawn_z{0.0};
    std::int64_t seed{0};
    std::string registry_catalog_path{};
    std::shared_ptr<const std::vector<std::vector<std::byte>>> spawn_chunks{};
    std::function<bool(std::uint64_t, std::int32_t, std::int32_t, std::int32_t)>
        place_block{};
    std::string session_server{"https://sessionserver.mojang.com"};
    std::int32_t auth_timeout_ms{5000};
    /// Play packets per second one connection may submit. The default is
    /// deliberately non-zero: a single connection that floods the shared I/O
    /// thread is bounded even before the queue budgets come into play.
    std::int32_t rate_limit{500};
    std::int32_t idle_timeout_seconds{0};
    /// Open connection ceiling. Zero means unlimited (only a test embedding
    /// configures that); the host default is `status.max_players` plus
    /// `connection_margin`.
    std::size_t max_connections{0};
    /// Deadline for a connection to leave the pre-play states (handshake,
    /// status, login, configuration). A peer that never finishes login is
    /// closed when it passes.
    std::int64_t login_timeout_ns{30'000'000'000LL};
    /// Bytes one connection may have buffered in a pre-play frame decoder.
    /// Handshake, status and login packets are a few hundred bytes, so the
    /// bound is far below the frame ceiling and keeps a trickling peer cheap.
    std::size_t pre_play_buffer_bytes{64U * 1024U};
    /// Play packets one connection may have queued for the simulation thread.
    std::size_t max_inbound_packets{256};
    /// Bytes one connection may have queued for the simulation thread.
    std::size_t max_inbound_bytes{1024U * 1024U};
    /// Play packets all connections may have queued together.
    std::size_t max_inbound_packets_total{8192};
    /// Bytes all connections may have queued together.
    std::size_t max_inbound_bytes_total{8U * 1024U * 1024U};
    /// Outstanding connection-scoped async tasks one connection may own.
    std::size_t max_connection_tasks{64};
    /// Buffered bytes connection-scoped async tasks may reserve together.
    std::size_t max_connection_task_bytes{1024U * 1024U};
    /// Grace window for draining a connection's task group on close or erase.
    std::int64_t connection_task_drain_ms{1000};
    /// Extra connection slots above `status.max_players` for the status list,
    /// reconnects and the login burst.
    static constexpr std::size_t connection_margin{8};
};

struct server::impl {
    struct connection_state_data {
        connection_state state{connection_state::handshake};
        std::int32_t protocol{0};
        std::string handshake_host{};
        std::uint16_t handshake_port{0};
        std::string name{};
        uuid profile{};
        uuid session{};
        game_mode mode{game_mode::creative};
        bool login_started{false};
        bool login_finished{false};
        bool status_requested{false};
        bool leave_reported{false};
        std::int64_t keepalive_sent_ms{0};
        std::int64_t keepalive_challenge{0};
        bool keepalive_pending{false};
        double x{0.0};
        double y{0.0};
        double z{0.0};
        float yaw{0.0F};
        float pitch{0.0F};
        bool on_ground{false};
        bool awaiting_teleport{true};
        /// Id of the last position the server sent. Only the
        /// `accept_teleportation` that echoes it completes the handshake.
        std::uint32_t teleport_id{initial_teleport_id};
        /// Keys the client last reported; kept for the connection's flight
        /// validation and diagnostics.
        std::uint8_t last_input{0};
        bool client_loaded{false};
        bool knows_core_pack{false};
        /// True once the complete registry synchronisation has been handed to
        /// the codec. It flips only after the last registry packet is sent,
        /// under the connection mutex, so no configuration resource-pack
        /// push or finish packet can precede or interleave the registries.
        bool registries_transmitted{false};
        /// Descriptor of the resource pack last pushed to this connection,
        /// empty while none is delivered. Keeping the pushed descriptor rather
        /// than only an identifier lets the acknowledgement path judge the
        /// client's answer against the pack the client actually received, which
        /// can differ from the server's current one after a mid-session reload.
        std::optional<resource_pack_descriptor> delivered_pack{};
        /// True once the client gave a terminal answer for `delivered_pack`.
        /// A required pack holds the configuration phase at its finish packet
        /// until this is set; the pre-play deadline bounds that wait, so a peer
        /// that never answers cannot hold a slot forever. A non-required pack
        /// is never waited on, because the reference client does not
        /// acknowledge server packs when pack loading is switched off and
        /// gating on it would stall every join.
        bool pack_acknowledged{false};
        /// True when the server has sent its configuration finish packet to
        /// this connection. It is withheld while a required pack is unanswered,
        /// which is the order the reference server uses: the finish packet is
        /// emitted by a configuration task that runs only after the pack task
        /// completed, so a client never has the chance to finish first.
        bool pack_finish_sent{false};
        /// True when the client sent its configuration finish while a required
        /// pack was still unanswered. A conforming client cannot do that, so
        /// this only records the early finish a peer may still send: the
        /// transition completes as soon as the answer arrives rather than
        /// waiting for a retry that may never come.
        bool pack_finish_requested{false};
        /// True after the play login burst has been sent. A play-state pack
        /// push waits for this flag so the login packet always precedes it.
        bool play_login_sent{false};
        std::uint32_t held_slot{0};
        /// Challenge sent in `login_hello`; zeroized when it is taken for the
        /// comparison and when the connection dies.
        secret_buffer verify_token{};
        bool online_pending{false};
        token_bucket limiter{};
        std::int64_t last_packet_ns{0};
        /// Monotonic time the transport accepted this connection, used by the
        /// pre-play deadline.
        std::int64_t opened_ns{0};
        /// Estimated bytes the frame decoder still buffers in a pre-play
        /// state. Fed bytes are added and decoded bodies are subtracted, so
        /// the value is an upper bound (framing overhead is never subtracted).
        std::size_t pre_play_buffered{0};
        /// Play packets this connection queued for the simulation thread but
        /// that the tick loop has not drained yet.
        std::size_t inbound_pending_packets{0};
        std::size_t inbound_pending_bytes{0};
        /// Transport-level peer address, empty when the transport does not
        /// expose one. Used for diagnostics and login attempt throttling.
        std::string peer_address{};
    };

    /// One live client connection and its write lock.
    ///
    /// `mutex` guards `data` and is the only lock a connection ever needs;
    /// `closed` is atomic so a sender can reject a closed connection without
    /// waiting for the state lock. Two packets for one connection are appended
    /// to the protocol codec in the order the callers acquired `mutex`, so a
    /// caller that sends sequentially keeps its wire order.
    ///
    /// Lock order (strict): `mutex` may be held while calling the protocol
    /// codec, which takes the codec's own internal mutex. Nothing takes a
    /// connection mutex while holding the codec mutex, no path holds two
    /// connection mutexes at once, and the table's shard mutex is never held
    /// while a connection mutex is acquired. The retire step queues the leave
    /// and publishes `closed` together under `mutex` while the entry is still
    /// in the table; a sender that already owns `mutex` completes at most one
    /// packet, and no path holds `mutex` while waiting for close. Removing the
    /// table entry releases the protocol session under `mutex` after the shard
    /// lock has been released.
    struct connection {
        mutable std::mutex mutex{};
        std::atomic<bool> closed{false};
        connection_state_data data{};
        /// Bounded async work owned by this connection. Configured on open,
        /// stopped and retired when the connection leaves the table.
        montage::task_group tasks{};
    };

    struct live_connection {
        std::uint64_t id{0};
        std::shared_ptr<connection> handle{};
    };

    struct pending_duplicate_close {
        std::uint64_t id{0};
        std::shared_ptr<connection> live{};
        connection_state state{connection_state::handshake};
    };

    /// The id-to-connection table is sharded so a lookup contends only with
    /// the connections that hash to the same shard. Membership changes are
    /// rare compared with sends and lookups; the shard lock covers the map
    /// only, never a connection's state or a call into the codec.
    ///
    /// A table entry owns the protocol session for its id. Removing the entry
    /// is the one step that releases the session, and only the caller that
    /// removed it does: an abrupt drop, a server-initiated close, a decode
    /// failure, a timeout and shutdown all leave the table through
    /// `erase_connection`. The release runs after the shard lock is released.
    static constexpr std::size_t connection_shard_count{64};
    struct connection_shard {
        mutable std::mutex mutex{};
        std::unordered_map<std::uint64_t, std::shared_ptr<connection>>
            entries{};
    };
    std::array<connection_shard, connection_shard_count> connection_table{};

    [[nodiscard]] static constexpr auto shard_for(std::uint64_t id) noexcept
        -> std::size_t {
        return static_cast<std::size_t>(id) % connection_shard_count;
    }
    [[nodiscard]] auto find_connection(std::uint64_t id) const
        -> std::shared_ptr<connection>;
    void insert_connection(std::uint64_t id, std::shared_ptr<connection> live);
    /// Remove one connection from the table. Returns true for the single
    /// caller that removed it; that caller releases the protocol session after
    /// the shard lock is dropped. Every other remover finds no entry and
    /// releases nothing.
    [[nodiscard]] auto erase_connection(std::uint64_t id) -> bool;
    /// Remove one connection from the table without stopping its task group.
    /// The caller owns the returned handle and must pass it to
    /// `release_connection`.
    [[nodiscard]] auto detach_connection(std::uint64_t id)
        -> std::shared_ptr<connection>;
    /// Stop the connection's task group and release its protocol session.
    void release_connection(std::uint64_t id,
                            const std::shared_ptr<connection> &live);
    /// Copy every table entry in ascending id order. The shard locks are
    /// released before sorting or inspecting a connection, and a caller that
    /// keeps a `shared_ptr` stays valid after the connection leaves the table.
    [[nodiscard]] auto connection_snapshot() const
        -> std::vector<live_connection>;
    /// Ids of connections in play, in ascending id order.
    [[nodiscard]] auto playing_connections() const
        -> std::vector<std::uint64_t>;
    [[nodiscard]] auto playing_count() const -> std::int32_t;
    /// True when `payload` (channel identifier and data) obeys the direction
    /// ceiling of the `custom_payload` packet id that is valid in `state`.
    [[nodiscard]] static auto
    outbound_packet_fits(connection_state state, std::uint16_t packet_id,
                         std::span<const std::byte> payload) -> bool;

    /// Run `read` against one connection's state while holding its mutex.
    /// Returns false when the connection is gone or closed. `read` must not
    /// send, close, take a hook or look up another connection: those acquire
    /// the same lock or wait for another one.
    template <typename Reader>
    [[nodiscard]] auto with_connection(std::uint64_t id, Reader read) -> bool {
        const auto live{find_connection(id)};
        if (!live || live->closed.load(std::memory_order_acquire)) {
            return false;
        }
        const std::lock_guard lock{live->mutex};
        if (live->closed.load(std::memory_order_relaxed)) {
            return false;
        }
        read(live->data);
        return true;
    }

    server_settings config{};
    /// Monotonic nanoseconds for packet timestamps, keepalive scheduling and
    /// the idle check. `server::start` installs the configured source before
    /// the transport can open a connection, so every timing path measures the
    /// same clock; a test replaces it to advance time without sleeping.
    std::function<std::int64_t()> now_source{};

    [[nodiscard]] auto now_ns() const -> std::int64_t { return now_source(); }

    server_policy policy{};
    mutable std::mutex policy_mutex{};
    join_state_provider join_state{};
    command_bridge commands{};
    status_provider status_hook{};
    tab_provider tab_hook{};
    tab_encoder tab_encoder_hook{};
    player_event player_join_hook{};
    player_event player_leave_hook{};
    movement_handler movement_hook{};
    player_input_handler input_hook{};
    flight_handler flight_hook{};
    teleport_confirm_handler teleport_confirm_hook{};
    teleport_confirmation_mode teleport_confirmation{
        teleport_confirmation_mode::vanilla};
    held_slot_handler held_slot_hook{};
    break_action_handler start_destroy_block_hook{};
    break_action_handler stop_destroy_block_hook{};
    break_action_handler abort_destroy_block_hook{};
    attack_handler attack_hook{};
    animation_handler animation_hook{};
    player_event play_ready_hook{};
    respawn_handler respawn_hook{};
    std::function<bool(std::uint64_t)> respawn_request_hook{};
    std::function<void(const view_distance_event &)> view_distance_hook{};
    refrain::core::events::typed_bus *hook_events{nullptr};
    transport_factory make_transport{};
    std::shared_ptr<protocol_codec> protocol{};
    std::mutex command_cache_mutex{};
    std::shared_ptr<const command_tree> cached_tree{};
    std::shared_ptr<const std::vector<std::byte>> cached_commands{};
    session_verifier verify_session{};
    std::unique_ptr<transport> socket{};
    std::optional<rsa_keypair> server_key{};
    std::unique_ptr<http_transport> http{};
    std::unique_ptr<auth_service> auth{};
    std::optional<registry_catalog> catalog{};
    mutable std::mutex world_state_mutex{};
    world_state_snapshot world_state{};
    std::vector<std::vector<std::byte>> configuration_packets{};
    std::vector<std::vector<std::byte>> configuration_registries{};
    std::vector<std::byte> finish_packet{};
    /// The resource-pack announcement currently delivered, empty when no pack
    /// is published. Every connection receives whichever encoded copy matches
    /// its protocol state, so the push is built once per composition rather
    /// than per connection.
    ///
    /// Held as an immutable snapshot because the announcement is replaced from
    /// the simulation thread while connections read it from the I/O thread. A
    /// read that observes an older snapshot sends a pack the next change
    /// replaces; the per-connection record decides the pop, so no client is
    /// left holding a pack the server has already withdrawn.
    std::atomic<std::shared_ptr<const resource_pack_announcement>>
        announcement_{};
    std::atomic<bool> stopped{false};
    struct queued_packet {
        std::uint64_t connection{0};
        std::vector<std::byte> body{};
    };
    std::mutex inbound_mutex{};
    std::deque<queued_packet> inbound{};
    /// Connection lifecycle observed on an I/O thread, delivered by `tick()`.
    /// The identity strings are owned because the caller's copy dies before
    /// delivery. Lock order: a connection mutex may be held while pushing an
    /// event, and the queue mutex is never held while a callback runs.
    enum class lifecycle_kind : std::uint8_t { join, leave, ready };
    struct queued_lifecycle {
        lifecycle_kind kind{lifecycle_kind::join};
        std::uint64_t connection{0};
        uuid id{};
        std::string name{};
        std::string world{};
    };
    std::mutex lifecycle_mutex{};
    std::deque<queued_lifecycle> lifecycle_events{};
    std::mutex click_mutex{};
    std::vector<container_click_event> container_clicks{};
    std::vector<container_close_event> container_closes{};
    std::vector<creative_slot_event> creative_slots{};
    std::atomic<std::uint64_t> packets_in{0};
    std::atomic<std::uint64_t> packets_out{0};
    std::atomic<std::uint64_t> bytes_in{0};
    std::atomic<std::uint64_t> bytes_out{0};
    std::thread keepalive_thread{};
    /// Play packets queued for the tick loop but not drained yet. Guarded by
    /// `inbound_mutex` together with `inbound`; the per-connection share lives
    /// in `connection_state_data`.
    std::size_t inbound_queued_packets{0};
    std::size_t inbound_queued_bytes{0};
    /// Open connections. The accept path checks this counter instead of the
    /// table, which would be a linear walk under the shard locks.
    std::atomic<std::size_t> live_connections{0};
    /// Online-mode session verification. The I/O thread only decrypts and
    /// enqueues; a bounded pool performs the blocking session-server request
    /// and posts the outcome back to the connection, so one slow login cannot
    /// stall every other connection.
    static constexpr std::size_t auth_queue_limit{64};
    static constexpr std::size_t auth_worker_count{2};
    struct auth_job {
        std::uint64_t connection{0};
        std::string name{};
        std::string server_hash{};
        std::string remote_ip{};
    };
    std::mutex auth_mutex{};
    std::condition_variable auth_cv{};
    std::deque<auth_job> auth_jobs{};
    std::vector<std::thread> auth_threads{};
    bool auth_stopping{false};
    /// Per-address login attempt window. A peer that triggers more than
    /// `login_attempt_limit` encrypted login attempts inside
    /// `login_attempt_window_ns` is refused before its request reaches the
    /// session verifier, which bounds the amplification one address can cause.
    static constexpr std::uint32_t login_attempt_limit{8};
    static constexpr std::int64_t login_attempt_window_ns{60'000'000'000LL};
    /// Upper bound on tracked source addresses; expired windows are pruned
    /// before a new address is inserted.
    static constexpr std::size_t login_attempt_tracker_limit{4096};
    struct login_attempt_window {
        std::int64_t window_start_ns{0};
        std::uint32_t attempts{0};
    };
    std::mutex login_attempt_mutex{};
    std::map<std::string, login_attempt_window> login_attempts{};
    /// Serialises a login completion from its duplicate decision through the
    /// transition past the kick point. Held outside every shard and connection
    /// mutex so two completions of one identity cannot each close the other and
    /// leave neither in play.
    std::mutex duplicate_login_mutex{};
    /// Serialises the player-limit check with the transition into play so
    /// concurrent login completions and configuration finishes cannot both
    /// observe a free slot. Held before every shard, connection and codec
    /// mutex; a disconnect publishes `closed` before its teardown, so a freed
    /// slot is visible to the next check immediately.
    std::mutex player_limit_mutex{};

    struct retire_record {
        std::string name{};
        connection_state state{connection_state::handshake};
        bool claimed{false};
    };
    /// Retire a connection that is still present in the table: queue its leave
    /// while the session still occupies its play slot, then publish `closed`.
    /// The order makes a waiting configuration finish enqueue its join after
    /// the leave, never before it. Runs under the connection mutex.
    [[nodiscard]] auto
    retire_connection(const std::shared_ptr<connection> &live, std::uint64_t id)
        -> retire_record;

    [[nodiscard]] auto start() -> status;
    void stop();
    void on_open(std::uint64_t id);
    void on_data(std::uint64_t id, std::span<const std::byte> bytes);
    void on_close(std::uint64_t id, std::string_view reason);
    void tick();
    void sweep_timeouts();
    void start_auth_workers();
    void stop_auth_workers();
    void auth_worker_loop();
    [[nodiscard]] auto enqueue_auth(std::uint64_t id, std::string name,
                                    std::string server_hash,
                                    std::string remote_ip) -> bool;
    void finish_auth(std::uint64_t id, result<session_profile> verified);
    void apply_auth_result(std::uint64_t id, session_profile profile);
    [[nodiscard]] auto submit_connection_task(
        std::uint64_t connection_id,
        std::function<montage::task(montage::task_context &)> work,
        std::function<void(refrain::status)> completion,
        std::size_t buffered_bytes) -> refrain::status;
    /// False once `address` used its login attempt budget for the window.
    [[nodiscard]] auto register_login_attempt(std::string_view address) -> bool;
    void enqueue_lifecycle(lifecycle_kind kind, std::uint64_t connection_id,
                           uuid id, std::string_view name,
                           std::string_view world);
    void deliver_lifecycle(const queued_lifecycle &event);
    /// Move at most `join_limit` join events and the leave/ready events that
    /// precede them to the simulation thread and deliver them.
    void drain_lifecycle(std::size_t join_limit);
    void handle(std::uint64_t id, std::span<const std::byte> body);
    void handle_play(std::uint64_t id, std::span<const std::byte> body);
    /// Play packet families, dispatched in packet-id order. Each handler
    /// returns true when it matched the id and handled the packet, including
    /// reject paths, so unknown ids reach `handle_play_parse_only`.
    [[nodiscard]] auto handle_play_movement(std::uint64_t id,
                                            std::uint32_t packet_id, reader &in)
        -> bool;
    [[nodiscard]] auto handle_play_blocks(std::uint64_t id,
                                          std::uint32_t packet_id, reader &in)
        -> bool;
    [[nodiscard]] auto handle_play_chat_and_commands(std::uint64_t id,
                                                     std::uint32_t packet_id,
                                                     reader &in) -> bool;
    [[nodiscard]] auto handle_play_client_state(std::uint64_t id,
                                                std::uint32_t packet_id,
                                                reader &in) -> bool;
    [[nodiscard]] auto handle_play_controls_and_combat(std::uint64_t id,
                                                       std::uint32_t packet_id,
                                                       reader &in) -> bool;
    [[nodiscard]] auto handle_play_parse_only(std::uint64_t id,
                                              std::uint32_t packet_id,
                                              reader &in) -> bool;
    void send(std::uint64_t id, std::uint16_t packet_id,
              std::span<const std::byte> payload);
    /// Send a body that still carries its VarInt packet id.
    void send(std::uint64_t id, std::span<const std::byte> packet);
    /// Send one already encoded body (packet id included) with the connection
    /// mutex already held. Callers use it when several codec operations on the
    /// same connection must not interleave with an I/O thread delivery, e.g.
    /// switching compression on before sending the first compressed packet.
    void send_locked(connection &live, std::uint64_t id,
                     std::span<const std::byte> body);
    /// Send a body that still carries its VarInt packet id to many
    /// connections, encoding the frame once.
    void send_many(std::span<const std::uint64_t> ids,
                   std::span<const std::byte> packet);
    void close(std::uint64_t id);
    void reject(std::uint64_t id, std::string_view reason);
    /// Disconnect one login connection. The reason is a message so a client
    /// shows it in the recipient's language; the login phase carries the reason
    /// as a JSON component rather than network NBT.
    void send_login_disconnect(std::uint64_t id, const player_message &reason);
    /// Disconnect one play connection with a clientbound play `disconnect`.
    void send_play_disconnect(std::uint64_t id, const player_message &reason);
    /// Detach every other connection that owns `profile` or `name` and mark it
    /// closed. The caller must hold `duplicate_login_mutex`; the returned
    /// handles are retired after that mutex is released so a completion
    /// callback never drains another connection under the login lock.
    [[nodiscard]] auto detach_duplicate_sessions(std::uint64_t id, uuid profile,
                                                 std::string_view name)
        -> std::vector<pending_duplicate_close>;
    /// Send the state-appropriate duplicate-login disconnect and release each
    /// detached duplicate connection. Must run without `duplicate_login_mutex`.
    /// Disconnect encoding or logging failures never skip session release.
    void
    finish_duplicate_sessions(std::vector<pending_duplicate_close> duplicates,
                              std::string_view name) noexcept;
    void send_login_hello(std::uint64_t id);
    /// Complete one login and publish its identity. `duplicate_login_mutex`
    /// stays held across duplicate selection, detaching the displaced sessions
    /// and the `login_finished` send; the detached sessions are kicked and
    /// retired after the mutex is released.
    void complete_login(std::uint64_t id);
    void handle_login_key(std::uint64_t id, reader &in);
    void send_configuration(std::uint64_t id);
    void send_configuration_registries(std::uint64_t id);
    /// Apply the current announcement to one connection while its mutex is
    /// already held. In configuration a pack is delivered only after the
    /// complete registry synchronisation has been transmitted and before the
    /// finish packet; in play it waits until the login burst has been sent, so
    /// a play-state push can never precede the login packet or interleave the
    /// registry data.
    void deliver_pack_locked(connection &live, std::uint64_t id,
                             connection_state_data &data);
    /// Send the resource-pack change to one connection: withdraw the pack it
    /// holds when that pack is not the announcement now delivered, then push
    /// the current announcement. Both bodies are chosen under the connection
    /// mutex, so a concurrent state change cannot pair a play-phase body with a
    /// configuration-phase record. Does nothing for a connection that has not
    /// reached configuration.
    void deliver_pack(std::uint64_t id);
    /// True while one connection must answer a required pack before its
    /// configuration phase may finish.
    [[nodiscard]] static auto pack_wait_open(const connection_state_data &data)
        -> bool;
    /// Let one connection past the point its required-pack wait held it: send
    /// the withheld finish packet, or complete the transition when the client
    /// already asked to finish. No-op while the wait is still open, once the
    /// finish packet has gone out, or outside the configuration state.
    void advance_pack_wait(std::uint64_t id);
    /// Send the configuration finish packet and record it as delivered. The
    /// record lets a required-pack wait that ends later know the client has
    /// already been told to finish. Returns true when the finish packet is
    /// delivered (now or earlier) and false when it is still withheld.
    [[nodiscard]] auto send_configuration_finish(std::uint64_t id) -> bool;
    /// Move one connection from configuration into play: transition its codec,
    /// publish the play state, queue the join event and send the login packets.
    /// `late_completion` marks the path taken from a resource-pack answer after
    /// the client already asked to finish, where a codec that has left
    /// configuration means a peer sent a second finish, not a protocol error.
    void complete_configuration(std::uint64_t id, bool late_completion);
    /// Apply one resource-pack acknowledgement: release the required-pack wait,
    /// or drop the connection when it declined a pack the server requires.
    void handle_pack_ack(std::uint64_t id, const resource_pack_ack &ack);
    /// Replace or withdraw the delivered announcement and update every
    /// connection that already received a pack.
    void set_pack(std::optional<resource_pack_announcement> next);
    void send_play_login(std::uint64_t id);
    /// Gameplay id of `minecraft:overworld` in the `world_clock` registry.
    [[nodiscard]] auto overworld_clock_id() const -> std::uint32_t;
    [[nodiscard]] auto world_state_copy() const -> world_state_snapshot;
    /// Encode the current world clock body; empty when the clock is unknown.
    [[nodiscard]] auto encode_world_time_body() const -> std::vector<std::byte>;
    void send_commands(std::uint64_t id);
    void deliver_movement(const movement_event &event);
    void deliver_teleport(const teleport_confirm_event &event);
    void send_tab_list(std::uint64_t id);
    void set_game_mode(std::uint64_t id, game_mode mode);
    void teleport_player(std::uint64_t id, double x, double y, double z,
                         float yaw, float pitch);
    void send_player_health(std::uint64_t id, float health, std::int32_t food,
                            float saturation);
    void send_player_experience(std::uint64_t id, float progress,
                                std::int32_t level, std::int32_t total);
    void send_player_combat_kill(std::uint64_t id, std::int32_t entity_id,
                                 const player_message &message);
    void send_entity_event(std::uint64_t id, std::int32_t entity_id,
                           std::uint8_t event);
    void send_block_destroy_stage(std::uint64_t id, std::int32_t entity_id,
                                  std::int32_t x, std::int32_t y,
                                  std::int32_t z, std::int32_t stage);
    void send_system_chat(std::uint64_t id, const player_message &message);
    void execute_chat_command(std::uint64_t id, std::string_view command);
    void broadcast_system_chat(const player_message &message);
    void send_initial_chunks(std::uint64_t id);
    void send_keepalive(std::uint64_t id);
    void keepalive_loop();
    [[nodiscard]] auto build_configuration() -> status;

    template <typename Packet, typename Decoder>
    void parse_only(std::uint64_t id, reader &in, Decoder decode) {
        Packet packet{};
        if (auto decoded{decode(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
        }
    }

    template <typename Packet, typename Encoder>
    void send_packet(std::uint64_t id, std::uint16_t packet_id,
                     const Packet &packet, Encoder encode) {
        auto body{encode_packet(packet_id, packet, encode)};
        if (!body) {
            log_net.error("failed to encode packet {} for connection {}: {}",
                          packet_id, id, body.error().message);
            close(id);
            return;
        }
        // The id is already known; skip the varint prefix instead of parsing
        // it back out of the body that was just encoded.
        send(id, packet_id,
             std::span<const std::byte>{*body}.subspan(varint_size(packet_id)));
    }
};

auto server::impl::find_connection(std::uint64_t id) const
    -> std::shared_ptr<connection> {
    const auto &shard{connection_table[shard_for(id)]};
    const std::lock_guard lock{shard.mutex};
    const auto found{shard.entries.find(id)};
    if (found == shard.entries.end()) {
        return {};
    }
    return found->second;
}

void server::impl::insert_connection(std::uint64_t id,
                                     std::shared_ptr<connection> live) {
    auto &shard{connection_table[shard_for(id)]};
    const std::lock_guard lock{shard.mutex};
    shard.entries.insert_or_assign(id, std::move(live));
}

auto server::impl::detach_connection(std::uint64_t id)
    -> std::shared_ptr<connection> {
    auto &shard{connection_table[shard_for(id)]};
    std::shared_ptr<connection> live{};
    {
        const std::lock_guard lock{shard.mutex};
        const auto found{shard.entries.find(id)};
        if (found == shard.entries.end()) {
            return {};
        }
        live = found->second;
        shard.entries.erase(found);
    }
    live_connections.fetch_sub(1, std::memory_order_relaxed);
    return live;
}

void server::impl::release_connection(std::uint64_t id,
                                      const std::shared_ptr<connection> &live) {
    if (!live) {
        return;
    }
    // Cancel, drain and retire connection-scoped async work before effects or
    // session state are released. Task completion callbacks of retired work are
    // discarded by the group and cannot run after stop returns.
    if (auto task_report{live->tasks.stop()}; !task_report.drained) {
        log_net.warn(
            "connection {} task group did not drain within {}ms, {} {} "
            "outstanding at deadline",
            id, config.connection_task_drain_ms, task_report.outstanding,
            task_report.outstanding == 1 ? "task" : "tasks");
    }
    if (protocol) {
        // A send on this connection may still be writing bytes the codec owns:
        // `take_outbound` hands out a span into codec storage. Hold the
        // connection mutex so the release cannot free a buffer under an
        // in-flight send, which is the same order as the send path (connection
        // mutex, then the codec).
        const std::lock_guard lock{live->mutex};
        protocol->close_connection(id);
    }
}

auto server::impl::erase_connection(std::uint64_t id) -> bool {
    auto live{detach_connection(id)};
    if (!live) {
        return false;
    }
    // The entry was in the table, so this call owns the removal and is the only
    // one that releases the session. Closing twice, or a transport callback
    // that arrives after a local close, finds no entry and is a no-op.
    release_connection(id, live);
    return true;
}

auto server::impl::retire_connection(const std::shared_ptr<connection> &live,
                                     std::uint64_t id) -> retire_record {
    const std::lock_guard lock{live->mutex};
    if (live->closed.load(std::memory_order_relaxed)) {
        return {};
    }
    auto &data{live->data};
    if (data.state == connection_state::play && !data.name.empty() &&
        !data.leave_reported) {
        data.leave_reported = true;
        enqueue_lifecycle(lifecycle_kind::leave, id, data.profile, data.name,
                          {});
    }
    live->closed.store(true, std::memory_order_release);
    return retire_record{
        .name = data.name, .state = data.state, .claimed = true};
}

auto server::impl::connection_snapshot() const -> std::vector<live_connection> {
    std::vector<live_connection> snapshot;
    for (const auto &shard : connection_table) {
        const std::lock_guard lock{shard.mutex};
        snapshot.reserve(snapshot.size() + shard.entries.size());
        for (const auto &[id, live] : shard.entries) {
            snapshot.push_back(live_connection{.id = id, .handle = live});
        }
    }
    // Shard and unordered_map order depend on the hash distribution, so
    // sorting after all shard locks are released keeps packet emission and
    // state sweeps independent of insertion and bucket order.
    std::ranges::sort(snapshot, {}, &live_connection::id);
    return snapshot;
}

auto server::impl::playing_connections() const -> std::vector<std::uint64_t> {
    std::vector<std::uint64_t> ids;
    for (const auto &entry : connection_snapshot()) {
        if (entry.handle->closed.load(std::memory_order_acquire)) {
            continue;
        }
        const std::lock_guard lock{entry.handle->mutex};
        if (entry.handle->data.state == connection_state::play) {
            ids.push_back(entry.id);
        }
    }
    return ids;
}

auto server::impl::playing_count() const -> std::int32_t {
    std::int32_t online{0};
    for (const auto &entry : connection_snapshot()) {
        if (entry.handle->closed.load(std::memory_order_acquire)) {
            continue;
        }
        const std::lock_guard lock{entry.handle->mutex};
        if (entry.handle->data.state == connection_state::play) {
            ++online;
        }
    }
    return online;
}

auto server::impl::outbound_packet_fits(connection_state state,
                                        std::uint16_t packet_id,
                                        std::span<const std::byte> payload)
    -> bool {
    const bool custom_payload =
        (state == connection_state::configuration &&
         packet_id == config_cb::custom_payload::packet_id) ||
        (state == connection_state::play &&
         packet_id == play_cb::custom_payload::packet_id);
    if (!custom_payload) {
        return true;
    }
    return custom_payload_fits(reader{payload},
                               clientbound_custom_payload_limit);
}

auto server::impl::start() -> status {
    if (config.online_mode && !server_key.has_value()) {
        return std::unexpected{
            make_error(error_code::not_initialized,
                       "online mode needs a session keypair")};
    }
    if (config.online_mode && !verify_session) {
        auto transport{make_curl_transport()};
        if (!transport) {
            return std::unexpected{std::move(transport.error())};
        }
        http = std::move(*transport);
        auth_options options{};
        options.session_server = config.session_server;
        options.timeout = std::chrono::milliseconds{config.auth_timeout_ms};
        auth = std::make_unique<auth_service>(*http, options);
    }
    if (!config.registry_catalog_path.empty()) {
        auto loaded{registry_catalog::load(config.registry_catalog_path)};
        if (!loaded) {
            return std::unexpected{std::move(loaded.error())};
        }
        catalog = std::move(*loaded);
    }
    if (auto built{build_configuration()}; !built) {
        return built;
    }
    transport_handler handler{
        .on_open = [this](std::uint64_t id) { on_open(id); },
        .on_data =
            [this](std::uint64_t id, std::span<const std::byte> bytes) {
                on_data(id, bytes);
            },
        .on_close = [this](std::uint64_t id,
                           std::string_view reason) { on_close(id, reason); },
        .on_error = [](std::string_view) {},
    };
    auto opened{make_transport ? make_transport(std::move(handler), 1)
                               : transport::open(std::move(handler), 1)};
    if (!opened) {
        return std::unexpected{std::move(opened.error())};
    }
    socket = std::move(*opened);
    // Both layers enforce the ceiling: the transport refuses the accept before
    // a session exists, and `on_open` refuses a connection that a custom
    // transport admitted anyway.
    socket->set_connection_limit(config.max_connections);
    if (auto listening{socket->listen(config.bind)}; !listening) {
        return listening;
    }
    if (config.online_mode) {
        start_auth_workers();
    }
    keepalive_thread = std::thread{[this] {
        log::set_thread_name("net-keepalive");
        keepalive_loop();
    }};
    return status_ok();
}

void server::impl::stop() {
    if (!stopped.exchange(true)) {
        // Verification workers run the blocking session request. Stop them
        // before the transport and the connection table go away, so a result
        // that arrives during shutdown either sees `stopped` and drops or
        // completes against the still-live socket.
        stop_auth_workers();
        if (keepalive_thread.joinable()) {
            keepalive_thread.join();
        }
        if (socket) {
            // Stop transport callbacks and join the I/O threads, but keep the
            // transport object alive until every connection task group has
            // drained: an accepted completion can still send through it while
            // retirement is being published.
            socket->stop();
        }
        // A transport that stops before it reports a close leaves its entries
        // in the table. Removing them here releases those sessions through the
        // same step an abrupt drop uses.
        for (const auto &entry : connection_snapshot()) {
            static_cast<void>(erase_connection(entry.id));
        }
        // No connection task remains after every group has stopped, so the
        // transport can be released without racing a completion callback.
        socket.reset();
    }
    // The transport threads are joined by now, so nothing can enqueue another
    // event. Deliver every remaining event so a disconnect observed just
    // before shutdown still releases its session; `tick()` no longer runs when
    // this is called, so the per-tick join bound does not apply.
    drain_lifecycle(std::numeric_limits<std::size_t>::max());
}

void server::impl::on_open(std::uint64_t id) {
    if (stopped.load(std::memory_order_relaxed)) {
        if (socket) {
            socket->close(id);
        }
        return;
    }
    // Reserve a slot before touching any per-connection state. The counter is
    // an atomic exchange so a transport that reports opens from several
    // threads cannot race past the cap; the connection that loses the race is
    // closed before it holds a session.
    const auto previous{
        live_connections.fetch_add(1, std::memory_order_acq_rel)};
    if (config.max_connections != 0 && previous >= config.max_connections) {
        live_connections.fetch_sub(1, std::memory_order_relaxed);
        log_net.warn("refused connection {}: connection limit of {} reached",
                     id, config.max_connections);
        if (socket) {
            socket->close(id);
        }
        return;
    }
    log_net.debug("connection {} opened", id);
    protocol->create_connection(id);
    protocol->notify_state(id, connection_state::handshake);
    auto live{std::make_shared<connection>()};
    live->data.limiter.configure(config.rate_limit);
    live->data.last_packet_ns = now_ns();
    live->data.opened_ns = live->data.last_packet_ns;
    live->tasks.configure(montage::task_group_config{
        .max_outstanding_tasks = config.max_connection_tasks,
        .max_buffered_bytes = config.max_connection_task_bytes,
        .drain_grace =
            std::chrono::milliseconds{config.connection_task_drain_ms},
    });
    if (socket) {
        live->data.peer_address = socket->peer_address(id);
    }
    insert_connection(id, std::move(live));
}

void server::impl::on_close(std::uint64_t id, std::string_view /*reason*/) {
    // Queue any leave and publish `closed` while the entry is still in the
    // table, before the session teardown releases its play slot.
    if (const auto live{find_connection(id)}) {
        static_cast<void>(retire_connection(live, id));
    }
    // The transport reports an abrupt drop here without a disconnect packet.
    // This removal releases the session exactly as a local close does.
    static_cast<void>(erase_connection(id));
}

void server::impl::on_data(std::uint64_t id, std::span<const std::byte> bytes) {
    bytes_in.fetch_add(bytes.size(), std::memory_order_relaxed);
    const auto live{find_connection(id)};
    if (!live || live->closed.load(std::memory_order_acquire)) {
        return;
    }
    std::vector<std::vector<std::byte>> bodies;
    bool failed{false};
    bool rate_limited{false};
    bool pre_play_over_budget{false};
    bool pre_play_expired{false};
    {
        const std::lock_guard lock{live->mutex};
        auto &connection_data{live->data};
        const auto now{now_ns()};
        if (connection_data.state != connection_state::play) {
            // A peer that never leaves the pre-play states is closed on its
            // next read once the deadline passed. The sweeper enforces the
            // same deadline for a peer that stays silent, so trickling bytes
            // does not keep the slot forever.
            if (now - connection_data.opened_ns > config.login_timeout_ns) {
                pre_play_expired = true;
            } else {
                // Bound what one unauthenticated connection may leave in the
                // frame decoder. Decoded bodies are subtracted again below, so
                // this tracks buffered bytes rather than total traffic; the
                // small framing overhead is never subtracted and keeps the
                // estimate on the safe side.
                connection_data.pre_play_buffered += bytes.size();
                if (connection_data.pre_play_buffered >
                    config.pre_play_buffer_bytes) {
                    pre_play_over_budget = true;
                }
            }
        }
        if (!pre_play_expired && !pre_play_over_budget) {
            if (auto fed{protocol->feed(id, bytes)}; !fed) {
                failed = true;
            } else {
                for (;;) {
                    std::uint32_t packet_id{0};
                    std::span<const std::byte> payload{};
                    auto next{protocol->next_packet(id, packet_id, payload)};
                    if (!next) {
                        failed = true;
                        break;
                    }
                    if (!*next) {
                        break;
                    }
                    if (connection_data.state == connection_state::play &&
                        !connection_data.limiter.allow(now_ns())) {
                        rate_limited = true;
                        break;
                    }
                    connection_data.last_packet_ns = now_ns();
                    std::vector<std::byte> body;
                    writer out{body};
                    out.write_varint(packet_id);
                    out.write_bytes(payload);
                    if (connection_data.state != connection_state::play &&
                        body.size() <= connection_data.pre_play_buffered) {
                        connection_data.pre_play_buffered -= body.size();
                    }
                    bodies.push_back(std::move(body));
                }
            }
        }
    }
    if (pre_play_expired) {
        log_net.info(
            "connection {} did not leave the pre-play states within {}ms", id,
            config.login_timeout_ns / 1'000'000LL);
        close(id);
        return;
    }
    if (pre_play_over_budget) {
        log_net.warn(
            "connection {} exceeded the pre-play buffer budget of {} bytes", id,
            config.pre_play_buffer_bytes);
        close(id);
        return;
    }
    if (failed) {
        close(id);
        return;
    }
    if (rate_limited) {
        // Policy: a play connection that spends a token it does not have is
        // closed through the same local-close step as a protocol error, so a
        // flooding client cannot keep the socket open. The limiter is per
        // connection and only play traffic is counted.
        log_net.warn(
            "connection {} exceeded the rate limit of {} packets per second",
            id, config.rate_limit);
        close(id);
        return;
    }
    for (const auto &body : bodies) {
        if (live->closed.load(std::memory_order_acquire)) {
            return;
        }
        packets_in.fetch_add(1, std::memory_order_relaxed);
        handle(id, body);
    }
}

void server::impl::handle(std::uint64_t id, std::span<const std::byte> body) {
    connection_state state{connection_state::handshake};
    const auto live{find_connection(id)};
    if (!live || live->closed.load(std::memory_order_acquire)) {
        return;
    }
    {
        const std::lock_guard lock{live->mutex};
        state = live->data.state;
    }
    reader in{body};
    auto packet_id{in.read_varint()};
    if (!packet_id) {
        reject(id, "malformed or unexpected packet");
        return;
    }
    if (hook_events != nullptr &&
        hook_events->listener_count(
            refrain::core::events::type_of<
                refrain::services::hooks::packet_filter>()) > 0) {
        refrain::services::hooks::packet_filter filter{};
        filter.connection = id;
        filter.packet_id = *packet_id;
        filter.payload_size = static_cast<std::uint64_t>(body.size());
        auto decision{refrain::services::hooks::event_dispatch::decide(
            filter, *hook_events)};
        if (!decision) {
            reject(id, decision.error().message);
            return;
        }
        if (decision->decided && !decision->outcome) {
            reject(id, decision->outcome.error().message);
            return;
        }
    }

    if (state == connection_state::handshake) {
        if (*packet_id != ::refrain::protocol::current::handshake::serverbound::
                              intention::packet_id) {
            reject(id, "malformed or unexpected packet");
            return;
        }
        ::refrain::protocol::current::handshake::serverbound::intention
            intention{};
        if (auto decoded{::refrain::protocol::current::handshake::serverbound::
                             decode_intention(in, intention)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return;
        }
        if (!with_connection(id, [&](connection_state_data &data) {
                data.protocol = static_cast<std::int32_t>(intention.protocol);
                data.handshake_host = intention.host;
                data.handshake_port = intention.port;
            })) {
            return;
        }
        const auto event{intention.next == 1 ? protocol_event::status_request
                                             : protocol_event::login_request};
        const auto next_state{protocol->transition(id, event)};
        const auto expected{intention.next == 1 ? connection_state::status
                                                : connection_state::login};
        if (next_state != expected) {
            reject(id, "malformed or unexpected packet");
            return;
        }
        if (!with_connection(id, [next_state](connection_state_data &data) {
                data.state = next_state;
            })) {
            return;
        }
        log_net.debug(
            "received handshake from connection {} with protocol {}, next "
            "state {}",
            id, intention.protocol, intention.next);
        if (intention.next == 1) {
            // A disabled status listener must not leak the description,
            // version, player count or samples. The connection is closed
            // without a response, which is the vanilla behaviour for
            // `enable-status = false`.
            if (!config.status.replies_to_status) {
                log_net.info(
                    "connection {} requested status while status replies are "
                    "disabled",
                    id);
                close(id);
            }
            return;
        }
        if (intention.next == 2) {
            // Acceptance is the codec's declared window, never a literal
            // target version compared here: a handshake number outside the
            // window (including the sentinel `0`) is rejected fail-closed.
            if (!protocol->accepts_protocol(
                    static_cast<std::uint32_t>(intention.protocol))) {
                send_login_disconnect(
                    id, static_message(messages::disconnect_protocol_mismatch));
                reject(id, "malformed or unexpected packet");
            }
            return;
        }
        reject(id, "malformed or unexpected packet");
        return;
    }

    if (state == connection_state::status) {
        if (*packet_id == ::refrain::protocol::current::status::serverbound::
                              status_request::packet_id) {
            bool duplicate{false};
            if (!with_connection(id, [&duplicate](connection_state_data &data) {
                    duplicate = data.status_requested;
                    data.status_requested = true;
                })) {
                return;
            }
            if (duplicate) {
                reject(id, "malformed or unexpected packet");
                return;
            }
            status_request_context context{};
            if (!with_connection(id, [&context](connection_state_data &data) {
                    context.protocol = data.protocol;
                    context.host = data.handshake_host;
                    context.port = data.handshake_port;
                })) {
                return;
            }
            context.online_players = playing_count();
            auto info{status_hook ? status_hook(context) : config.status};
            // No status provider can make secure-chat advertisement truthful:
            // chat signatures are never validated and player chat stays
            // unsigned.
            info.enforces_secure_chat = false;
            // Version identity is taken from the protocol codec's declared
            // contract, not from configuration or a literal: a reply naming a
            // version the server would reject in its handshake would advertise
            // a lie and send clients into a disconnect. The three fields come
            // from the same derivation the handshake gate consults, so they
            // cannot disagree. A codec with no identity yields protocol 0, no
            // release name and no window, which is an honest "nothing
            // negotiated" document; `start` refuses to run such a codec.
            info.protocol =
                static_cast<std::int32_t>(protocol->canonical_protocol());
            info.version_name = std::string{protocol->game_version()};
            info.accepted_versions = std::string{protocol->accepted_versions()};
            auto response{encode_status_response(build_status_json(info))};
            if (!response) {
                reject(id, "malformed or unexpected packet");
                return;
            }
            send(id, *response);
            return;
        }
        if (*packet_id == ::refrain::protocol::current::status::serverbound::
                              ping_request::packet_id) {
            status_sb::ping_request packet{};
            if (auto decoded{::refrain::protocol::current::status::serverbound::
                                 decode_ping_request(in, packet)};
                !decoded) {
                reject(id, "malformed or unexpected packet");
                return;
            }
            send(id, encode_pong_response(packet.time));
            return;
        }
        reject(id, "malformed or unexpected packet");
        return;
    }

    if (state == connection_state::login) {
        if (*packet_id == login_sb::hello::packet_id) {
            bool started{false};
            if (!with_connection(id, [&started](connection_state_data &data) {
                    started = data.login_started;
                    data.login_started = true;
                })) {
                return;
            }
            if (started) {
                reject(id, "malformed or unexpected packet");
                return;
            }
            login_sb::hello packet{};
            if (auto decoded{login_sb::decode_hello(in, packet)}; !decoded) {
                send_login_disconnect(
                    id, static_message(messages::login_invalid_username));
                reject(id, "malformed or unexpected packet");
                return;
            }
            if (!valid_name(packet.name)) {
                send_login_disconnect(
                    id, static_message(messages::login_invalid_username));
                reject(id, "malformed or unexpected packet");
                return;
            }
            log_net.info("connection {} started login as {}", id, packet.name);
            const auto session{random_uuid()};
            if (!session) {
                send_login_disconnect(
                    id, static_message(messages::login_entropy_unavailable));
                reject(id, "malformed or unexpected packet");
                return;
            }
            if (!with_connection(id, [this, &packet, session = *session](
                                         connection_state_data &data) {
                    data.name = std::move(packet.name);
                    data.session = session;
                    if (config.online_mode) {
                        // Online mode only uses the client-declared id as a
                        // provisional profile until the session server
                        // returns the authoritative one.
                        data.profile = uuid::from_halves(packet.profile_high,
                                                         packet.profile_low);
                    }
                })) {
                return;
            }
            if (config.online_mode) {
                std::array<std::byte, 4> token{};
                if (auto filled{random_bytes(token)}; !filled) {
                    send_login_disconnect(
                        id,
                        static_message(messages::login_entropy_unavailable));
                    reject(id, "malformed or unexpected packet");
                    return;
                }
                if (!with_connection(id, [&token](connection_state_data &data) {
                        data.verify_token.assign(token);
                    })) {
                    secure_zero(token);
                    return;
                }
                secure_zero(token);
                send_login_hello(id);
                return;
            }
            // Offline mode has no session server, so the identity is derived
            // from the name exactly like vanilla's offline profile. The UUID a
            // client sent in the hello packet is ignored: trusting it would let
            // a client impersonate an existing profile, and a random fallback
            // would make the identity change on every login.
            std::string name;
            if (!with_connection(id, [&name](connection_state_data &data) {
                    name = data.name;
                })) {
                return;
            }
            auto profile{offline_profile(name)};
            if (!profile) {
                send_login_disconnect(
                    id,
                    static_message(messages::login_authentication_unavailable));
                reject(id, "malformed or unexpected packet");
                return;
            }
            if (!with_connection(id, [&profile](connection_state_data &data) {
                    data.profile = profile->id;
                })) {
                return;
            }
            complete_login(id);
            return;
        }
        if (*packet_id == login_sb::key::packet_id && config.online_mode) {
            handle_login_key(id, in);
            return;
        }
        if (*packet_id == login_sb::login_acknowledged::packet_id) {
            std::string name;
            bool finished{false};
            if (!with_connection(
                    id, [&name, &finished](connection_state_data &data) {
                        name = data.name;
                        finished = data.login_finished;
                    })) {
                return;
            }
            // Login is acknowledged only after the server finished it; without
            // this guard a client could skip hello and encryption entirely.
            if (!finished) {
                reject(id, "malformed or unexpected packet");
                return;
            }
            login_sb::login_acknowledged packet{};
            if (auto decoded{login_sb::decode_login_acknowledged(in, packet)};
                !decoded) {
                reject(id, "malformed or unexpected packet");
                return;
            }
            const auto next_state{
                protocol->transition(id, protocol_event::login_acknowledged)};
            if (next_state != connection_state::configuration) {
                reject(id, "malformed or unexpected packet");
                return;
            }
            if (!with_connection(id, [next_state](connection_state_data &data) {
                    data.state = next_state;
                })) {
                return;
            }
            log_net.info("connection {} finished login as {}", id, name);
            send_configuration(id);
            return;
        }
        reject(id, "malformed or unexpected packet");
        return;
    }

    if (state == connection_state::configuration) {
        switch (*packet_id) {
        case config_sb::client_information::packet_id: {
            config_sb::client_information packet{};
            if (auto decoded{config_sb::decode_client_information(in, packet)};
                !decoded) {
                reject(id, "malformed or unexpected packet");
                return;
            }
            return;
        }
        case config_sb::finish_configuration::packet_id: {
            config_sb::finish_configuration packet{};
            if (auto decoded{
                    config_sb::decode_finish_configuration(in, packet)};
                !decoded) {
                reject(id, "malformed or unexpected packet");
                return;
            }
            // Registry synchronisation precedes the finish packet, so a client
            // that skips pack selection and asks to finish still receives the
            // registries first. The transmitted flag is only set after the
            // complete registry burst has gone out; recording the request here
            // lets the same call path transmit them before deciding finish.
            bool send_registries{false};
            if (!with_connection(
                    id, [&send_registries](connection_state_data &data) {
                        if (data.state != connection_state::configuration ||
                            data.registries_transmitted) {
                            return;
                        }
                        send_registries = true;
                    })) {
                return;
            }
            if (send_registries) {
                send_configuration_registries(id);
            }
            // A client that skips the pack-selection step never reaches the
            // registry task where the announcement is normally queued, so the
            // request to finish is the last point where a pack change can still
            // reach it before play. Delivering here keeps a required pack from
            // being bypassed by a client that goes straight to finishing; the
            // delivery is idempotent, so a client that answered the registry
            // step sees no extra packet.
            deliver_pack(id);
            // The server sends the finish packet itself, once any required
            // pack is answered. A client that asks to finish earlier is still
            // waiting for that packet, so the request is recorded and the
            // join completes when the answer arrives; a client that never
            // answers is dropped by the pre-play deadline.
            bool complete_now{false};
            bool trigger_advance{false};
            if (!with_connection(id, [&complete_now, &trigger_advance](
                                         connection_state_data &data) {
                    if (data.state != connection_state::configuration) {
                        return;
                    }
                    if (data.pack_finish_sent) {
                        complete_now = true;
                        return;
                    }
                    data.pack_finish_requested = true;
                    trigger_advance = true;
                })) {
                return;
            }
            if (trigger_advance) {
                advance_pack_wait(id);
            }
            if (!complete_now) {
                static_cast<void>(with_connection(
                    id, [&complete_now](connection_state_data &data) {
                        complete_now =
                            data.state == connection_state::configuration &&
                            data.pack_finish_sent;
                    }));
            }
            if (complete_now) {
                complete_configuration(id, false);
            }
            return;
        }
        case config_sb::keep_alive::packet_id: {
            config_sb::keep_alive packet{};
            if (auto decoded{config_sb::decode_keep_alive(in, packet)};
                !decoded) {
                reject(id, "malformed or unexpected packet");
            }
            return;
        }
        case config_sb::pong::packet_id: {
            config_sb::pong packet{};
            if (auto decoded{config_sb::decode_pong(in, packet)}; !decoded) {
                reject(id, "malformed or unexpected packet");
            }
            return;
        }
        case config_sb::select_known_packs::packet_id: {
            config_sb::select_known_packs packet{};
            if (auto decoded{config_sb::decode_select_known_packs(in, packet)};
                !decoded) {
                reject(id, "malformed or unexpected packet");
                return;
            }
            const auto knows_core{std::any_of(
                packet.packs.begin(), packet.packs.end(), [](const auto &pack) {
                    return pack.pack_namespace == "minecraft" &&
                           pack.id == "core";
                })};
            bool send_registries{false};
            if (!with_connection(id, [knows_core, &send_registries](
                                         connection_state_data &data) {
                    if (data.state != connection_state::configuration) {
                        return;
                    }
                    if (!data.registries_transmitted) {
                        data.knows_core_pack = knows_core;
                        send_registries = true;
                    }
                })) {
                return;
            }
            if (send_registries) {
                send_configuration_registries(id);
            }
            return;
        }
        case config_sb::custom_payload::packet_id: {
            if (!custom_payload_fits(in, serverbound_custom_payload_limit)) {
                reject(id, "serverbound custom_payload exceeds its limit");
                return;
            }
            config_sb::custom_payload packet{};
            if (auto decoded{config_sb::decode_custom_payload(in, packet)};
                !decoded) {
                reject(id, "malformed or unexpected packet");
            }
            return;
        }
        case config_sb::cookie_response::packet_id:
            parse_only<config_sb::cookie_response>(
                id, in, config_sb::decode_cookie_response);
            return;
        case config_sb::resource_pack::packet_id: {
            config_sb::resource_pack packet{};
            if (auto decoded{config_sb::decode_resource_pack(in, packet)};
                !decoded) {
                reject(id, "malformed or unexpected packet");
                return;
            }
            handle_pack_ack(
                id, classify_resource_pack_ack(packet.id, packet.action));
            return;
        }
        case config_sb::custom_click_action::packet_id:
            parse_only<config_sb::custom_click_action>(
                id, in, config_sb::decode_custom_click_action);
            return;
        case config_sb::accept_code_of_conduct::packet_id:
            parse_only<config_sb::accept_code_of_conduct>(
                id, in, config_sb::decode_accept_code_of_conduct);
            return;
        default:
            reject(id, "unknown configuration packet");
            return;
        }
    }

    if (state == connection_state::play) {
        // Queue the play packet for the simulation thread under two budgets:
        // one connection may not grow its own backlog without bound, and the
        // connections together may not grow the shared queue without bound. A
        // packet that would pass either budget closes the sending connection
        // and is never queued, so a tick that is slow (or not running yet)
        // cannot turn one flooding client into unbounded memory.
        const auto packet_bytes{body.size()};
        bool per_connection_over{false};
        if (!with_connection(id, [this, packet_bytes, &per_connection_over](
                                     connection_state_data &data) {
                if (data.inbound_pending_packets >=
                        config.max_inbound_packets ||
                    packet_bytes > config.max_inbound_bytes ||
                    data.inbound_pending_bytes >
                        config.max_inbound_bytes - packet_bytes) {
                    per_connection_over = true;
                    return;
                }
                ++data.inbound_pending_packets;
                data.inbound_pending_bytes += packet_bytes;
            })) {
            return;
        }
        if (per_connection_over) {
            log_net.warn(
                "connection {} exceeded its inbound queue budget of {} packets "
                "and {} bytes",
                id, config.max_inbound_packets, config.max_inbound_bytes);
            close(id);
            return;
        }
        std::vector<std::byte> copy{body.begin(), body.end()};
        bool total_over{false};
        {
            const std::lock_guard lock{inbound_mutex};
            if (inbound_queued_packets >= config.max_inbound_packets_total ||
                inbound_queued_bytes > config.max_inbound_bytes_total ||
                packet_bytes >
                    config.max_inbound_bytes_total - inbound_queued_bytes) {
                total_over = true;
            } else {
                ++inbound_queued_packets;
                inbound_queued_bytes += packet_bytes;
                inbound.push_back(
                    queued_packet{.connection = id, .body = std::move(copy)});
            }
        }
        if (total_over) {
            static_cast<void>(with_connection(
                id, [packet_bytes](connection_state_data &data) {
                    if (data.inbound_pending_packets > 0) {
                        --data.inbound_pending_packets;
                    }
                    data.inbound_pending_bytes =
                        data.inbound_pending_bytes > packet_bytes
                            ? data.inbound_pending_bytes - packet_bytes
                            : 0;
                }));
            log_net.warn(
                "connection {} exceeded the global inbound queue budget of {} "
                "packets and {} bytes",
                id, config.max_inbound_packets_total,
                config.max_inbound_bytes_total);
            close(id);
        }
    }
}

void server::impl::send_login_disconnect(std::uint64_t id,
                                         const player_message &reason) {
    // The login phase carries its component as JSON rather than network NBT, so
    // the reason is serialized here instead of being written into a JSON
    // literal: hand-built JSON would let a name or a downstream message close
    // the string and inject arbitrary component fields into a
    // pre-authentication packet.
    std::string encoded{R"({"text":"Disconnected"})"};
    if (auto json{component_to_json(reason.to_text_component())}; json) {
        encoded = std::move(*json);
    } else {
        log_net.warn(
            "failed to encode a login disconnect reason for connection "
            "{}: {}",
            id, json.error().message);
    }
    login_cb::login_disconnect packet{.reason = std::move(encoded)};
    send_packet(id, login_cb::login_disconnect::packet_id, packet,
                login_cb::encode_login_disconnect);
}

void server::impl::send_play_disconnect(std::uint64_t id,
                                        const player_message &reason) {
    const auto component{reason.to_text_component()};
    if (auto valid{component_is_valid(component)}; !valid) {
        // A reason that cannot be encoded would fail the packet and close the
        // connection through the error path; send the bounded English text
        // instead so the client still learns why it was disconnected.
        log_net.warn("failed to encode a disconnect reason for connection {}, "
                     "sending the english text: {}",
                     id, valid.error().message);
        const auto safe{literal_message(clamp_component_text(
            format_english(reason.fallback, reason.arguments)))};
        play_cb::disconnect packet{.payload = safe ? safe->to_text_component()
                                                   : text_component{}};
        send_packet(id, play_cb::disconnect::packet_id, packet,
                    play_cb::encode_disconnect);
        return;
    }
    play_cb::disconnect packet{.payload = component};
    send_packet(id, play_cb::disconnect::packet_id, packet,
                play_cb::encode_disconnect);
}

auto server::impl::detach_duplicate_sessions(std::uint64_t id, uuid profile,
                                             std::string_view name)
    -> std::vector<pending_duplicate_close> {
    std::vector<std::uint64_t> duplicates;
    for (const auto &entry : connection_snapshot()) {
        if (entry.id == id ||
            entry.handle->closed.load(std::memory_order_acquire)) {
            continue;
        }
        const std::lock_guard lock{entry.handle->mutex};
        // The retire step publishes `closed` under this mutex, so rechecking it
        // here excludes a connection that began closing between the snapshot
        // and the state read.
        if (entry.handle->closed.load(std::memory_order_relaxed)) {
            continue;
        }
        const auto &data{entry.handle->data};
        if (data.name.empty()) {
            continue;
        }
        const bool same_identity{data.profile == profile || data.name == name};
        const bool owns_identity{data.state == connection_state::login ||
                                 data.state ==
                                     connection_state::configuration ||
                                 data.state == connection_state::play};
        if (same_identity && owns_identity) {
            duplicates.push_back(entry.id);
        }
    }
    std::vector<pending_duplicate_close> pending{};
    pending.reserve(duplicates.size());
    try {
        for (const auto duplicate : duplicates) {
            const auto live{find_connection(duplicate)};
            if (!live) {
                continue;
            }
            // Queue any leave and publish `closed` while the entry is still
            // in the table, then detach the duplicate's play slot.
            const auto retired{retire_connection(live, duplicate)};
            if (!retired.claimed) {
                continue;
            }
            // Only the call that removes the entry owns its release; an
            // abrupt close racing between retirement and detachment may have
            // already detached and released it.
            const auto detached{detach_connection(duplicate)};
            if (!detached) {
                continue;
            }
            try {
                pending.push_back(pending_duplicate_close{
                    .id = duplicate, .live = detached, .state = retired.state});
            } catch (...) {
                // cleanup-only: retire the current and previously detached
                // connections before propagating the bookkeeping failure.
                finish_duplicate_sessions(std::move(pending), name);
                try {
                    release_connection(duplicate, detached);
                } catch (...) {
                    // cleanup-only: still close the transport below.
                }
                if (socket) {
                    try {
                        socket->close(duplicate);
                    } catch (...) {
                        // cleanup-only: teardown already released the session.
                    }
                }
                throw;
            }
        }
    } catch (...) {
        finish_duplicate_sessions(std::move(pending), name);
        throw;
    }
    return pending;
}

void server::impl::finish_duplicate_sessions(
    std::vector<pending_duplicate_close> duplicates,
    std::string_view name) noexcept {
    for (auto &pending : duplicates) {
        const auto duplicate{pending.id};
        const auto &live{pending.live};
        try {
            if (live) {
                const auto reason{
                    static_message(messages::disconnect_duplicate_login)};
                const auto component{reason.to_text_component()};
                const std::lock_guard lock{live->mutex};
                const auto send_body = [&](auto packet_id, const auto &packet,
                                           auto encoder) {
                    if (auto body{encode_packet(packet_id, packet, encoder)}) {
                        send_locked(*live, duplicate, *body);
                    }
                };
                // The login phase carries the reason as JSON, not network NBT.
                std::string json{R"({"text":"Disconnected"})"};
                if (auto encoded{component_to_json(component)}; encoded) {
                    json = std::move(*encoded);
                }
                switch (pending.state) {
                case connection_state::login:
                    send_body(
                        login_cb::login_disconnect::packet_id,
                        login_cb::login_disconnect{.reason = std::move(json)},
                        login_cb::encode_login_disconnect);
                    break;
                case connection_state::configuration:
                    send_body(config_cb::disconnect::packet_id,
                              config_cb::disconnect{.payload = component},
                              config_cb::encode_disconnect);
                    break;
                case connection_state::play:
                    send_body(play_cb::disconnect::packet_id,
                              play_cb::disconnect{.payload = component},
                              play_cb::encode_disconnect);
                    break;
                default:
                    break;
                }
            }
        } catch (...) {
            // cleanup-only: a disconnect encoding or send failure still
            // releases the detached duplicate session below.
        }
        try {
            log_net.info("connection {} replaced by a new login of player {}",
                         duplicate, name);
        } catch (...) {
            // cleanup-only: logging cannot block session release.
        }
        try {
            release_connection(duplicate, live);
        } catch (...) {
            // cleanup-only: release failures cannot skip closing the socket.
        }
        if (socket) {
            try {
                socket->close(duplicate);
            } catch (...) {
                // cleanup-only: the transport close is best effort after
                // session release.
            }
        }
    }
}

void server::impl::send_login_hello(std::uint64_t id) {
    secret_buffer token;
    bool present{false};
    if (!with_connection(id, [&token, &present](connection_state_data &data) {
            token.assign(data.verify_token.span());
            present = !token.empty();
        })) {
        return;
    }
    if (!present) {
        reject(id, "malformed or unexpected packet");
        return;
    }
    auto public_key{server_key->public_key_der()};
    if (!public_key) {
        send_login_disconnect(
            id, static_message(messages::login_encryption_unavailable));
        reject(id, "malformed or unexpected packet");
        return;
    }
    login_cb::hello packet{
        .server_id = {},
        .public_key = std::move(*public_key),
        .challenge =
            std::vector<std::byte>{token.span().begin(), token.span().end()},
        .should_authenticate = true,
    };
    send_packet(id, login_cb::hello::packet_id, packet, login_cb::encode_hello);
    // The challenge is a per-login secret; wipe the packet copy as soon as the
    // encode is done instead of letting the vector die with live bytes.
    secure_zero(packet.challenge);
}

void server::impl::complete_login(std::uint64_t id) {
    std::vector<pending_duplicate_close> duplicates{};
    std::string name;
    bool failed{false};
    bool failed_before_completion{false};
    bool reached_limit{false};
    try {
        {
            const std::lock_guard serial{duplicate_login_mutex};
            const auto live{find_connection(id)};
            if (!live || live->closed.load(std::memory_order_acquire)) {
                return;
            }
            {
                const std::lock_guard limit{player_limit_mutex};
                reached_limit = playing_count() >= config.status.max_players;
            }
            if (reached_limit) {
                // Vanilla checks the limit before duplicate handling and
                // compression setup, so a full server refuses a relogin rather
                // than displacing the current session.
                send_login_disconnect(
                    id, static_message(messages::disconnect_server_full));
                close(id);
                return;
            }
            uuid profile{};
            if (!with_connection(
                    id, [&profile, &name](connection_state_data &data) {
                        profile = data.profile;
                        name = data.name;
                    })) {
                return;
            }
            try {
                duplicates = detach_duplicate_sessions(id, profile, name);
            } catch (...) {
                // boundary: detached duplicates were already retired by the
                // preparation failure; the winner is closed after the serial
                // section instead of remaining in login.
                failed = true;
                failed_before_completion = true;
            }
            if (!failed && !live->closed.load(std::memory_order_acquire)) {
                // One critical section: the codec switches to compressed
                // framing and the first compressed packet is sent before the
                // I/O thread can decode another frame on this connection.
                // `send_locked` and `protocol->set_compression` both run under
                // the connection mutex, which is the same lock `on_data` holds
                // while it feeds the decoder.
                const std::lock_guard lock{live->mutex};
                auto &data{live->data};
                if (!live->closed.load(std::memory_order_relaxed) &&
                    data.state == connection_state::login) {
                    if (config.compression_threshold >= 0) {
                        login_cb::login_compression compression_packet{
                            .threshold = static_cast<std::uint32_t>(
                                config.compression_threshold)};
                        auto body{encode_packet(
                            login_cb::login_compression::packet_id,
                            compression_packet,
                            login_cb::encode_login_compression)};
                        if (!body) {
                            failed = true;
                        } else {
                            send_locked(*live, id, *body);
                            if (protocol) {
                                static_cast<void>(protocol->set_compression(
                                    id, config.compression_threshold));
                            }
                        }
                    }
                    if (!failed) {
                        data.login_finished = true;
                        const auto [profile_high, profile_low] =
                            data.profile.halves();
                        const auto [session_high, session_low] =
                            data.session.halves();
                        login_cb::login_finished finished{
                            .profile_high = profile_high,
                            .profile_low = profile_low,
                            .name = data.name,
                            .properties = {},
                            .session_high = session_high,
                            .session_low = session_low,
                        };
                        auto body{encode_packet(
                            login_cb::login_finished::packet_id, finished,
                            login_cb::encode_login_finished)};
                        if (!body) {
                            failed = true;
                        } else {
                            send_locked(*live, id, *body);
                        }
                    }
                }
            }
        }
    } catch (...) {
        // Any failure after detaching duplicates still retires them and closes
        // the winner instead of leaving both connections half-complete.
        try {
            finish_duplicate_sessions(std::move(duplicates), name);
        } catch (...) {
            // cleanup-only: finish_duplicate_sessions is noexcept.
        }
        try {
            log_net.error("failed to complete login for connection {}", id);
        } catch (...) {
            // cleanup-only: logging cannot block closing the connection.
        }
        try {
            close(id);
        } catch (...) {
            // cleanup-only: completion cannot throw at the task boundary.
        }
        return;
    }
    finish_duplicate_sessions(std::move(duplicates), name);
    if (failed) {
        try {
            if (failed_before_completion) {
                log_net.error("failed to prepare duplicate login handling for "
                              "connection {}",
                              id);
            } else {
                log_net.error(
                    "failed to encode the login completion for connection {}",
                    id);
            }
        } catch (...) {
            // cleanup-only: logging cannot block closing the connection.
        }
        try {
            close(id);
        } catch (...) {
            // cleanup-only: completion cannot throw at the task boundary.
        }
    }
}

void server::impl::handle_login_key(std::uint64_t id, reader &in) {
    // Every failure to validate the encryption response sends the same
    // generic protocol error to the client so the disconnect reason cannot be
    // used to tell RSA unpadding, verify-token and shared-secret failures
    // apart. The specific cause stays in the server log through `reject`.
    const auto reason{static_message(messages::login_protocol_error)};
    const auto reject_encryption = [this, id, &reason](std::string_view cause) {
        send_login_disconnect(id, reason);
        reject(id, cause);
    };
    login_sb::key packet{};
    if (auto decoded{login_sb::decode_key(in, packet)}; !decoded) {
        reject_encryption("failed to decode the encryption response packet");
        return;
    }
    bool pending{false};
    std::string peer;
    if (!with_connection(id, [&pending, &peer](connection_state_data &data) {
            pending = data.online_pending;
            peer = data.peer_address;
        })) {
        return;
    }
    // Every connection gets at most one verification attempt. Repeating the
    // key packet while one is in flight would amplify the session-server
    // request without changing the outcome.
    if (pending) {
        send_login_disconnect(
            id, static_message(messages::login_verification_in_progress));
        reject(id, "malformed or unexpected packet");
        return;
    }
    if (!peer.empty() && !register_login_attempt(peer)) {
        log_net.warn(
            "connection {} exceeded the login attempt budget for its address",
            id);
        send_login_disconnect(id, static_message(messages::login_rate_limited));
        reject(id, "malformed or unexpected packet");
        return;
    }
    // Take the challenge out of the connection into a zeroizing buffer: the
    // expected token is secret material and is wiped on every path, including
    // a failed comparison. Moving it out also rotates the challenge, so a
    // replayed key packet cannot reuse it.
    secret_buffer expected_token;
    bool challenge_present{false};
    if (!with_connection(id, [&expected_token,
                              &challenge_present](connection_state_data &data) {
            expected_token = std::move(data.verify_token);
            challenge_present = !expected_token.empty();
        })) {
        return;
    }
    if (!challenge_present) {
        reject_encryption(
            "encryption response has no outstanding login challenge");
        return;
    }
    auto secret{server_key->decrypt_pkcs1_v1_5(packet.keybytes)};
    auto token{server_key->decrypt_pkcs1_v1_5(packet.encrypted_challenge)};
    if (!secret || !token) {
        reject_encryption(!secret ? "failed to decrypt the shared secret"
                                  : "failed to decrypt the verify token");
        return;
    }
    secret_buffer shared_secret{std::move(*secret)};
    secret_buffer decrypted_token{std::move(*token)};
    if (!constant_time_equal(decrypted_token.span(), expected_token.span())) {
        reject_encryption("verify token does not match the login challenge");
        return;
    }
    if (shared_secret.size() != aes128_key_bytes) {
        reject_encryption("shared secret is not a 16-byte key");
        return;
    }
    auto cipher{
        aes128_cfb8::create(shared_secret.span(), shared_secret.span())};
    if (!cipher) {
        reject_encryption("failed to initialize the encryption cipher");
        return;
    }
    auto public_key{server_key->public_key_der()};
    if (!public_key) {
        reject_encryption("failed to encode the server public key");
        return;
    }
    auto digest{minecraft_server_hash("", shared_secret.span(), *public_key)};
    if (!digest) {
        reject_encryption("failed to compute the login digest");
        return;
    }
    std::string name;
    const auto live{find_connection(id)};
    if (!live || live->closed.load(std::memory_order_acquire)) {
        return;
    }
    {
        const std::lock_guard lock{live->mutex};
        name = live->data.name;
    }
    if (protocol) {
        static_cast<void>(protocol->set_cipher(id, shared_secret.span(),
                                               shared_secret.span()));
    }
    if (!with_connection(id, [](connection_state_data &data) {
            data.online_pending = true;
        })) {
        return;
    }
    if (!enqueue_auth(id, std::move(name), std::move(*digest),
                      std::move(peer))) {
        log_net.warn(
            "rejected the login of connection {}: the verification queue is "
            "full",
            id);
        send_login_disconnect(id,
                              static_message(messages::login_verify_backlog));
        reject(id, "malformed or unexpected packet");
    }
}

void server::impl::start_auth_workers() {
    const std::lock_guard lock{auth_mutex};
    auth_stopping = false;
    auth_threads.reserve(auth_worker_count);
    for (std::size_t index{0}; index < auth_worker_count; ++index) {
        auth_threads.emplace_back([this] { auth_worker_loop(); });
    }
}

void server::impl::stop_auth_workers() {
    {
        const std::lock_guard lock{auth_mutex};
        auth_stopping = true;
    }
    auth_cv.notify_all();
    for (auto &thread : auth_threads) {
        if (thread.joinable()) {
            thread.join();
        }
    }
    auth_threads.clear();
    const std::lock_guard lock{auth_mutex};
    auth_jobs.clear();
}

void server::impl::auth_worker_loop() {
    log::set_thread_name("net-auth");
    for (;;) {
        auth_job job{};
        {
            std::unique_lock lock{auth_mutex};
            auth_cv.wait(
                lock, [this] { return auth_stopping || !auth_jobs.empty(); });
            if (auth_stopping) {
                return;
            }
            job = std::move(auth_jobs.front());
            auth_jobs.pop_front();
        }
        result<session_profile> verified{std::unexpected{make_error(
            error_code::not_initialized, "no session verifier is configured")}};
        if (verify_session) {
            verified = verify_session(job.name, job.server_hash);
        } else if (auth) {
            auto service_result{
                auth->has_joined(job.name, job.server_hash, job.remote_ip)};
            if (service_result) {
                verified = session_profile{
                    .id = service_result->id,
                    .name = service_result->name,
                };
            } else {
                verified = std::unexpected{std::move(service_result.error())};
            }
        }
        if (stopped.load(std::memory_order_acquire)) {
            return;
        }
        finish_auth(job.connection, std::move(verified));
    }
}

auto server::impl::enqueue_auth(std::uint64_t id, std::string name,
                                std::string server_hash, std::string remote_ip)
    -> bool {
    const std::lock_guard lock{auth_mutex};
    if (auth_stopping || auth_jobs.size() >= auth_queue_limit) {
        return false;
    }
    auth_jobs.push_back(auth_job{
        .connection = id,
        .name = std::move(name),
        .server_hash = std::move(server_hash),
        .remote_ip = std::move(remote_ip),
    });
    auth_cv.notify_one();
    return true;
}

void server::impl::finish_auth(std::uint64_t id,
                               result<session_profile> verified) {
    if (!verified) {
        send_login_disconnect(
            id, static_message(messages::disconnect_unverified_username));
        reject(id, "malformed or unexpected packet");
        return;
    }
    auto live{find_connection(id)};
    if (!live || live->closed.load(std::memory_order_acquire)) {
        return;
    }
    auto profile{std::move(*verified)};
    auto work = [](montage::task_context &ctx) -> montage::task {
        auto status = co_await ctx.checkpoint();
        co_return status;
    };
    auto completion = [this, id, profile = std::move(profile)](
                          refrain::status result) mutable {
        if (!result) {
            return;
        }
        apply_auth_result(id, std::move(profile));
    };
    auto submitted{
        live->tasks.spawn(std::move(work), std::move(completion), 0)};
    if (!submitted) {
        if (submitted.error().code == error_code::limit_exceeded) {
            send_login_disconnect(
                id, static_message(messages::login_connection_backlog));
            reject(id, "connection task limit exceeded");
        }
        return;
    }
}

void server::impl::apply_auth_result(std::uint64_t id,
                                     session_profile profile) {
    bool applied{false};
    if (!with_connection(id, [&profile, &applied](connection_state_data &data) {
            if (data.state != connection_state::login || !data.online_pending) {
                return;
            }
            data.profile = profile.id;
            data.name = std::move(profile.name);
            data.online_pending = false;
            applied = true;
        })) {
        return;
    }
    if (!applied) {
        return;
    }
    complete_login(id);
}

auto server::impl::submit_connection_task(
    std::uint64_t connection_id,
    std::function<montage::task(montage::task_context &)> work,
    std::function<void(refrain::status)> completion, std::size_t buffered_bytes)
    -> refrain::status {
    auto live{find_connection(connection_id)};
    if (!live || live->closed.load(std::memory_order_acquire)) {
        return std::unexpected{
            make_error(error_code::not_found, "net: connection is not open")};
    }
    return live->tasks.spawn(std::move(work), std::move(completion),
                             buffered_bytes);
}

auto server::impl::register_login_attempt(std::string_view address) -> bool {
    const auto now{now_ns()};
    const std::lock_guard lock{login_attempt_mutex};
    const auto found{login_attempts.find(std::string{address})};
    if (found == login_attempts.end()) {
        // The table is bounded: an attacker who cycles source addresses must
        // not turn attempt tracking into unbounded memory. Expired windows go
        // first; if the table is still full, the entry that sorts first is
        // dropped, which only forgets that address's counter.
        if (login_attempts.size() >= login_attempt_tracker_limit) {
            for (auto iterator = login_attempts.begin();
                 iterator != login_attempts.end();) {
                if (now - iterator->second.window_start_ns >=
                    login_attempt_window_ns) {
                    iterator = login_attempts.erase(iterator);
                } else {
                    ++iterator;
                }
            }
            if (login_attempts.size() >= login_attempt_tracker_limit) {
                login_attempts.erase(login_attempts.begin());
            }
        }
        login_attempts.emplace(
            std::string{address},
            login_attempt_window{.window_start_ns = now, .attempts = 1});
        return true;
    }
    auto &window{found->second};
    if (now - window.window_start_ns >= login_attempt_window_ns) {
        window.window_start_ns = now;
        window.attempts = 1;
        return true;
    }
    if (window.attempts >= login_attempt_limit) {
        return false;
    }
    ++window.attempts;
    return true;
}

void server::impl::send_configuration(std::uint64_t id) {
    for (const auto &packet : configuration_packets) {
        send(id, packet);
    }
}

void server::impl::send_configuration_registries(std::uint64_t id) {
    const auto live{find_connection(id)};
    if (!live || live->closed.load(std::memory_order_acquire)) {
        return;
    }
    bool in_configuration{false};
    {
        const std::lock_guard lock{live->mutex};
        if (live->closed.load(std::memory_order_relaxed)) {
            return;
        }
        auto &data{live->data};
        if (data.state != connection_state::configuration ||
            data.registries_transmitted) {
            return;
        }
        // Hold the connection mutex across the whole registry burst and set
        // the transmitted flag only after the last registry packet is handed
        // to the codec. A concurrent resource-pack publication or finish
        // attempt waits on this mutex, so it can never slip a push or the
        // finish packet before or between the registries. The pending pack is
        // delivered in the same critical section immediately after the
        // registries, keeping the reference server's order: registries, pack
        // announcement, finish.
        for (const auto &packet : configuration_registries) {
            send_locked(*live, id, packet);
        }
        data.registries_transmitted = true;
        in_configuration = true;
        deliver_pack_locked(*live, id, data);
    }
    // Delivery also decides the finish packet: while a required pack is
    // unanswered the finish is withheld, so a client never receives the
    // invitation to finish while it still owes an answer, and the wait is
    // bounded by the pre-play deadline so a peer that never answers cannot hold
    // a slot. Making the decision in one place keeps the finish packet singular
    // — sending it here as well would emit it twice.
    if (in_configuration) {
        advance_pack_wait(id);
    }
}

auto server::impl::pack_wait_open(const connection_state_data &data) -> bool {
    return data.delivered_pack && data.delivered_pack->required &&
           !data.pack_acknowledged && !data.pack_finish_sent;
}

auto server::impl::send_configuration_finish(std::uint64_t id) -> bool {
    const auto live{find_connection(id)};
    if (!live || live->closed.load(std::memory_order_acquire)) {
        return false;
    }
    // Record the delivery and send it under the same connection mutex: the
    // check and the record form one atomic step, so two callers can never emit
    // the finish packet twice. The finish is withheld until the registries have
    // gone out and while a required pack is unanswered, so it always remains
    // the last configuration packet the client receives.
    const std::lock_guard lock{live->mutex};
    if (live->closed.load(std::memory_order_relaxed) ||
        live->data.state != connection_state::configuration) {
        return false;
    }
    if (live->data.pack_finish_sent) {
        return true;
    }
    if (!live->data.registries_transmitted || pack_wait_open(live->data)) {
        return false;
    }
    live->data.pack_finish_sent = true;
    send_locked(*live, id, finish_packet);
    return true;
}

void server::impl::complete_configuration(std::uint64_t id,
                                          bool late_completion) {
    // The limit check, connection validation, the codec transition and the
    // publication of the play state form one critical section: simultaneous
    // finishes cannot both observe a free slot, and a close that publishes
    // `closed` before teardown both frees its slot immediately and queues its
    // leave before a new join.
    bool full{false};
    bool invalid_transition{false};
    bool accepted{false};
    {
        const std::lock_guard limit{player_limit_mutex};
        const auto current{find_connection(id)};
        if (current) {
            // `playing_count` locks each connection's mutex, so read it before
            // taking `current->mutex`. No other login or configuration finish
            // can enter play while the limit mutex is held; a concurrent close
            // only frees a slot.
            const bool reached_limit{playing_count() >=
                                     config.status.max_players};
            const std::lock_guard lock{current->mutex};
            if (!current->closed.load(std::memory_order_relaxed) &&
                current->data.state == connection_state::configuration &&
                current->data.pack_finish_sent) {
                if (reached_limit) {
                    full = true;
                } else {
                    const auto next_state{protocol->transition(
                        id, protocol_event::configuration_acknowledged)};
                    if (next_state != connection_state::play) {
                        invalid_transition = true;
                    } else {
                        current->data.state = next_state;
                        // The frame decoder is empty once the client finishes
                        // configuration; the pre-play budget no longer
                        // applies.
                        current->data.pre_play_buffered = 0;
                        enqueue_lifecycle(lifecycle_kind::join, id,
                                          current->data.profile,
                                          current->data.name, {});
                        accepted = true;
                    }
                }
            }
        }
    }
    // Close and send run after releasing the limit and connection mutexes so
    // they cannot block a concurrent disconnect.
    if (full) {
        const auto reason{static_message(messages::disconnect_server_full)};
        const auto component{reason.to_text_component()};
        send_packet(id, config_cb::disconnect::packet_id,
                    config_cb::disconnect{.payload = component},
                    config_cb::encode_disconnect);
        close(id);
        return;
    }
    if (invalid_transition) {
        if (late_completion) {
            // The codec already left configuration: the client's finish was
            // applied while its pack answer was in flight, so this late
            // answer found the join already completed.
            return;
        }
        reject(id, "malformed or unexpected packet");
        return;
    }
    if (!accepted) {
        return;
    }
    send_play_login(id);
    // A pack change published after the finish packet went out was withheld
    // from the configuration phase to keep finish last; deliver it now that
    // the connection has entered play.
    deliver_pack(id);
}

void server::impl::advance_pack_wait(std::uint64_t id) {
    bool send_finish{false};
    bool complete_now{false};
    static_cast<void>(with_connection(
        id, [this, &send_finish, &complete_now](connection_state_data &data) {
            if (data.state != connection_state::configuration ||
                !data.registries_transmitted) {
                return;
            }
            if (!data.pack_finish_sent) {
                if (pack_wait_open(data)) {
                    return;
                }
                // The wait has closed, so the connection is entitled to the
                // finish packet. The registry guard above keeps that packet
                // after the registry synchronisation.
                send_finish = true;
            }
            // A client that asked to finish while still owing a required-pack
            // answer already supplied its half of the handshake, so the
            // transition completes as soon as the finish packet is delivered.
            complete_now = data.pack_finish_requested && !pack_wait_open(data);
        }));
    bool finish_delivered{false};
    if (send_finish) {
        finish_delivered = send_configuration_finish(id);
    } else {
        finish_delivered =
            with_connection(id, [](const connection_state_data &data) {
                return data.pack_finish_sent;
            });
    }
    if (complete_now && finish_delivered) {
        complete_configuration(id, true);
    }
}

void server::impl::deliver_pack_locked(connection &live, std::uint64_t id,
                                       connection_state_data &data) {
    const auto snapshot{announcement_.load(std::memory_order_acquire)};
    // A connection that has not reached configuration has no pack context
    // yet; it receives the announcement when it enters configuration.
    if (data.state != connection_state::configuration &&
        data.state != connection_state::play) {
        return;
    }
    const bool in_configuration{data.state == connection_state::configuration};
    if (in_configuration) {
        // Registry data is the first state the client can decode; a pack push
        // or finish before or between those packets names resources the client
        // does not know yet. Finish is the last configuration packet, so a
        // change published after it goes out waits for play instead.
        if (data.pack_finish_sent || (!data.registries_transmitted &&
                                      !configuration_registries.empty())) {
            return;
        }
    } else if (!data.play_login_sent) {
        // The join login packet introduces the player; a play-state pack push
        // emitted before the login burst would reach a client that has not
        // entered play yet. The burst sets the flag when it is complete and
        // then delivers the current announcement.
        return;
    }
    const bool same{snapshot && data.delivered_pack &&
                    data.delivered_pack->id == snapshot->descriptor.id};
    if (!same) {
        // Send from the record the client holds, not the announcement being
        // replaced: after a mid-session reload those can differ, and a
        // client only ever renders as many packs as it was told to pop.
        if (data.delivered_pack) {
            if (auto pop{encode_resource_pack_pop(data.delivered_pack->id)}) {
                const auto &body{in_configuration ? pop->configuration
                                                  : pop->play};
                send_locked(live, id, body);
            }
            data.delivered_pack.reset();
            data.pack_acknowledged = false;
        }
        if (snapshot) {
            const auto &body{in_configuration ? snapshot->push.configuration
                                              : snapshot->push.play};
            send_locked(live, id, body);
            data.delivered_pack = snapshot->descriptor;
        }
    }
}

void server::impl::deliver_pack(std::uint64_t id) {
    const auto live{find_connection(id)};
    if (!live || live->closed.load(std::memory_order_acquire)) {
        return;
    }
    bool in_configuration{false};
    {
        const std::lock_guard lock{live->mutex};
        if (live->closed.load(std::memory_order_relaxed)) {
            return;
        }
        auto &data{live->data};
        in_configuration = data.state == connection_state::configuration;
        deliver_pack_locked(*live, id, data);
    }
    if (in_configuration) {
        // A replacement can close the wait it opened, or the registries may
        // have been synchronised since the last attempt, so recheck the hold
        // after updating the record.
        advance_pack_wait(id);
    }
}

void server::impl::handle_pack_ack(std::uint64_t id,
                                   const resource_pack_ack &ack) {
    bool declined_required{false};
    bool released{false};
    connection_state state{connection_state::handshake};
    static_cast<void>(
        with_connection(id, [&ack, &declined_required, &released,
                             &state](connection_state_data &data) {
            state = data.state;
            if (!data.delivered_pack) {
                return;
            }
            if (ack.id == data.delivered_pack->id &&
                resource_pack_refusal_disconnects(*data.delivered_pack, ack)) {
                declined_required = true;
                return;
            }
            // Only a terminal answer to the pack this connection actually
            // holds releases its wait. The reference server releases on any
            // terminal answer, which lets a late reply to a pack that was
            // replaced during the session open a join the server has no way
            // to verify; tying the release to the delivered identifier keeps a
            // required pack's answer with the pack it answers.
            if (!ack.terminal || ack.id != data.delivered_pack->id) {
                return;
            }
            released = !data.pack_acknowledged;
            data.pack_acknowledged = true;
        }));
    if (declined_required) {
        log_net.info("connection {} declined the required resource pack {}", id,
                     ack.id.to_string());
        if (state == connection_state::configuration) {
            config_cb::disconnect packet{
                .payload =
                    static_message(messages::disconnect_required_resource_pack)
                        .to_text_component()};
            send_packet(id, config_cb::disconnect::packet_id, packet,
                        config_cb::encode_disconnect);
        } else {
            send_play_disconnect(
                id,
                static_message(messages::disconnect_required_resource_pack));
        }
        close(id);
        return;
    }
    if (released) {
        advance_pack_wait(id);
    }
}

void server::impl::set_pack(std::optional<resource_pack_announcement> next) {
    announcement_.store(
        next ? std::make_shared<const resource_pack_announcement>(
                   std::move(*next))
             : nullptr,
        std::memory_order_release);
    // Ascending connection id order keeps delivery independent of bucket and
    // insertion order, so the same connection set receives the same sequence.
    for (const auto &entry : connection_snapshot()) {
        deliver_pack(entry.id);
    }
}

auto server::impl::build_configuration() -> status {
    const auto add_packet = [this](std::vector<std::byte> packet) {
        configuration_packets.push_back(std::move(packet));
    };
    {
        config_cb::custom_payload packet{.channel = brand_channel(),
                                         .data = brand_payload()};
        auto built{encode_packet(config_cb::custom_payload::packet_id, packet,
                                 config_cb::encode_custom_payload)};
        if (!built) {
            return std::unexpected{std::move(built.error())};
        }
        add_packet(std::move(*built));
    }
    {
        config_cb::update_enabled_features packet{
            .features = {vanilla_feature()}};
        auto built{encode_packet(config_cb::update_enabled_features::packet_id,
                                 packet,
                                 config_cb::encode_update_enabled_features)};
        if (!built) {
            return std::unexpected{std::move(built.error())};
        }
        add_packet(std::move(*built));
    }
    {
        config_cb::select_known_packs packet{};
        packet.packs.push_back(::refrain::protocol::current::common::known_pack{
            .pack_namespace = "minecraft",
            .id = "core",
            // Vanilla names the current version identity here, so the pack
            // version is the release the facade's wire format belongs to; a
            // literal release name here would survive a version bump unnoticed.
            .version = std::string{::refrain::protocol::game_release},
        });
        auto built{encode_packet(config_cb::select_known_packs::packet_id,
                                 packet, config_cb::encode_select_known_packs)};
        if (!built) {
            return std::unexpected{std::move(built.error())};
        }
        add_packet(std::move(*built));
    }
    if (catalog) {
        for (const auto &registry : catalog->registries()) {
            auto key{data::resource_location::parse(registry.key)};
            if (!key) {
                return std::unexpected{std::move(key.error())};
            }
            // Hand-written registry_data payload: each entry carries an
            // optional NBT tag, which the core pack never provides.
            std::vector<std::byte> packet;
            writer out{packet};
            out.write_varint(7); // registry_data
            static_cast<void>(out.write_identifier(*key));
            out.write_varint(
                static_cast<std::uint32_t>(registry.entries.size()));
            for (const auto &entry : registry.entries) {
                auto name{data::resource_location::parse(entry.name)};
                if (!name) {
                    return std::unexpected{std::move(name.error())};
                }
                if (auto written{out.write_identifier(*name)}; !written) {
                    return written;
                }
                out.write_bool(false); // payload comes from the core pack
            }
            if (packet.size() > max_frame_length) {
                return std::unexpected{make_error(
                    error_code::invalid_argument,
                    fmt::format("registry_data '{}' exceeds the frame limit",
                                registry.key))};
            }
            configuration_registries.push_back(std::move(packet));
        }

        std::map<std::string, std::vector<const tag_definition *>> grouped{};
        for (const auto &tag : catalog->tags()) {
            grouped[tag.registry].push_back(&tag);
        }
        // Hand-written update_tags payload: entry payloads are optional NBT
        // tag lists, and the core pack only contributes empty tags.
        std::vector<std::byte> packet;
        writer out{packet};
        out.write_varint(14); // update_tags
        out.write_varint(static_cast<std::uint32_t>(grouped.size()));
        for (const auto &[registry_name, tags] : grouped) {
            auto registry{data::resource_location::parse(registry_name)};
            if (!registry) {
                return std::unexpected{std::move(registry.error())};
            }
            if (auto written{out.write_identifier(*registry)}; !written) {
                return written;
            }
            out.write_varint(static_cast<std::uint32_t>(tags.size()));
            for (const auto *tag : tags) {
                auto name{data::resource_location::parse(tag->tag)};
                if (!name) {
                    return std::unexpected{std::move(name.error())};
                }
                if (auto written{out.write_identifier(*name)}; !written) {
                    return written;
                }
                out.write_varint(
                    static_cast<std::uint32_t>(tag->entries.size()));
                for (const auto id : tag->entries) {
                    out.write_varint(id);
                }
            }
        }
        configuration_registries.push_back(std::move(packet));
    }

    config_cb::finish_configuration packet{};
    auto built{encode_packet(config_cb::finish_configuration::packet_id, packet,
                             config_cb::encode_finish_configuration)};
    if (!built) {
        return std::unexpected{std::move(built.error())};
    }
    finish_packet = std::move(*built);
    return status_ok();
}

namespace {

[[nodiscard]] constexpr auto protocol_game_mode(game_mode mode)
    -> std::uint32_t {
    return static_cast<std::uint32_t>(mode);
}

/// Ability flag bits: invulnerable=1, flying=2, allow_flying=4, creative=8.
[[nodiscard]] constexpr auto ability_flags(game_mode mode) -> std::uint8_t {
    switch (mode) {
    case game_mode::creative:
        return 0x0DU; // invulnerable | allow_flying | creative
    case game_mode::spectator:
        return 0x07U; // invulnerable | flying | allow_flying
    case game_mode::survival:
    case game_mode::adventure:
        break;
    }
    return 0x00U;
}

} // namespace

auto server::impl::overworld_clock_id() const -> std::uint32_t {
    if (!catalog) {
        return 0;
    }
    for (const auto &registry : catalog->registries()) {
        if (registry.key != "minecraft:world_clock") {
            continue;
        }
        for (const auto &entry : registry.entries) {
            if (entry.name == "minecraft:overworld") {
                return entry.id;
            }
        }
    }
    return 0;
}

auto server::impl::world_state_copy() const -> world_state_snapshot {
    const std::lock_guard lock{world_state_mutex};
    return world_state;
}

auto server::impl::encode_world_time_body() const -> std::vector<std::byte> {
    const auto state{world_state_copy()};
    auto body{refrain::net::encode_world_time(state, overworld_clock_id())};
    if (!body) {
        log_net.error("failed to encode the world time packet: {}",
                      body.error().message);
        return {};
    }
    return std::move(*body);
}

void server::impl::send_play_login(std::uint64_t id) {
    std::string name;
    uuid profile{};
    if (!with_connection(id,
                         [this, &name, &profile](connection_state_data &data) {
                             data.x = config.spawn_x;
                             data.y = config.spawn_y;
                             data.z = config.spawn_z;
                             data.awaiting_teleport = true;
                             data.teleport_id = initial_teleport_id;
                             name = data.name;
                             profile = data.profile;
                         })) {
        return;
    }
    game_mode mode{game_mode::creative};
    if (join_state) {
        mode = join_state(player_identity{
                              .connection = id,
                              .id = profile,
                              .name = name,
                              .world = {},
                          })
                   .mode;
    }
    if (!with_connection(
            id, [mode](connection_state_data &data) { data.mode = mode; })) {
        return;
    }
    log_net.info("player joined with id {} as {}", id, name);
    server_policy policy_snapshot{};
    {
        const std::lock_guard lock{policy_mutex};
        policy_snapshot = policy;
    }

    const auto send_login = [&] {
        play_cb::login packet{};
        packet.player_id = static_cast<std::int32_t>(id);
        packet.hardcore = policy_snapshot.hardcore;
        packet.levels = {overworld()};
        packet.max_players =
            static_cast<std::uint32_t>(config.status.max_players);
        packet.chunk_radius = static_cast<std::uint32_t>(config.view_distance);
        packet.simulation_distance =
            static_cast<std::uint32_t>(config.simulation_distance);
        packet.reduced_debug_info = false;
        packet.show_death_screen = true;
        packet.limited_crafting = false;
        packet.spawn.dimension_type = 0;
        packet.spawn.dimension = overworld();
        packet.spawn.seed = config.seed;
        packet.spawn.game_type = static_cast<std::uint32_t>(mode);
        packet.spawn.previous_game_type = std::nullopt;
        packet.spawn.debug = false;
        packet.spawn.flat = false;
        packet.spawn.last_death_location = std::nullopt;
        packet.spawn.portal_cooldown = 0;
        packet.spawn.sea_level = 63;
        packet.online_mode = config.online_mode;
        packet.enforces_secure_chat = config.status.enforces_secure_chat;
        send_packet(id, play_cb::login::packet_id, packet,
                    play_cb::encode_login);
    };
    const auto send_difficulty = [&] {
        play_cb::change_difficulty difficulty{
            .difficulty = policy_snapshot.difficulty,
            .locked = policy_snapshot.difficulty_locked};
        send_packet(id, play_cb::change_difficulty::packet_id, difficulty,
                    play_cb::encode_change_difficulty);
    };
    const auto send_abilities = [&] {
        play_cb::player_abilities abilities{
            .flags = ability_flags(mode),
            .flying_speed = 0.05F,
            .walking_speed = 0.1F,
        };
        send_packet(id, play_cb::player_abilities::packet_id, abilities,
                    play_cb::encode_player_abilities);
    };
    const auto send_held_slot = [&] {
        play_cb::set_held_slot held{.slot = 0};
        send_packet(id, play_cb::set_held_slot::packet_id, held,
                    play_cb::encode_set_held_slot);
    };
    const auto send_recipes = [&] {
        play_cb::update_recipes recipes{};
        send_packet(id, play_cb::update_recipes::packet_id, recipes,
                    play_cb::encode_update_recipes);
    };
    const auto send_permissions = [&] {
        play_cb::entity_event event{
            .entity_id = static_cast<std::int32_t>(id),
            .event = 24, // permission level: ALL
        };
        send_packet(id, play_cb::entity_event::packet_id, event,
                    play_cb::encode_entity_event);
    };
    const auto send_recipe_book = [&] {
        play_cb::recipe_book_settings settings{};
        send_packet(id, play_cb::recipe_book_settings::packet_id, settings,
                    play_cb::encode_recipe_book_settings);
        play_cb::recipe_book_add recipes{};
        send_packet(id, play_cb::recipe_book_add::packet_id, recipes,
                    play_cb::encode_recipe_book_add);
    };
    const auto send_position = [&] {
        play_cb::player_position position{
            .id = initial_teleport_id,
            .x = config.spawn_x,
            .y = config.spawn_y,
            .z = config.spawn_z,
            .delta_x = 0.0,
            .delta_y = 0.0,
            .delta_z = 0.0,
            .y_rot = 0.0F,
            .x_rot = 0.0F,
            .relatives = 0,
        };
        send_packet(id, play_cb::player_position::packet_id, position,
                    play_cb::encode_player_position);
    };
    const auto send_server_data = [&] {
        // A configured MOTD is operator text and may hold a character the
        // component codec cannot carry, which would fail the encode and close
        // every play connection; sanitize so the MOTD is delivered shortened
        // rather than dropping all players.
        play_cb::server_data data{
            .motd = {.text =
                         sanitize_component_text(config.status.description)},
            .icon_bytes = std::nullopt,
        };
        send_packet(id, play_cb::server_data::packet_id, data,
                    play_cb::encode_server_data);
    };
    const auto send_border = [&] {
        play_cb::initialize_border border{
            .center_x = 0.0,
            .center_z = 0.0,
            .old_size = 29'999'984.0,
            .new_size = 29'999'984.0,
            .lerp_time = 0,
            .absolute_max_size = 29'999'984,
            .warning_blocks = 5,
            .warning_time = 15,
        };
        send_packet(id, play_cb::initialize_border::packet_id, border,
                    play_cb::encode_initialize_border);
    };
    const auto send_time = [&] {
        const auto body{encode_world_time_body()};
        if (!body.empty()) {
            send(id, body);
        }
    };
    const auto send_weather = [&] {
        const auto state{world_state_copy()};
        if (!state.raining) {
            return;
        }
        play_cb::game_event start{.event = 1, .value = 0.0F};
        send_packet(id, play_cb::game_event::packet_id, start,
                    play_cb::encode_game_event);
        play_cb::game_event rain{.event = 7, .value = state.rain_level};
        send_packet(id, play_cb::game_event::packet_id, rain,
                    play_cb::encode_game_event);
        play_cb::game_event thunder{.event = 8, .value = state.thunder_level};
        send_packet(id, play_cb::game_event::packet_id, thunder,
                    play_cb::encode_game_event);
    };
    const auto send_spawn = [&] {
        play_cb::set_default_spawn_position spawn{
            .dimension = overworld(),
            .position =
                pack_block_position(static_cast<std::int32_t>(config.spawn_x),
                                    static_cast<std::int32_t>(config.spawn_y),
                                    static_cast<std::int32_t>(config.spawn_z)),
            .yaw = 0.0F,
            .pitch = 0.0F,
        };
        send_packet(id, play_cb::set_default_spawn_position::packet_id, spawn,
                    play_cb::encode_set_default_spawn_position);
    };
    const auto send_level_start = [&] {
        play_cb::game_event event{.event = 13, .value = 0.0F};
        send_packet(id, play_cb::game_event::packet_id, event,
                    play_cb::encode_game_event);
    };
    const auto send_ticking = [&] {
        play_cb::ticking_state ticking{.tick_rate = 20.0F, .is_frozen = false};
        send_packet(id, play_cb::ticking_state::packet_id, ticking,
                    play_cb::encode_ticking_state);
        play_cb::ticking_step step{.tick_steps = 0};
        send_packet(id, play_cb::ticking_step::packet_id, step,
                    play_cb::encode_ticking_step);
    };
    const auto send_view_cache = [&] {
        play_cb::set_chunk_cache_center center{
            .chunk_x =
                static_cast<std::int32_t>(std::floor(config.spawn_x / 16.0)),
            .chunk_z =
                static_cast<std::int32_t>(std::floor(config.spawn_z / 16.0)),
        };
        send_packet(id, play_cb::set_chunk_cache_center::packet_id, center,
                    play_cb::encode_set_chunk_cache_center);
    };
    const auto send_entity_state = [&] {
        play_cb::set_entity_data data{
            .entity_id = static_cast<std::uint32_t>(id),
            .values = {},
        };
        send_packet(id, play_cb::set_entity_data::packet_id, data,
                    play_cb::encode_set_entity_data);
        play_cb::update_attributes attributes{
            .get_entity_id = static_cast<std::int32_t>(id),
            .get_values = {},
        };
        send_packet(id, play_cb::update_attributes::packet_id, attributes,
                    play_cb::encode_update_attributes);
        play_cb::update_advancements advancements{
            .should_reset = true,
            .added = {},
            .removed = {},
            .progress = {},
            .show_advancements = false,
        };
        send_packet(id, play_cb::update_advancements::packet_id, advancements,
                    play_cb::encode_update_advancements);
        play_cb::post_effects effects{};
        send_packet(id, play_cb::post_effects::packet_id, effects,
                    play_cb::encode_post_effects);
    };

    send_login();
    send_difficulty();
    send_abilities();
    send_held_slot();
    send_recipes();
    send_permissions();
    send_commands(id);
    send_recipe_book();
    send_position();
    send_server_data();
    send_border();
    send_time();
    send_weather();
    send_spawn();
    send_level_start();
    send_ticking();
    send_view_cache();
    send_initial_chunks(id);
    send_entity_state();
    send_tab_list(id);
    // The join was queued when the connection entered play. Queue the ready
    // signal after the login burst only if the connection is still in play;
    // a close during the burst must not publish ready after its leave.
    if (const auto live{find_connection(id)}) {
        const std::lock_guard lock{live->mutex};
        auto &data{live->data};
        // Mark the login burst complete only after every login packet has gone
        // out. A play-state pack publication waits for this flag, so the
        // post-transition delivery below (or a concurrent publication after
        // this point) always follows the login packet.
        data.play_login_sent = true;
        if (!live->closed.load(std::memory_order_relaxed) &&
            data.state == connection_state::play && !data.leave_reported) {
            enqueue_lifecycle(lifecycle_kind::ready, id, profile, name, {});
        }
    }
}

void server::impl::send_commands(std::uint64_t id) {
    if (!commands.tree) {
        return;
    }
    std::string name;
    uuid profile{};
    if (!with_connection(id, [&name, &profile](connection_state_data &data) {
            name = data.name;
            profile = data.profile;
        })) {
        return;
    }
    const player_identity identity{
        .connection = id,
        .id = profile,
        .name = name,
        .world = {},
    };
    auto tree{commands.tree(identity)};
    if (!tree) {
        return;
    }
    std::shared_ptr<const std::vector<std::byte>> body;
    {
        const std::lock_guard lock{command_cache_mutex};
        if (cached_tree == tree && cached_commands) {
            body = cached_commands;
        }
    }
    if (!body) {
        play_cb::commands packet{};
        packet.tree = *tree;
        auto encoded{encode_packet(play_cb::commands::packet_id, packet,
                                   play_cb::encode_commands)};
        if (!encoded) {
            return;
        }
        body =
            std::make_shared<const std::vector<std::byte>>(std::move(*encoded));
        const std::lock_guard lock{command_cache_mutex};
        cached_tree = std::move(tree);
        cached_commands = body;
    }
    send(id, *body);
}

void server::impl::send_tab_list(std::uint64_t id) {
    if (!tab_hook) {
        return;
    }
    std::string name;
    uuid profile{};
    if (!with_connection(id, [&name, &profile](connection_state_data &data) {
            name = data.name;
            profile = data.profile;
        })) {
        return;
    }
    const player_identity identity{
        .connection = id,
        .id = profile,
        .name = name,
        .world = {},
    };
    const auto view{tab_hook(identity)};
    if (tab_encoder_hook) {
        if (auto encoded{tab_encoder_hook(view.header, view.footer)}; encoded) {
            send(id, *encoded);
            return;
        }
    }
    play_cb::tab_list packet{};
    // Same rule as the MOTD: session-owned header or footer text must not be
    // able to fail the encode and close the connection.
    packet.header.text = sanitize_component_text(view.header);
    packet.footer.text = sanitize_component_text(view.footer);
    send_packet(id, play_cb::tab_list::packet_id, packet,
                play_cb::encode_tab_list);
}

void server::impl::execute_chat_command(std::uint64_t id,
                                        std::string_view command) {
    if (!command.empty() && command.front() == '/') {
        command.remove_prefix(1);
    }
    if (command.empty() || !commands.execute) {
        return;
    }
    std::string name;
    uuid profile{};
    if (!with_connection(id, [&name, &profile](connection_state_data &data) {
            name = data.name;
            profile = data.profile;
        })) {
        return;
    }
    const player_identity identity{
        .connection = id,
        .id = profile,
        .name = name,
        .world = {},
    };
    const auto feedback{commands.execute(identity, command)};
    if (feedback.handled && !feedback.message.empty()) {
        send_system_chat(id, feedback.message);
    }
}

void server::impl::deliver_movement(const movement_event &event) {
    if (hook_events != nullptr &&
        hook_events->listener_count(
            refrain::core::events::type_of<
                refrain::services::hooks::movement_transform>()) > 0) {
        refrain::services::hooks::movement_transform request{};
        request.connection = event.connection;
        request.x = event.x;
        request.y = event.y;
        request.z = event.z;
        request.yaw = event.yaw;
        request.pitch = event.pitch;
        request.on_ground = event.on_ground;
        auto transformed{refrain::services::hooks::event_dispatch::pipeline(
            request, *hook_events)};
        if (!transformed) {
            log_net.warn("movement transform pipeline failed for connection "
                         "{}: {}",
                         event.connection, transformed.error().message);
            return;
        }
        // The final pipeline value is the pose the gameplay layer applies; the
        // callback remains the terminal consumer so listeners ordered after
        // the built-in handler's registration key still affect the applied
        // pose.
        if (movement_hook) {
            movement_hook(movement_event{
                .connection = transformed->connection,
                .x = transformed->x,
                .y = transformed->y,
                .z = transformed->z,
                .yaw = transformed->yaw,
                .pitch = transformed->pitch,
                .on_ground = transformed->on_ground,
            });
        }
        return;
    }
    if (movement_hook) {
        movement_hook(event);
    }
}

void server::impl::deliver_teleport(const teleport_confirm_event &event) {
    if (hook_events != nullptr &&
        hook_events->listener_count(
            refrain::core::events::type_of<
                refrain::services::hooks::teleport_transform>()) > 0) {
        refrain::services::hooks::teleport_transform request{};
        request.connection = event.connection;
        request.x = event.x;
        request.y = event.y;
        request.z = event.z;
        request.yaw = event.yaw;
        request.pitch = event.pitch;
        request.reported_x = event.reported_x;
        request.reported_y = event.reported_y;
        request.reported_z = event.reported_z;
        request.reported_yaw = event.reported_yaw;
        request.reported_pitch = event.reported_pitch;
        request.hardened =
            event.mode == teleport_confirmation_mode::hardened ? 1U : 0U;
        auto transformed{refrain::services::hooks::event_dispatch::pipeline(
            request, *hook_events)};
        if (!transformed) {
            log_net.warn("teleport transform pipeline failed for connection "
                         "{}: {}",
                         event.connection, transformed.error().message);
            return;
        }
        if (teleport_confirm_hook) {
            teleport_confirm_hook(teleport_confirm_event{
                .connection = transformed->connection,
                .x = transformed->x,
                .y = transformed->y,
                .z = transformed->z,
                .yaw = transformed->yaw,
                .pitch = transformed->pitch,
                .reported_x = transformed->reported_x,
                .reported_y = transformed->reported_y,
                .reported_z = transformed->reported_z,
                .reported_yaw = transformed->reported_yaw,
                .reported_pitch = transformed->reported_pitch,
                .mode = transformed->hardened != 0
                            ? teleport_confirmation_mode::hardened
                            : teleport_confirmation_mode::vanilla,
            });
        }
        return;
    }
    if (teleport_confirm_hook) {
        teleport_confirm_hook(event);
    }
}

void server::impl::send_system_chat(std::uint64_t id,
                                    const player_message &message) {
    if (message.empty()) {
        // Nothing to say: sending an empty component would show a blank line.
        return;
    }
    play_cb::system_chat packet{};
    packet.content = message.to_text_component();
    packet.overlay = false;
    send_packet(id, play_cb::system_chat::packet_id, packet,
                play_cb::encode_system_chat);
}

void server::impl::broadcast_system_chat(const player_message &message) {
    if (message.empty()) {
        return;
    }
    play_cb::system_chat packet{};
    packet.content = message.to_text_component();
    packet.overlay = false;
    std::vector<std::uint64_t> targets{playing_connections()};
    for (const auto target : targets) {
        send_packet(target, play_cb::system_chat::packet_id, packet,
                    play_cb::encode_system_chat);
    }
}

void server::send_forget_chunk(std::uint64_t connection, std::int32_t chunk_x,
                               std::int32_t chunk_z) {
    if (!impl_) {
        return;
    }
    play_cb::forget_level_chunk packet{};
    // ChunkPos.pack: the low half carries x, the high half carries z.
    const auto low{
        static_cast<std::uint64_t>(static_cast<std::uint32_t>(chunk_x))};
    const auto high{
        static_cast<std::uint64_t>(static_cast<std::uint32_t>(chunk_z)) << 32U};
    const auto packed{low | high};
    packet.pos = static_cast<std::int64_t>(packed);
    impl_->send_packet(connection, play_cb::forget_level_chunk::packet_id,
                       packet, play_cb::encode_forget_level_chunk);
}

void server::send_chunk_batch(std::uint64_t connection, std::int32_t chunk_x,
                              std::int32_t chunk_z,
                              std::span<const std::vector<std::byte>> packets,
                              bool update_center) {
    if (!impl_) {
        return;
    }
    auto &state{*impl_};
    if (update_center) {
        play_cb::set_chunk_cache_center center{
            .chunk_x = chunk_x,
            .chunk_z = chunk_z,
        };
        state.send_packet(connection,
                          play_cb::set_chunk_cache_center::packet_id, center,
                          play_cb::encode_set_chunk_cache_center);
    }
    if (packets.empty()) {
        return;
    }
    play_cb::chunk_batch_start start{};
    state.send_packet(connection, play_cb::chunk_batch_start::packet_id, start,
                      play_cb::encode_chunk_batch_start);
    for (const auto &body : packets) {
        state.send(connection, body);
    }
    play_cb::chunk_batch_finished finished{
        .batch_size = static_cast<std::uint32_t>(packets.size()),
    };
    state.send_packet(connection, play_cb::chunk_batch_finished::packet_id,
                      finished, play_cb::encode_chunk_batch_finished);
}

auto server::backlog(std::uint64_t connection) const -> std::size_t {
    if (!impl_ || !impl_->socket) {
        return 0;
    }
    return impl_->socket->backlog(connection);
}

auto server::stats() const -> server_stats {
    if (!impl_) {
        return {};
    }
    server_stats out{};
    for (const auto &entry : impl_->connection_snapshot()) {
        if (entry.handle->closed.load(std::memory_order_acquire)) {
            continue;
        }
        const std::lock_guard lock{entry.handle->mutex};
        if (entry.handle->data.state == connection_state::play) {
            ++out.connections;
        }
    }
    out.packets_in = impl_->packets_in.load(std::memory_order_relaxed);
    out.packets_out = impl_->packets_out.load(std::memory_order_relaxed);
    out.bytes_in = impl_->bytes_in.load(std::memory_order_relaxed);
    out.bytes_out = impl_->bytes_out.load(std::memory_order_relaxed);
    return out;
}

auto server::take_container_clicks() -> std::vector<container_click_event> {
    if (!impl_) {
        return {};
    }
    std::vector<container_click_event> clicks;
    {
        const std::lock_guard lock{impl_->click_mutex};
        clicks.swap(impl_->container_clicks);
    }
    return clicks;
}

auto server::take_creative_slots() -> std::vector<creative_slot_event> {
    if (!impl_) {
        return {};
    }
    std::vector<creative_slot_event> slots;
    {
        const std::lock_guard lock{impl_->click_mutex};
        slots.swap(impl_->creative_slots);
    }
    return slots;
}

auto server::take_container_closes() -> std::vector<container_close_event> {
    if (!impl_) {
        return {};
    }
    std::vector<container_close_event> closes;
    {
        const std::lock_guard lock{impl_->click_mutex};
        closes.swap(impl_->container_closes);
    }
    return closes;
}

void server::send_container_content(std::uint64_t connection,
                                    std::int32_t container_id,
                                    std::int32_t state_id,
                                    std::span<const item_stack> items,
                                    const item_stack &carried) {
    if (!impl_) {
        return;
    }
    play_cb::container_set_content packet{};
    packet.container_id = container_id;
    packet.state_id = state_id;
    packet.items.assign(items.begin(), items.end());
    packet.carried_item = carried;
    impl_->send_packet(connection, play_cb::container_set_content::packet_id,
                       packet, play_cb::encode_container_set_content);
}

void server::send_container_set_slot(std::uint64_t connection,
                                     std::int32_t container_id,
                                     std::int32_t state_id, std::int16_t slot,
                                     const item_stack &item) {
    if (!impl_) {
        return;
    }
    play_cb::container_set_slot packet{};
    packet.container_id = container_id;
    packet.state_id = state_id;
    packet.slot = slot;
    packet.item_stack = item;
    impl_->send_packet(connection, play_cb::container_set_slot::packet_id,
                       packet, play_cb::encode_container_set_slot);
}

void server::send_cursor_item(std::uint64_t connection,
                              const item_stack &item) {
    if (!impl_) {
        return;
    }
    play_cb::set_cursor_item packet{};
    packet.contents = item;
    impl_->send_packet(connection, play_cb::set_cursor_item::packet_id, packet,
                       play_cb::encode_set_cursor_item);
}

void server::send_raw(std::uint64_t connection,
                      std::span<const std::byte> body) {
    if (impl_) {
        impl_->send(connection, body);
    }
}

void server::send_raw_many(std::span<const std::uint64_t> connections,
                           std::span<const std::byte> body) {
    if (impl_) {
        impl_->send_many(connections, body);
    }
}

auto encode_world_time(const world_state_snapshot &state,
                       std::uint32_t clock_id)
    -> result<std::vector<std::byte>> {
    play_cb::set_time time{};
    time.game_time = state.game_time;
    time.clock_updates.push_back(play_cb::clock_update{
        .clock = clock_id,
        .total_ticks = state.clock_total_ticks,
        .partial_tick = state.clock_partial_tick,
        .rate = state.clock_rate,
    });
    return encode_packet(play_cb::set_time::packet_id, time,
                         play_cb::encode_set_time);
}

void server::set_world_state(const world_state_snapshot &state) {
    if (!impl_) {
        return;
    }
    const std::lock_guard lock{impl_->world_state_mutex};
    impl_->world_state = state;
}

auto server::encode_world_time() const -> std::vector<std::byte> {
    if (!impl_) {
        return {};
    }
    return impl_->encode_world_time_body();
}

void server::broadcast_world_time() {
    if (!impl_) {
        return;
    }
    const auto body{impl_->encode_world_time_body()};
    if (!body.empty()) {
        impl_->send_many(impl_->playing_connections(), body);
    }
}

void server::broadcast_game_event(std::uint8_t event, float value) {
    if (!impl_) {
        return;
    }
    play_cb::game_event packet{.event = event, .value = value};
    auto body{encode_packet(play_cb::game_event::packet_id, packet,
                            play_cb::encode_game_event)};
    if (!body) {
        log_net.error("failed to encode a game event: {}",
                      body.error().message);
        return;
    }
    impl_->send_many(impl_->playing_connections(), *body);
}

void server::broadcast_raw(std::span<const std::byte> body,
                           std::uint64_t except) {
    if (!impl_) {
        return;
    }
    auto targets{impl_->playing_connections()};
    if (except != 0) {
        std::erase(targets, except);
    }
    for (const auto target : targets) {
        impl_->send(target, body);
    }
}

void server::refresh_tab() {
    if (!impl_) {
        return;
    }
    for (const auto id : active_connections()) {
        impl_->send_tab_list(id);
    }
}

void server::refresh_tab(std::uint64_t connection) {
    if (impl_) {
        impl_->send_tab_list(connection);
    }
}

void server::resend_commands() {
    if (!impl_) {
        return;
    }
    {
        const std::lock_guard lock{impl_->command_cache_mutex};
        impl_->cached_tree.reset();
        impl_->cached_commands.reset();
    }
    for (const auto id : active_connections()) {
        impl_->send_commands(id);
    }
}

void server::resend_commands(std::uint64_t connection) {
    if (!impl_) {
        return;
    }
    {
        const std::lock_guard lock{impl_->command_cache_mutex};
        impl_->cached_tree.reset();
        impl_->cached_commands.reset();
    }
    impl_->send_commands(connection);
}

void server::set_difficulty(std::uint32_t difficulty, bool locked) {
    if (!impl_) {
        return;
    }
    {
        const std::lock_guard lock{impl_->policy_mutex};
        impl_->policy.difficulty = difficulty;
        impl_->policy.difficulty_locked = locked;
    }
    play_cb::change_difficulty packet{.difficulty = difficulty,
                                      .locked = locked};
    std::vector<std::byte> body;
    if (auto encoded{encode_packet(play_cb::change_difficulty::packet_id,
                                   packet, play_cb::encode_change_difficulty)};
        encoded) {
        body = std::move(*encoded);
    } else {
        return;
    }
    for (const auto connection : active_connections()) {
        impl_->send(connection, body);
    }
}

void server::set_hardcore(bool hardcore) {
    if (!impl_) {
        return;
    }
    const std::lock_guard lock{impl_->policy_mutex};
    impl_->policy.hardcore = hardcore;
}

void server::send_system_chat(std::uint64_t connection,
                              const player_message &message) {
    if (impl_) {
        impl_->send_system_chat(connection, message);
    }
}

void server::broadcast_system_chat(const player_message &message) {
    if (impl_) {
        impl_->broadcast_system_chat(message);
    }
}

void server::set_resource_pack(std::optional<resource_pack_announcement> pack) {
    if (impl_) {
        impl_->set_pack(std::move(pack));
    }
}

void server::set_player_game_mode(std::uint64_t connection, game_mode mode) {
    if (impl_) {
        impl_->set_game_mode(connection, mode);
    }
}

void server::teleport_player(std::uint64_t connection, double x, double y,
                             double z, float yaw, float pitch) {
    if (impl_) {
        impl_->teleport_player(connection, x, y, z, yaw, pitch);
    }
}

void server::send_player_health(std::uint64_t connection, float health,
                                std::int32_t food, float saturation) {
    if (impl_) {
        impl_->send_player_health(connection, health, food, saturation);
    }
}

void server::send_player_experience(std::uint64_t connection, float progress,
                                    std::int32_t level, std::int32_t total) {
    if (impl_) {
        impl_->send_player_experience(connection, progress, level, total);
    }
}

void server::send_player_combat_kill(std::uint64_t connection,
                                     std::int32_t entity_id,
                                     const player_message &message) {
    if (impl_) {
        impl_->send_player_combat_kill(connection, entity_id, message);
    }
}

void server::send_entity_event(std::uint64_t connection, std::int32_t entity_id,
                               std::uint8_t event) {
    if (impl_) {
        impl_->send_entity_event(connection, entity_id, event);
    }
}

void server::send_block_destroy_stage(std::uint64_t connection,
                                      std::int32_t entity_id, std::int32_t x,
                                      std::int32_t y, std::int32_t z,
                                      std::int32_t stage) {
    if (impl_) {
        impl_->send_block_destroy_stage(connection, entity_id, x, y, z, stage);
    }
}

auto server::player_names() const -> std::vector<player_name> {
    if (!impl_) {
        return {};
    }
    std::vector<player_name> players;
    for (const auto &entry : impl_->connection_snapshot()) {
        if (entry.handle->closed.load(std::memory_order_acquire)) {
            continue;
        }
        const std::lock_guard lock{entry.handle->mutex};
        if (entry.handle->data.state == connection_state::play) {
            players.push_back(
                {.connection = entry.id, .name = entry.handle->data.name});
        }
    }
    return players;
}

auto server::active_connections() const -> std::vector<std::uint64_t> {
    if (!impl_) {
        return {};
    }
    return impl_->playing_connections();
}

namespace {

constexpr std::uint8_t player_info_add{1U};
constexpr std::uint8_t player_info_game_mode{4U};
constexpr std::uint8_t player_info_listed{8U};
constexpr std::uint8_t player_info_latency{16U};
constexpr std::uint32_t player_entity_type{159U};

} // namespace

void server::impl::set_game_mode(std::uint64_t id, game_mode mode) {
    const auto live{find_connection(id)};
    if (!live) {
        return;
    }
    player_info_entry entry{};
    {
        const std::lock_guard lock{live->mutex};
        auto &data{live->data};
        if (live->closed.load(std::memory_order_relaxed) ||
            data.state != connection_state::play) {
            return;
        }
        data.mode = mode;
        entry.id = data.profile;
        entry.name = data.name;
        entry.game_mode = protocol_game_mode(mode);
        entry.listed = true;
        entry.latency = 0U;
    }
    const auto targets{playing_connections()};
    {
        play_cb::player_abilities abilities{
            .flags = ability_flags(mode),
            .flying_speed = 0.05F,
            .walking_speed = 0.1F,
        };
        send_packet(id, play_cb::player_abilities::packet_id, abilities,
                    play_cb::encode_player_abilities);
    }
    play_cb::player_info_update update{};
    update.payload.actions = player_info_game_mode;
    update.payload.entries.push_back(std::move(entry));
    for (const auto target : targets) {
        send_packet(target, play_cb::player_info_update::packet_id, update,
                    play_cb::encode_player_info_update);
    }
}

void server::impl::teleport_player(std::uint64_t id, double x, double y,
                                   double z, float yaw, float pitch) {
    play_cb::player_position position{};
    {
        const auto live{find_connection(id)};
        if (!live) {
            return;
        }
        const std::lock_guard lock{live->mutex};
        auto &data{live->data};
        if (live->closed.load(std::memory_order_relaxed) ||
            data.state != connection_state::play) {
            return;
        }
        data.awaiting_teleport = true;
        data.x = x;
        data.y = y;
        data.z = z;
        data.yaw = yaw;
        data.pitch = pitch;
        data.teleport_id = data.teleport_id + 1U;
        if (data.teleport_id == 0U) {
            data.teleport_id = initial_teleport_id;
        }
        position.id = data.teleport_id;
    }
    position.x = x;
    position.y = y;
    position.z = z;
    position.delta_x = 0.0;
    position.delta_y = 0.0;
    position.delta_z = 0.0;
    position.y_rot = yaw;
    position.x_rot = pitch;
    position.relatives = 0;
    send_packet(id, play_cb::player_position::packet_id, position,
                play_cb::encode_player_position);
}

void server::impl::send_player_health(std::uint64_t id, float health,
                                      std::int32_t food, float saturation) {
    play_cb::set_health packet{
        .health = health,
        .food = food,
        .saturation = saturation,
    };
    send_packet(id, play_cb::set_health::packet_id, packet,
                play_cb::encode_set_health);
}

void server::impl::send_player_experience(std::uint64_t id, float progress,
                                          std::int32_t level,
                                          std::int32_t total) {
    play_cb::set_experience packet{
        .experience_progress = progress,
        .experience_level = level,
        .total_experience = total,
    };
    send_packet(id, play_cb::set_experience::packet_id, packet,
                play_cb::encode_set_experience);
}

void server::impl::send_player_combat_kill(std::uint64_t id,
                                           std::int32_t entity_id,
                                           const player_message &message) {
    play_cb::player_combat_kill packet{
        .player_id = entity_id,
        .message = message.to_text_component(),
    };
    send_packet(id, play_cb::player_combat_kill::packet_id, packet,
                play_cb::encode_player_combat_kill);
}

void server::impl::send_entity_event(std::uint64_t id, std::int32_t entity_id,
                                     std::uint8_t event) {
    play_cb::entity_event packet{.entity_id = entity_id, .event = event};
    send_packet(id, play_cb::entity_event::packet_id, packet,
                play_cb::encode_entity_event);
}

void server::impl::send_block_destroy_stage(std::uint64_t id,
                                            std::int32_t entity_id,
                                            std::int32_t x, std::int32_t y,
                                            std::int32_t z,
                                            std::int32_t stage) {
    play_cb::block_destruction packet{
        .id = entity_id,
        .pos = pack_block_position(x, y, z),
        .progress = static_cast<std::int8_t>(stage),
    };
    send_packet(id, play_cb::block_destruction::packet_id, packet,
                play_cb::encode_block_destruction);
}

void server::impl::send_initial_chunks(std::uint64_t id) {
    play_cb::chunk_batch_start start{};
    send_packet(id, play_cb::chunk_batch_start::packet_id, start,
                play_cb::encode_chunk_batch_start);

    std::uint32_t count{0};
    if (config.spawn_chunks) {
        for (const auto &packet : *config.spawn_chunks) {
            send(id, packet);
            ++count;
        }
    }
    play_cb::chunk_batch_finished finished{.batch_size = count};
    send_packet(id, play_cb::chunk_batch_finished::packet_id, finished,
                play_cb::encode_chunk_batch_finished);
}

void server::impl::send_keepalive(std::uint64_t id) {
    const auto challenge{now_ns() / 1'000'000};
    if (!with_connection(id, [challenge](connection_state_data &data) {
            data.keepalive_sent_ms = challenge;
            data.keepalive_challenge = challenge;
            data.keepalive_pending = true;
        })) {
        return;
    }
    play_cb::keep_alive packet{.id = challenge};
    send_packet(id, play_cb::keep_alive::packet_id, packet,
                play_cb::encode_keep_alive);
}

namespace {

/// The reference `ServerGamePacketListenerImpl` checks a confirmed position
/// for NaN components and non-finite rotations; infinity coordinates pass the
/// check and are handled by the movement validator.
[[nodiscard]] auto invalid_vanilla_teleport_confirmation(
    const play_sb::accept_teleportation &packet) -> bool {
    return std::isnan(packet.x) || std::isnan(packet.y) ||
           std::isnan(packet.z) || !std::isfinite(packet.y_rot) ||
           !std::isfinite(packet.x_rot);
}

/// Hardened mode rejects every non-finite component before the
/// acknowledgement can reach the gameplay callback.
[[nodiscard]] auto invalid_hardened_teleport_confirmation(
    const play_sb::accept_teleportation &packet) -> bool {
    return !std::isfinite(packet.x) || !std::isfinite(packet.y) ||
           !std::isfinite(packet.z) || !std::isfinite(packet.y_rot) ||
           !std::isfinite(packet.x_rot);
}

} // namespace

void server::impl::handle_play(std::uint64_t id,
                               std::span<const std::byte> body) {
    reader in{body};
    auto packet_id{in.read_varint()};
    if (!packet_id) {
        reject(id, "malformed or unexpected packet");
        return;
    }
    const auto id_value{*packet_id};
    // Each packet family owns its own switch so decoding, connection-state
    // mutation and hook delivery stay together in reviewable units. The
    // family handlers run in the original packet-id dispatch order.
    if (handle_play_movement(id, id_value, in)) {
        return;
    }
    if (handle_play_blocks(id, id_value, in)) {
        return;
    }
    if (handle_play_chat_and_commands(id, id_value, in)) {
        return;
    }
    if (handle_play_client_state(id, id_value, in)) {
        return;
    }
    if (handle_play_controls_and_combat(id, id_value, in)) {
        return;
    }
    static_cast<void>(handle_play_parse_only(id, id_value, in));
}

auto server::impl::handle_play_movement(std::uint64_t id,
                                        std::uint32_t packet_id, reader &in)
    -> bool {
    switch (packet_id) {
    case play_sb::accept_teleportation::packet_id: {
        play_sb::accept_teleportation packet{};
        if (auto decoded{play_sb::decode_accept_teleportation(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        teleport_confirm_event event{};
        bool invalid_confirmation{false};
        const auto hardened{teleport_confirmation ==
                            teleport_confirmation_mode::hardened};
        {
            const auto live{find_connection(id)};
            if (!live) {
                return true;
            }
            const std::lock_guard lock{live->mutex};
            auto &data{live->data};
            if (live->closed.load(std::memory_order_relaxed)) {
                return true;
            }
            if (packet.id != data.teleport_id) {
                // The reference ignores a stale or unrequested id before
                // inspecting the reported pose.
                return true;
            }
            if (!data.awaiting_teleport ||
                (hardened ? invalid_hardened_teleport_confirmation(packet)
                          : invalid_vanilla_teleport_confirmation(packet))) {
                invalid_confirmation = true;
            }
            if (!invalid_confirmation) {
                // `data` holds the pose the server sent. Vanilla mode snaps
                // the player there and validates the reported pose as the
                // next movement; hardened mode adopts only the server
                // position and the client's view angle.
                const auto server_x{data.x};
                const auto server_y{data.y};
                const auto server_z{data.z};
                const auto server_yaw{data.yaw};
                const auto server_pitch{data.pitch};
                data.awaiting_teleport = false;
                data.yaw = packet.y_rot;
                data.pitch = packet.x_rot;
                if (!hardened) {
                    // Vanilla mode validated the reported pose as movement
                    // after the server-pose snap, so subsequent rotation-only
                    // and status-only reports must start from the position
                    // the acknowledgement accepted, not the old snap pose.
                    // A rejected move is corrected below by `teleport_player`,
                    // which overwrites this cache with the authoritative
                    // position.
                    data.x = packet.x;
                    data.y = packet.y;
                    data.z = packet.z;
                }
                event = teleport_confirm_event{
                    .connection = id,
                    .x = server_x,
                    .y = server_y,
                    .z = server_z,
                    .yaw = server_yaw,
                    .pitch = server_pitch,
                    .reported_x = packet.x,
                    .reported_y = packet.y,
                    .reported_z = packet.z,
                    .reported_yaw = packet.y_rot,
                    .reported_pitch = packet.x_rot,
                    .mode = teleport_confirmation,
                };
            }
        }
        if (invalid_confirmation) {
            log_net.warn(
                "refused the teleport confirmation of connection {} because "
                "it does not name the pending teleport with a valid pose",
                id);
            send_play_disconnect(
                id, static_message(messages::disconnect_invalid_movement));
            close(id);
            return true;
        }
        deliver_teleport(event);
        return true;
    }
    case play_sb::keep_alive::packet_id: {
        play_sb::keep_alive packet{};
        if (auto decoded{play_sb::decode_keep_alive(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        if (!with_connection(id, [&packet](connection_state_data &data) {
                if (data.keepalive_pending &&
                    data.keepalive_challenge == packet.id) {
                    data.keepalive_pending = false;
                }
            })) {
            return true;
        }
        return true;
    }
    case play_sb::move_player_pos::packet_id: {
        play_sb::move_player_pos packet{};
        if (auto decoded{play_sb::decode_move_player_pos(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        float yaw{0.0F};
        float pitch{0.0F};
        {
            const auto live{find_connection(id)};
            if (!live) {
                return true;
            }
            const std::lock_guard lock{live->mutex};
            auto &data{live->data};
            if (live->closed.load(std::memory_order_relaxed) ||
                data.awaiting_teleport) {
                // Movement is not accepted until the client acknowledges the
                // server's teleport; the position it reports in between was
                // computed from a position the server replaced.
                return true;
            }
            data.x = packet.x;
            data.y = packet.y;
            data.z = packet.z;
            data.on_ground = (packet.flags & 1U) != 0;
            yaw = data.yaw;
            pitch = data.pitch;
        }
        deliver_movement(movement_event{.connection = id,
                                        .x = packet.x,
                                        .y = packet.y,
                                        .z = packet.z,
                                        .yaw = yaw,
                                        .pitch = pitch,
                                        .on_ground = (packet.flags & 1U) != 0});
        return true;
    }
    case play_sb::move_player_pos_rot::packet_id: {
        play_sb::move_player_pos_rot packet{};
        if (auto decoded{play_sb::decode_move_player_pos_rot(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        {
            const auto live{find_connection(id)};
            if (!live) {
                return true;
            }
            const std::lock_guard lock{live->mutex};
            auto &data{live->data};
            if (live->closed.load(std::memory_order_relaxed) ||
                data.awaiting_teleport) {
                return true;
            }
            data.x = packet.x;
            data.y = packet.y;
            data.z = packet.z;
            data.yaw = packet.y_rot;
            data.pitch = packet.x_rot;
            data.on_ground = (packet.flags & 1U) != 0;
        }
        deliver_movement(movement_event{.connection = id,
                                        .x = packet.x,
                                        .y = packet.y,
                                        .z = packet.z,
                                        .yaw = packet.y_rot,
                                        .pitch = packet.x_rot,
                                        .on_ground = (packet.flags & 1U) != 0});
        return true;
    }
    case play_sb::move_player_rot::packet_id: {
        play_sb::move_player_rot packet{};
        if (auto decoded{play_sb::decode_move_player_rot(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        movement_event event{};
        {
            const auto live{find_connection(id)};
            if (!live) {
                return true;
            }
            const std::lock_guard lock{live->mutex};
            auto &data{live->data};
            if (live->closed.load(std::memory_order_relaxed)) {
                return true;
            }
            data.yaw = packet.y_rot;
            data.pitch = packet.x_rot;
            data.on_ground = (packet.flags & 1U) != 0;
            event = movement_event{.connection = id,
                                   .x = data.x,
                                   .y = data.y,
                                   .z = data.z,
                                   .yaw = data.yaw,
                                   .pitch = data.pitch,
                                   .on_ground = data.on_ground};
        }
        deliver_movement(event);
        return true;
    }
    case play_sb::move_player_status_only::packet_id: {
        play_sb::move_player_status_only packet{};
        if (auto decoded{play_sb::decode_move_player_status_only(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        movement_event event{};
        {
            const auto live{find_connection(id)};
            if (!live) {
                return true;
            }
            const std::lock_guard lock{live->mutex};
            auto &data{live->data};
            if (live->closed.load(std::memory_order_relaxed)) {
                return true;
            }
            data.on_ground = (packet.flags & 1U) != 0;
            event = movement_event{.connection = id,
                                   .x = data.x,
                                   .y = data.y,
                                   .z = data.z,
                                   .yaw = data.yaw,
                                   .pitch = data.pitch,
                                   .on_ground = data.on_ground};
        }
        deliver_movement(event);
        return true;
    }
    default:
        break;
    }
    return false;
}

auto server::impl::handle_play_blocks(std::uint64_t id, std::uint32_t packet_id,
                                      reader &in) -> bool {
    switch (packet_id) {
    case play_sb::player_action::packet_id: {
        play_sb::player_action packet{};
        if (auto decoded{play_sb::decode_player_action(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        const auto [x, y, z] = unpack_block_position(packet.position);
        const break_action_event event{
            .connection = id, .x = x, .y = y, .z = z};
        // The three block-break actions go to the gameplay layer, which owns
        // the progress state and the world change. CHANGE_DESTROY_DIRECTION
        // only decides the animation direction of the reference's level event
        // and has no gameplay effect here; the drop and use actions are
        // handled by their own packets.
        switch (packet.action) {
        case 0: // START_DESTROY_BLOCK
            if (start_destroy_block_hook) {
                start_destroy_block_hook(event);
            }
            break;
        case 2: // ABORT_DESTROY_BLOCK
            if (abort_destroy_block_hook) {
                abort_destroy_block_hook(event);
            }
            break;
        case 3: // STOP_DESTROY_BLOCK
            if (stop_destroy_block_hook) {
                stop_destroy_block_hook(event);
            }
            break;
        default:
            break;
        }
        // The acknowledgement releases the client's predicted block change; it
        // is sent for every player action so a prediction the server ignored
        // does not stay pending.
        play_cb::block_changed_ack ack{.sequence = packet.sequence};
        send_packet(id, play_cb::block_changed_ack::packet_id, ack,
                    play_cb::encode_block_changed_ack);
        return true;
    }
    case play_sb::use_item_on::packet_id: {
        play_sb::use_item_on packet{};
        if (auto decoded{play_sb::decode_use_item_on(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        auto [x, y, z] = unpack_block_position(packet.position);
        switch (packet.face) {
        case 0:
            --y;
            break;
        case 1:
            ++y;
            break;
        case 2:
            --z;
            break;
        case 3:
            ++z;
            break;
        case 4:
            --x;
            break;
        case 5:
            ++x;
            break;
        default:
            break;
        }
        if (packet.face <= 5 && config.place_block &&
            config.place_block(id, x, y, z)) {
            play_cb::block_update update{
                .position = pack_block_position(x, y, z),
                .state = 1, // minecraft:stone
            };
            send_packet(id, play_cb::block_update::packet_id, update,
                        play_cb::encode_block_update);
        }
        play_cb::block_changed_ack ack{.sequence = packet.sequence};
        send_packet(id, play_cb::block_changed_ack::packet_id, ack,
                    play_cb::encode_block_changed_ack);
        return true;
    }
    default:
        break;
    }
    return false;
}

auto server::impl::handle_play_chat_and_commands(std::uint64_t id,
                                                 std::uint32_t packet_id,
                                                 reader &in) -> bool {
    switch (packet_id) {
    case play_sb::chat::packet_id: {
        play_sb::chat packet{};
        if (auto decoded{play_sb::decode_chat(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        if (packet.message.empty()) {
            return true;
        }
        std::string name;
        if (!with_connection(id, [&name](connection_state_data &data) {
                name = data.name;
            })) {
            return true;
        }
        // The chat template is a vanilla key; the sender name and the message
        // text are separate arguments, so the text a player wrote is carried
        // unchanged and never treated as something to localize.
        const auto message{make_message(
            messages::chat_text, {sanitize_component_text(name),
                                  sanitize_component_text(packet.message)})};
        if (message) {
            broadcast_system_chat(*message);
        } else {
            log_net.warn("dropped a chat line from connection {}: {}", id,
                         message.error().message);
        }
        return true;
    }
    case play_sb::chat_command::packet_id: {
        play_sb::chat_command packet{};
        if (auto decoded{play_sb::decode_chat_command(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        execute_chat_command(id, packet.command);
        return true;
    }
    case play_sb::chat_command_signed::packet_id: {
        play_sb::chat_command_signed packet{};
        if (auto decoded{play_sb::decode_chat_command_signed(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        execute_chat_command(id, packet.command);
        return true;
    }
    case play_sb::command_suggestion::packet_id: {
        play_sb::command_suggestion packet{};
        if (auto decoded{play_sb::decode_command_suggestion(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        if (!commands.suggest) {
            return true;
        }
        std::string name;
        uuid profile{};
        if (!with_connection(id,
                             [&name, &profile](connection_state_data &data) {
                                 name = data.name;
                                 profile = data.profile;
                             })) {
            return true;
        }
        const player_identity identity{
            .connection = id,
            .id = profile,
            .name = name,
            .world = {},
        };
        auto result{
            commands.suggest(identity, packet.command,
                             static_cast<std::int32_t>(packet.command.size()))};
        if (result.entries.size() > 1024U) {
            result.entries.resize(1024U);
        }
        play_cb::command_suggestions response{};
        response.id = packet.id;
        response.start = result.start;
        response.length = result.length;
        response.suggestions.reserve(result.entries.size());
        for (const auto &entry : result.entries) {
            refrain::protocol::current::wire::wire_entry suggestion{};
            suggestion.text = std::string{entry.text};
            if (!entry.tooltip.empty()) {
                // A tooltip is text a command declared, not something a client
                // localizes, so it stays a literal component. Sanitizing keeps
                // a tooltip that a command tree declares badly from failing the
                // encode and closing the connection.
                suggestion.tooltip = text_component{
                    .text = sanitize_component_text(entry.tooltip)};
            }
            response.suggestions.push_back(std::move(suggestion));
        }
        send_packet(id, play_cb::command_suggestions::packet_id, response,
                    play_cb::encode_command_suggestions);
        return true;
    }
    default:
        break;
    }
    return false;
}

auto server::impl::handle_play_client_state(std::uint64_t id,
                                            std::uint32_t packet_id, reader &in)
    -> bool {
    switch (packet_id) {
    case play_sb::player_loaded::packet_id: {
        play_sb::player_loaded packet{};
        if (auto decoded{play_sb::decode_player_loaded(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        if (!with_connection(id, [](connection_state_data &data) {
                data.client_loaded = true;
            })) {
            return true;
        }
        return true;
    }
    case play_sb::chunk_batch_received::packet_id: {
        play_sb::chunk_batch_received packet{};
        if (auto decoded{play_sb::decode_chunk_batch_received(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        static_cast<void>(packet);
        return true;
    }
    case play_sb::set_creative_mode_slot::packet_id: {
        play_sb::set_creative_mode_slot packet{};
        if (auto decoded{play_sb::decode_set_creative_mode_slot(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        // The slot packet is an item-creation primitive: it only exists for a
        // player with infinite materials (creative mode). The reference
        // protocol skips the packet entirely for every other game mode, so a
        // survival or spectator client cannot author items.
        game_mode mode{game_mode::survival};
        if (!with_connection(id, [&mode](connection_state_data &data) {
                mode = data.mode;
            })) {
            return true;
        }
        if (mode != game_mode::creative) {
            log_net.debug(
                "ignored a creative slot packet from connection {} because its "
                "game mode is not creative",
                id);
            return true;
        }
        // Menu slots 1..45 are the modeled player menu; 0 is the crafting
        // result and negative slots are the reference's drop request, which
        // this server does not model. A slot outside the range never reaches
        // gameplay state.
        constexpr std::int16_t first_menu_slot{1};
        constexpr std::int16_t last_menu_slot{45};
        if (packet.slot_num < first_menu_slot ||
            packet.slot_num > last_menu_slot) {
            log_net.warn(
                "ignored a creative slot packet from connection {} for menu "
                "slot {}",
                id, packet.slot_num);
            return true;
        }
        const std::lock_guard lock{click_mutex};
        creative_slots.push_back(creative_slot_event{
            .connection = id,
            .slot = packet.slot_num,
            .item_id = packet.item_stack.item_id,
            .count = packet.item_stack.count,
        });
        return true;
    }
    case play_sb::client_command::packet_id: {
        play_sb::client_command packet{};
        if (auto decoded{play_sb::decode_client_command(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        if (packet.action != 0) {
            return true;
        }
        // The gameplay layer owns the death state: a client only performs a
        // respawn while its player is dead (or after the end poem).
        if (respawn_request_hook && !respawn_request_hook(id)) {
            return true;
        }
        game_mode mode{game_mode::creative};
        double spawn_x{config.spawn_x};
        double spawn_y{config.spawn_y};
        double spawn_z{config.spawn_z};
        {
            const auto live{find_connection(id)};
            if (!live) {
                return true;
            }
            const std::lock_guard lock{live->mutex};
            auto &data{live->data};
            if (live->closed.load(std::memory_order_relaxed)) {
                return true;
            }
            data.x = spawn_x;
            data.y = spawn_y;
            data.z = spawn_z;
            data.awaiting_teleport = true;
            mode = data.mode;
        }
        play_cb::respawn respawn{};
        respawn.common_player_spawn_info.dimension_type = 0;
        respawn.common_player_spawn_info.dimension = overworld();
        respawn.common_player_spawn_info.seed = config.seed;
        respawn.common_player_spawn_info.game_type =
            static_cast<std::uint32_t>(mode);
        respawn.common_player_spawn_info.previous_game_type = std::nullopt;
        respawn.common_player_spawn_info.is_debug = false;
        respawn.common_player_spawn_info.is_flat = false;
        respawn.common_player_spawn_info.last_death_location = std::nullopt;
        respawn.common_player_spawn_info.portal_cooldown = 0;
        respawn.common_player_spawn_info.sea_level = 63;
        respawn.data_to_keep = 0;
        send_packet(id, play_cb::respawn::packet_id, respawn,
                    play_cb::encode_respawn);
        if (respawn_hook) {
            respawn_hook(id);
        }
        // The spawn position is a server teleport: the client must confirm it
        // before its movement is validated again.
        teleport_player(id, spawn_x, spawn_y, spawn_z, 0.0F, 0.0F);
        return true;
    }
    case play_sb::container_close::packet_id: {
        play_sb::container_close packet{};
        if (auto decoded{play_sb::decode_container_close(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        const std::lock_guard lock{click_mutex};
        container_closes.push_back(container_close_event{
            .connection = id,
            .container_id = packet.container_id,
        });
        return true;
    }
    case play_sb::container_click::packet_id: {
        play_sb::container_click packet{};
        if (auto decoded{play_sb::decode_container_click(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        // TODO: clicks for every menu except the player inventory are
        // dropped; block-entity containers need a menu registry first.
        if (packet.payload.container_id != 0) {
            return true;
        }
        const std::lock_guard lock{click_mutex};
        container_clicks.push_back(container_click_event{
            .connection = id,
            .container_id = packet.payload.container_id,
            .state_id = packet.payload.state_id,
            .slot = packet.payload.slot_num,
            .button = packet.payload.button_num,
            .mode = packet.payload.container_input,
        });
        return true;
    }
    case play_sb::set_carried_item::packet_id: {
        play_sb::set_carried_item packet{};
        if (auto decoded{play_sb::decode_set_carried_item(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        // The reference ignores a slot outside the hotbar instead of asking
        // the client to revert; the value never reaches gameplay state.
        constexpr std::int16_t hotbar_slots{9};
        if (packet.slot < 0 || packet.slot >= hotbar_slots) {
            log_net.warn("connection {} tried to select hotbar slot {}", id,
                         packet.slot);
            return true;
        }
        if (!with_connection(id, [&packet](connection_state_data &data) {
                data.held_slot = static_cast<std::uint32_t>(packet.slot);
            })) {
            return true;
        }
        if (held_slot_hook) {
            held_slot_hook(id, static_cast<std::uint8_t>(packet.slot));
        }
        return true;
    }
    default:
        break;
    }
    return false;
}

auto server::impl::handle_play_controls_and_combat(std::uint64_t id,
                                                   std::uint32_t packet_id,
                                                   reader &in) -> bool {
    switch (packet_id) {
    case play_sb::client_information::packet_id: {
        play_sb::client_information packet{};
        if (auto decoded{play_sb::decode_client_information(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        const auto live{find_connection(id)};
        if (!live || live->closed.load(std::memory_order_acquire)) {
            return true;
        }
        // The client asks for a viewport; the server owns the effective value.
        // Clamping here keeps the event inside the configured range, so the
        // gameplay layer never has to clamp an unvalidated pair where a
        // misconfigured 0 would break `lo <= hi`.
        const auto requested =
            static_cast<std::int32_t>(packet.information.view_distance);
        constexpr std::int32_t minimum_view_distance{2};
        const auto distance{std::min(std::max(requested, minimum_view_distance),
                                     config.view_distance)};
        if (view_distance_hook) {
            view_distance_hook(
                view_distance_event{.connection = id, .distance = distance});
        }
        return true;
    }
    case play_sb::punch::packet_id: {
        play_sb::punch packet{};
        if (auto decoded{play_sb::decode_punch(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        if (animation_hook) {
            animation_hook(id, 0);
        }
        return true;
    }
    case play_sb::interact::packet_id: {
        play_sb::interact packet{};
        if (auto decoded{play_sb::decode_interact(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        if (animation_hook) {
            animation_hook(id, 0);
        }
        return true;
    }
    case play_sb::attack::packet_id: {
        play_sb::attack packet{};
        if (auto decoded{play_sb::decode_attack(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        if (attack_hook) {
            attack_hook(attack_event{.connection = id,
                                     .target_entity = packet.entity_id});
        }
        return true;
    }
    case play_sb::ping_request::packet_id: {
        play_sb::ping_request packet{};
        if (auto decoded{play_sb::decode_ping_request(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        play_cb::pong_response pong{.time = packet.time};
        send_packet(id, play_cb::pong_response::packet_id, pong,
                    play_cb::encode_pong_response);
        return true;
    }
    // Parse-only packets: these carry client presentation/acknowledgement
    // state that the server does not need yet. Decoding still validates frame
    // bounds and field types before the packet is ignored.
    case play_sb::player_abilities::packet_id: {
        play_sb::player_abilities packet{};
        if (auto decoded{play_sb::decode_player_abilities(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        if (flight_hook) {
            flight_hook(flight_event{.connection = id,
                                     .flying = packet.is_flying != 0});
        }
        return true;
    }
    case play_sb::player_command::packet_id: {
        play_sb::player_command packet{};
        if (auto decoded{play_sb::decode_player_command(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
        }
        return true;
    }
    case play_sb::player_input::packet_id: {
        play_sb::player_input packet{};
        if (auto decoded{play_sb::decode_player_input(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        const auto flags{static_cast<std::uint8_t>(packet.input)};
        if (!with_connection(id, [flags](connection_state_data &data) {
                data.last_input = flags;
            })) {
            return true;
        }
        if (input_hook) {
            input_hook(player_input_event{.connection = id, .flags = flags});
        }
        return true;
    }
    default:
        break;
    }
    return false;
}

auto server::impl::handle_play_parse_only(std::uint64_t id,
                                          std::uint32_t packet_id, reader &in)
    -> bool {
    switch (packet_id) {
    case play_sb::bundle_item_selected::packet_id: {
        play_sb::bundle_item_selected packet{};
        if (auto decoded{play_sb::decode_bundle_item_selected(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
        }
        return true;
    }
    case play_sb::client_tick_end::packet_id: {
        play_sb::client_tick_end packet{};
        if (auto decoded{play_sb::decode_client_tick_end(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
        }
        return true;
    }
    case play_sb::pong::packet_id: {
        play_sb::pong packet{};
        if (auto decoded{play_sb::decode_pong(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
        }
        return true;
    }
    case play_sb::chat_ack::packet_id: {
        play_sb::chat_ack packet{};
        if (auto decoded{play_sb::decode_chat_ack(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
        }
        return true;
    }
    case play_sb::recipe_book_change_settings::packet_id: {
        play_sb::recipe_book_change_settings packet{};
        if (auto decoded{
                play_sb::decode_recipe_book_change_settings(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
        }
        return true;
    }
    case play_sb::recipe_book_seen_recipe::packet_id: {
        play_sb::recipe_book_seen_recipe packet{};
        if (auto decoded{play_sb::decode_recipe_book_seen_recipe(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
        }
        return true;
    }
    case play_sb::seen_advancements::packet_id: {
        play_sb::seen_advancements packet{};
        if (auto decoded{play_sb::decode_seen_advancements(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
        }
        return true;
    }
    case play_sb::container_button_click::packet_id: {
        play_sb::container_button_click packet{};
        if (auto decoded{play_sb::decode_container_button_click(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
        }
        return true;
    }
    case play_sb::container_slot_state_changed::packet_id: {
        play_sb::container_slot_state_changed packet{};
        if (auto decoded{
                play_sb::decode_container_slot_state_changed(in, packet)};
            !decoded) {
            reject(id, "malformed or unexpected packet");
        }
        return true;
    }
    case play_sb::block_entity_tag_query::packet_id:
        parse_only<play_sb::block_entity_tag_query>(
            id, in, play_sb::decode_block_entity_tag_query);
        return true;
    case play_sb::change_difficulty::packet_id:
        parse_only<play_sb::change_difficulty>(
            id, in, play_sb::decode_change_difficulty);
        return true;
    case play_sb::change_game_mode::packet_id:
        parse_only<play_sb::change_game_mode>(id, in,
                                              play_sb::decode_change_game_mode);
        return true;
    case play_sb::chat_session_update::packet_id:
        parse_only<play_sb::chat_session_update>(
            id, in, play_sb::decode_chat_session_update);
        return true;
    case play_sb::configuration_acknowledged::packet_id:
        parse_only<play_sb::configuration_acknowledged>(
            id, in, play_sb::decode_configuration_acknowledged);
        return true;
    case play_sb::cookie_response::packet_id:
        parse_only<play_sb::cookie_response>(id, in,
                                             play_sb::decode_cookie_response);
        return true;
    case play_sb::custom_payload::packet_id:
        if (!custom_payload_fits(in, serverbound_custom_payload_limit)) {
            reject(id, "serverbound custom_payload exceeds its limit");
            return true;
        }
        parse_only<play_sb::custom_payload>(id, in,
                                            play_sb::decode_custom_payload);
        return true;
    case play_sb::debug_subscription_request::packet_id:
        parse_only<play_sb::debug_subscription_request>(
            id, in, play_sb::decode_debug_subscription_request);
        return true;
    case play_sb::edit_book::packet_id:
        parse_only<play_sb::edit_book>(id, in, play_sb::decode_edit_book);
        return true;
    case play_sb::entity_tag_query::packet_id:
        parse_only<play_sb::entity_tag_query>(id, in,
                                              play_sb::decode_entity_tag_query);
        return true;
    case play_sb::jigsaw_generate::packet_id:
        parse_only<play_sb::jigsaw_generate>(id, in,
                                             play_sb::decode_jigsaw_generate);
        return true;
    case play_sb::lock_difficulty::packet_id:
        parse_only<play_sb::lock_difficulty>(id, in,
                                             play_sb::decode_lock_difficulty);
        return true;
    case play_sb::move_vehicle::packet_id:
        parse_only<play_sb::move_vehicle>(id, in, play_sb::decode_move_vehicle);
        return true;
    case play_sb::paddle_boat::packet_id:
        parse_only<play_sb::paddle_boat>(id, in, play_sb::decode_paddle_boat);
        return true;
    case play_sb::pick_item_from_block::packet_id:
        parse_only<play_sb::pick_item_from_block>(
            id, in, play_sb::decode_pick_item_from_block);
        return true;
    case play_sb::pick_item_from_entity::packet_id:
        parse_only<play_sb::pick_item_from_entity>(
            id, in, play_sb::decode_pick_item_from_entity);
        return true;
    case play_sb::place_recipe::packet_id:
        parse_only<play_sb::place_recipe>(id, in, play_sb::decode_place_recipe);
        return true;
    case play_sb::rename_item::packet_id:
        parse_only<play_sb::rename_item>(id, in, play_sb::decode_rename_item);
        return true;
    case play_sb::resource_pack::packet_id: {
        play_sb::resource_pack packet{};
        if (auto decoded{play_sb::decode_resource_pack(in, packet)}; !decoded) {
            reject(id, "malformed or unexpected packet");
            return true;
        }
        handle_pack_ack(id,
                        classify_resource_pack_ack(packet.id, packet.action));
        return true;
    }
    case play_sb::select_trade::packet_id:
        parse_only<play_sb::select_trade>(id, in, play_sb::decode_select_trade);
        return true;
    case play_sb::set_beacon::packet_id:
        parse_only<play_sb::set_beacon>(id, in, play_sb::decode_set_beacon);
        return true;
    case play_sb::set_command_block::packet_id:
        parse_only<play_sb::set_command_block>(
            id, in, play_sb::decode_set_command_block);
        return true;
    case play_sb::set_command_minecart::packet_id:
        parse_only<play_sb::set_command_minecart>(
            id, in, play_sb::decode_set_command_minecart);
        return true;
    case play_sb::set_game_rule::packet_id:
        parse_only<play_sb::set_game_rule>(id, in,
                                           play_sb::decode_set_game_rule);
        return true;
    case play_sb::set_jigsaw_block::packet_id:
        parse_only<play_sb::set_jigsaw_block>(id, in,
                                              play_sb::decode_set_jigsaw_block);
        return true;
    case play_sb::set_structure_block::packet_id:
        parse_only<play_sb::set_structure_block>(
            id, in, play_sb::decode_set_structure_block);
        return true;
    case play_sb::set_test_block::packet_id:
        parse_only<play_sb::set_test_block>(id, in,
                                            play_sb::decode_set_test_block);
        return true;
    case play_sb::sign_update::packet_id:
        parse_only<play_sb::sign_update>(id, in, play_sb::decode_sign_update);
        return true;
    case play_sb::spectator_action::packet_id:
        parse_only<play_sb::spectator_action>(id, in,
                                              play_sb::decode_spectator_action);
        return true;
    case play_sb::teleport_to_entity::packet_id:
        parse_only<play_sb::teleport_to_entity>(
            id, in, play_sb::decode_teleport_to_entity);
        return true;
    case play_sb::test_instance_block_action::packet_id:
        parse_only<play_sb::test_instance_block_action>(
            id, in, play_sb::decode_test_instance_block_action);
        return true;
    case play_sb::use_item::packet_id:
        parse_only<play_sb::use_item>(id, in, play_sb::decode_use_item);
        return true;
    case play_sb::custom_click_action::packet_id:
        parse_only<play_sb::custom_click_action>(
            id, in, play_sb::decode_custom_click_action);
        return true;
    default:
        reject(id, "unknown play packet");
        return true;
    }
}

void server::impl::send(std::uint64_t id, std::span<const std::byte> packet) {
    reader in{packet};
    const auto packet_id{in.read_varint()};
    if (!packet_id) {
        return;
    }
    send(id, static_cast<std::uint16_t>(*packet_id),
         packet.subspan(in.position()));
}

void server::impl::send_many(std::span<const std::uint64_t> ids,
                             std::span<const std::byte> packet) {
    if (!protocol || ids.empty()) {
        return;
    }
    reader in{packet};
    const auto packet_id{in.read_varint()};
    if (!packet_id) {
        return;
    }
    const auto payload{packet.subspan(in.position())};
    static_cast<void>(protocol->send_shared_packet(ids, *packet_id, payload));
    if (!socket) {
        return;
    }
    // A shared send only queues the frame on each recipient's codec, while
    // a single send both queues and drains. Drain every recipient here
    // under the same per-connection lock as a single send, so the codec
    // queue still decides the byte order of the connection and a concurrent
    // single send cannot split the pump.
    for (const auto id : ids) {
        const auto live{find_connection(id)};
        if (!live || live->closed.load(std::memory_order_acquire)) {
            continue;
        }
        const std::lock_guard lock{live->mutex};
        if (live->closed.load(std::memory_order_relaxed)) {
            continue;
        }
        packets_out.fetch_add(1, std::memory_order_relaxed);
        bytes_out.fetch_add(payload.size(), std::memory_order_relaxed);
        std::span<const std::byte> framed{};
        while (protocol->take_outbound(id, framed)) {
            socket->send(id, framed);
        }
    }
}

void server::impl::send(std::uint64_t id, std::uint16_t packet_id,
                        std::span<const std::byte> payload) {
    const auto live{find_connection(id)};
    if (!live || live->closed.load(std::memory_order_acquire)) {
        return;
    }
    // Serialising this connection's codec calls keeps the frame order the
    // callers produced. Sends to other connections use other mutexes, and
    // the table shard lock is not held here.
    const std::lock_guard lock{live->mutex};
    if (live->closed.load(std::memory_order_relaxed)) {
        return;
    }
    if (!outbound_packet_fits(live->data.state, packet_id, payload)) {
        log_net.error("connection {} dropped an oversized clientbound "
                      "custom_payload of "
                      "{} bytes",
                      id, payload.size());
        return;
    }
    packets_out.fetch_add(1, std::memory_order_relaxed);
    bytes_out.fetch_add(payload.size(), std::memory_order_relaxed);
    if (!protocol) {
        return;
    }
    if (auto sent{protocol->send_packet(id, packet_id, payload)}; !sent) {
        return;
    }
    if (socket) {
        std::span<const std::byte> framed{};
        while (protocol->take_outbound(id, framed)) {
            socket->send(id, framed);
        }
    }
}

void server::impl::send_locked(connection &live, std::uint64_t id,
                               std::span<const std::byte> body) {
    static_cast<void>(live);
    reader in{body};
    const auto packet_id{in.read_varint()};
    if (!packet_id) {
        return;
    }
    const auto payload{body.subspan(in.position())};
    packets_out.fetch_add(1, std::memory_order_relaxed);
    bytes_out.fetch_add(payload.size(), std::memory_order_relaxed);
    if (!protocol) {
        return;
    }
    if (auto sent{protocol->send_packet(id, *packet_id, payload)}; !sent) {
        return;
    }
    if (socket) {
        std::span<const std::byte> framed{};
        while (protocol->take_outbound(id, framed)) {
            socket->send(id, framed);
        }
    }
}

void server::impl::reject(std::uint64_t id, std::string_view reason) {
    log_net.warn("connection {} hit a protocol error: {}", id, reason);
    close(id);
}

void server::impl::close(std::uint64_t id) {
    const auto live{find_connection(id)};
    if (!live) {
        return;
    }
    const auto retired{retire_connection(live, id)};
    if (!retired.claimed) {
        return;
    }
    if (retired.name.empty()) {
        log_net.debug("connection {} closed in state {}", id,
                      to_string(retired.state));
    } else {
        log_net.info("player {} left with id {}", retired.name, id);
    }
    // A local close leaves through the same removal step as an abrupt drop,
    // so the session is released once. The transport callback that follows
    // finds no entry and does nothing.
    static_cast<void>(erase_connection(id));
    if (socket) {
        socket->close(id);
    }
}

void server::impl::sweep_timeouts() {
    constexpr std::int64_t keepalive_interval_ms{15'000};
    const auto now{now_ns()};
    const auto now_ms{now / 1'000'000};
    std::vector<std::uint64_t> pre_play_expired;
    std::vector<std::uint64_t> keepalive_missed;
    std::vector<std::uint64_t> keepalive_due;
    for (const auto &entry : connection_snapshot()) {
        const std::lock_guard lock{entry.handle->mutex};
        const auto &data{entry.handle->data};
        if (entry.handle->closed.load(std::memory_order_relaxed)) {
            continue;
        }
        if (data.state != connection_state::play) {
            // Handshake, status, login and configuration share one
            // deadline: a connection that cannot reach play in time is not
            // a player and must not hold a slot, a descriptor and a decoder
            // buffer.
            if (config.login_timeout_ns > 0 &&
                now - data.opened_ns > config.login_timeout_ns) {
                pre_play_expired.push_back(entry.id);
            }
            continue;
        }
        if (now_ms - data.keepalive_sent_ms < keepalive_interval_ms) {
            continue;
        }
        if (data.keepalive_pending) {
            keepalive_missed.push_back(entry.id);
        } else {
            keepalive_due.push_back(entry.id);
        }
    }
    for (const auto id : pre_play_expired) {
        log_net.info(
            "connection {} did not leave the pre-play states within {}ms", id,
            config.login_timeout_ns / 1'000'000LL);
        close(id);
    }
    for (const auto id : keepalive_missed) {
        log_net.warn("connection {} missed its keepalive", id);
        close(id);
    }
    for (const auto id : keepalive_due) {
        send_keepalive(id);
    }
}

void server::impl::keepalive_loop() {
    while (!stopped.load(std::memory_order_acquire)) {
        for (int tick{0}; tick < 10 && !stopped.load(std::memory_order_acquire);
             ++tick) {
            std::this_thread::sleep_for(std::chrono::milliseconds{100});
        }
        if (stopped.load(std::memory_order_acquire)) {
            break;
        }
        sweep_timeouts();
    }
}

void server::impl::enqueue_lifecycle(lifecycle_kind kind,
                                     std::uint64_t connection_id, uuid id,
                                     std::string_view name,
                                     std::string_view world) {
    const std::lock_guard lock{lifecycle_mutex};
    lifecycle_events.push_back(queued_lifecycle{
        .kind = kind,
        .connection = connection_id,
        .id = id,
        .name = std::string{name},
        .world = std::string{world},
    });
}

void server::impl::deliver_lifecycle(const queued_lifecycle &event) {
    const player_identity identity{
        .connection = event.connection,
        .id = event.id,
        .name = event.name,
        .world = event.world,
    };
    switch (event.kind) {
    case lifecycle_kind::join:
        if (player_join_hook) {
            player_join_hook(identity);
        }
        break;
    case lifecycle_kind::leave:
        if (player_leave_hook) {
            player_leave_hook(identity);
        }
        break;
    case lifecycle_kind::ready:
        if (play_ready_hook) {
            play_ready_hook(identity);
        }
        break;
    }
}

void server::impl::drain_lifecycle(std::size_t join_limit) {
    std::deque<queued_lifecycle> local{};
    {
        const std::lock_guard lock{lifecycle_mutex};
        // Take a bounded prefix of the queue, preserving its order. The
        // remaining events stay queued for the next tick, so a burst of
        // logins cannot make one tick apply every join that accumulated
        // while the previous ticks were busy.
        std::size_t joins{0};
        while (!lifecycle_events.empty()) {
            const auto &next{lifecycle_events.front()};
            if (next.kind == lifecycle_kind::join) {
                if (joins == join_limit) {
                    break;
                }
                ++joins;
            }
            local.push_back(std::move(lifecycle_events.front()));
            lifecycle_events.pop_front();
        }
    }
    for (const auto &event : local) {
        deliver_lifecycle(event);
    }
}

void server::impl::tick() {
    // Lifecycle events are queued by the I/O threads that observe the
    // connection state change. Delivering them here, before the inbound
    // packets, keeps every gameplay callback on the simulation thread and
    // makes a joining player exist before its first play packet is applied.
    // The join count is bounded per tick so a login storm cannot make this
    // tick apply the whole backlog.
    drain_lifecycle(server::max_joins_per_tick);
    std::deque<queued_packet> local{};
    {
        const std::lock_guard lock{inbound_mutex};
        local.swap(inbound);
        inbound_queued_packets = 0;
        inbound_queued_bytes = 0;
    }
    for (const auto &packet : local) {
        // Release this connection's share of the queue budget before
        // applying the packet: `handle_play` may close the connection,
        // after which its counters are gone with it.
        static_cast<void>(with_connection(
            packet.connection, [&packet](connection_state_data &data) {
                if (data.inbound_pending_packets > 0) {
                    --data.inbound_pending_packets;
                }
                data.inbound_pending_bytes =
                    data.inbound_pending_bytes > packet.body.size()
                        ? data.inbound_pending_bytes - packet.body.size()
                        : 0;
            }));
        handle_play(packet.connection, packet.body);
    }
    if (config.idle_timeout_seconds > 0) {
        const auto now{now_ns()};
        std::vector<std::uint64_t> idle;
        for (const auto &entry : connection_snapshot()) {
            const std::lock_guard lock{entry.handle->mutex};
            const auto &data{entry.handle->data};
            if (entry.handle->closed.load(std::memory_order_relaxed) ||
                data.state != connection_state::play) {
                continue;
            }
            if (idle_timed_out(
                    data.last_packet_ns, now,
                    static_cast<std::int64_t>(config.idle_timeout_seconds) *
                        1'000'000'000LL)) {
                idle.push_back(entry.id);
            }
        }
        for (const auto id : idle) {
            log_net.info("connection {} timed out while idle", id);
            close(id);
        }
    }
}

server::server(std::unique_ptr<impl> state) : impl_{std::move(state)} {}
server::~server() { stop(); }

auto server::start(server_inputs inputs, core::config::view view)
    -> result<std::unique_ptr<server>> {
    const auto int_or = [&view](std::string_view key, std::int64_t fallback) {
        return view.contains(key) ? view.get_int64(key, fallback) : fallback;
    };
    const auto bool_or = [&view](std::string_view key, bool fallback) {
        return view.contains(key) ? view.get_bool(key, fallback) : fallback;
    };
    const auto port{int_or("port", inputs.fallback_port.value_or(25565))};
    if (port < 0 || port > 65535) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "network.port is out of range")};
    }
    const auto compression{int_or("compression_threshold",
                                  inputs.fallback_compression.value_or(256))};
    if (compression < -1 || compression > 2147483647LL) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "network.compression_threshold is out of range")};
    }
    server_settings config{};
    config.bind.host = view.contains("bind_host")
                           ? view.get_string("bind_host", "0.0.0.0")
                           : inputs.fallback_bind_host.value_or("0.0.0.0");
    config.bind.port = static_cast<std::uint16_t>(port);
    config.compression_threshold = static_cast<int>(compression);

    // Every numeric network setting is range-checked here, before it is
    // used. The values come from operator configuration and from imported
    // `server.properties`, so an out-of-range value must stop startup
    // instead of being narrowed into a different setting or reaching a
    // contract that requires an ordered pair.
    const auto assign_range =
        [&int_or](std::string_view key, std::int64_t fallback,
                  std::int64_t minimum, std::int64_t maximum,
                  std::int64_t &out) -> status {
        const auto value{int_or(key, fallback)};
        if (value < minimum || value > maximum) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           fmt::format("network.{} is out of range", key))};
        }
        out = value;
        return status_ok();
    };
    std::int64_t configured{0};
    if (auto checked{assign_range("view_distance",
                                  inputs.fallback_view_distance.value_or(10), 2,
                                  32, configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.view_distance = static_cast<std::int32_t>(configured);
    if (auto checked{
            assign_range("simulation_distance",
                         inputs.fallback_simulation_distance.value_or(10), 2,
                         32, configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.simulation_distance = static_cast<std::int32_t>(configured);
    config.online_mode =
        bool_or("online_mode", inputs.fallback_online_mode.value_or(false));
    config.status.description =
        view.contains("status.motd")
            ? view.get_string("status.motd", "A Refrain Server")
            : inputs.fallback_motd.value_or("A Refrain Server");
    if (auto checked{assign_range("status.max_players",
                                  inputs.fallback_max_players.value_or(20), 0,
                                  1'000'000, configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.status.max_players = static_cast<std::int32_t>(configured);
    config.status.online_players = 0;
    config.status.replies_to_status = view.get_bool("status.enabled", true);
    // `enforce_secure_profile` is imported from vanilla server.properties for
    // compatibility, but Refrain accepts chat leniently, rebroadcasts player
    // messages as unsigned system_chat and never validates signatures. A true
    // value must not advertise secure-chat enforcement in status or play
    // login; warn once and keep the advertised state truthful.
    if (bool_or("enforce_secure_profile",
                inputs.fallback_secure_chat.value_or(false))) {
        log_net.warn("ignoring enabled secure-profile enforcement because "
                     "Refrain does not validate chat signatures");
    }
    config.status.enforces_secure_chat = false;
    config.session_server =
        view.get_string("session_server", "https://sessionserver.mojang.com");
    if (auto checked{
            assign_range("auth_timeout_ms",
                         static_cast<std::int64_t>(config.auth_timeout_ms), 1,
                         60'000, configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.auth_timeout_ms = static_cast<std::int32_t>(configured);
    // `rate_limit` is documented in packets per second for a play
    // connection, which is the unit the token bucket refills in, so the key
    // needs no unit conversion. The default is deliberately non-zero: a
    // single connection that floods the shared I/O thread is bounded even
    // before the queue budgets below come into play. Zero still disables
    // the limiter.
    if (auto checked{assign_range(
            "rate_limit", static_cast<std::int64_t>(config.rate_limit), 0,
            std::numeric_limits<std::int32_t>::max(), configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.rate_limit = static_cast<std::int32_t>(configured);
    // Teleport confirmation policy. The reference game validates the
    // reported pose after snapping to the server position; the hardened
    // policy ignores the reported position and keeps only the view angle.
    // An unknown value fails startup instead of silently weakening or
    // strengthening the policy.
    const auto teleport_confirmation_text{
        view.contains("teleport_confirmation")
            ? view.get_string("teleport_confirmation", "vanilla")
            : std::string{inputs.teleport_confirmation ==
                                  teleport_confirmation_mode::hardened
                              ? "hardened"
                              : "vanilla"}};
    teleport_confirmation_mode teleport_confirmation{
        teleport_confirmation_mode::vanilla};
    if (teleport_confirmation_text == "vanilla") {
        teleport_confirmation = teleport_confirmation_mode::vanilla;
    } else if (teleport_confirmation_text == "hardened") {
        teleport_confirmation = teleport_confirmation_mode::hardened;
    } else {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "network.teleport_confirmation must be 'vanilla' or "
                       "'hardened'")};
    }
    // `player_idle_timeout` is documented in minutes, matching the Java
    // `server.properties` key it is imported from. The keepalive path
    // compares packets against a timeout in seconds, so the unit conversion
    // belongs here, where the value is read.
    const auto idle_minutes{int_or("player_idle_timeout", 0)};
    if (idle_minutes < 0 ||
        idle_minutes > std::numeric_limits<std::int32_t>::max() / 60) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "network.player_idle_timeout is out of range")};
    }
    config.idle_timeout_seconds = static_cast<std::int32_t>(idle_minutes * 60);
    // The connection ceiling defaults to the advertised player count plus a
    // small margin for the status list, reconnects and the login burst. An
    // operator may set it explicitly; zero or a negative value is refused
    // rather than silently meaning "unlimited".
    if (view.contains("max_connections")) {
        if (auto checked{
                assign_range("max_connections", 1, 1, 1'000'000, configured)};
            !checked) {
            return std::unexpected{std::move(checked.error())};
        }
        config.max_connections = static_cast<std::size_t>(configured);
    } else {
        config.max_connections = static_cast<std::size_t>(
            config.status.max_players + server_settings::connection_margin);
    }
    // Pre-play deadline: handshake, status, login and configuration share
    // one budget, so an unauthenticated peer cannot hold a connection slot
    // open indefinitely.
    if (auto checked{assign_range("login_timeout_ms", 30'000, 1'000, 600'000,
                                  configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.login_timeout_ns = configured * 1'000'000LL;
    if (auto checked{assign_range("pre_play_buffer_bytes", 64LL * 1024LL, 1024,
                                  static_cast<std::int64_t>(max_frame_buffer),
                                  configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.pre_play_buffer_bytes = static_cast<std::size_t>(configured);
    if (auto checked{
            assign_range("max_inbound_packets", 256, 1, 1'000'000, configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.max_inbound_packets = static_cast<std::size_t>(configured);
    if (auto checked{assign_range("max_inbound_bytes", 1LL * 1024LL * 1024LL, 1,
                                  256LL * 1024LL * 1024LL, configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.max_inbound_bytes = static_cast<std::size_t>(configured);
    if (auto checked{assign_range("max_inbound_packets_total", 8192, 1,
                                  10'000'000, configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.max_inbound_packets_total = static_cast<std::size_t>(configured);
    if (auto checked{assign_range("max_inbound_bytes_total",
                                  8LL * 1024LL * 1024LL, 1,
                                  1LL * 1024LL * 1024LL * 1024LL, configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.max_inbound_bytes_total = static_cast<std::size_t>(configured);
    if (auto checked{
            assign_range("max_connection_tasks", 64, 1, 1'000'000, configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.max_connection_tasks = static_cast<std::size_t>(configured);
    if (auto checked{assign_range("max_connection_task_bytes",
                                  1LL * 1024LL * 1024LL, 1,
                                  256LL * 1024LL * 1024LL, configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.max_connection_task_bytes = static_cast<std::size_t>(configured);
    if (auto checked{assign_range("connection_task_drain_ms", 1000, 1, 600'000,
                                  configured)};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    config.connection_task_drain_ms = configured;
    config.spawn_x = inputs.spawn_x;
    config.spawn_y = inputs.spawn_y;
    config.spawn_z = inputs.spawn_z;
    config.seed = inputs.seed;
    config.registry_catalog_path = std::move(inputs.registry_catalog_path);
    config.spawn_chunks = std::move(inputs.spawn_chunks);
    config.place_block = std::move(inputs.place_block);

    if (!inputs.protocol) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "network server requires a protocol codec")};
    }
    // A codec that declares no version identity cannot serve a handshake: every
    // client would be rejected after connecting, and status would advertise a
    // server that answers nothing. Failing at start names the misconfiguration
    // where an operator can fix it instead of presenting a live port that
    // refuses everyone.
    if (inputs.protocol->canonical_protocol() == 0U) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "network server requires a protocol codec that declares "
                       "its protocol version")};
    }
    auto state{std::make_unique<impl>()};
    if (inputs.now_ns) {
        state->now_source = std::move(inputs.now_ns);
    } else {
        state->now_source = [] { return refrain::core::now_ns(); };
    }
    state->policy = std::move(inputs.policy);
    state->announcement_.store(
        inputs.resource_pack
            ? std::make_shared<const resource_pack_announcement>(
                  std::move(*inputs.resource_pack))
            : nullptr,
        std::memory_order_release);
    state->join_state = std::move(inputs.join_state);
    state->commands = std::move(inputs.commands);
    state->status_hook = std::move(inputs.status);
    state->tab_hook = std::move(inputs.tab);
    state->tab_encoder_hook = std::move(inputs.encode_tab);
    state->player_join_hook = std::move(inputs.player_join);
    state->player_leave_hook = std::move(inputs.player_leave);
    state->movement_hook = std::move(inputs.movement);
    state->input_hook = std::move(inputs.input);
    state->flight_hook = std::move(inputs.flight);
    state->teleport_confirm_hook = std::move(inputs.teleport_confirm);
    state->teleport_confirmation = teleport_confirmation;
    state->held_slot_hook = std::move(inputs.held_slot);
    state->start_destroy_block_hook = std::move(inputs.start_destroy_block);
    state->stop_destroy_block_hook = std::move(inputs.stop_destroy_block);
    state->abort_destroy_block_hook = std::move(inputs.abort_destroy_block);
    state->attack_hook = std::move(inputs.attack);
    state->animation_hook = std::move(inputs.animation);
    state->play_ready_hook = std::move(inputs.play_ready);
    state->respawn_hook = std::move(inputs.respawn);
    state->respawn_request_hook = std::move(inputs.respawn_request);
    state->view_distance_hook = std::move(inputs.view_distance);
    state->make_transport = std::move(inputs.make_transport);
    state->protocol = std::move(inputs.protocol);
    state->hook_events = inputs.hook_events;
    state->verify_session = std::move(inputs.verify_session);
    state->config = std::move(config);
    if (state->config.online_mode) {
        if (inputs.session_keypair) {
            state->server_key = std::move(*inputs.session_keypair);
        } else {
            auto key{rsa_keypair::generate()};
            if (!key) {
                return std::unexpected{std::move(key.error())};
            }
            state->server_key = std::move(*key);
        }
    }
    if (auto started{state->start()}; !started) {
        return std::unexpected{std::move(started.error())};
    }
    return std::unique_ptr<server>{new server{std::move(state)}};
}

void server::stop() noexcept {
    if (impl_) {
        impl_->stop();
    }
}

auto server::submit_connection_task(
    std::uint64_t connection_id,
    std::function<montage::task(montage::task_context &)> work,
    std::function<void(refrain::status)> completion, std::size_t buffered_bytes)
    -> refrain::status {
    if (!impl_) {
        return std::unexpected{
            make_error(error_code::not_found, "net: connection is not open")};
    }
    return impl_->submit_connection_task(connection_id, std::move(work),
                                         std::move(completion), buffered_bytes);
}

void server::tick() {
    if (impl_) {
        impl_->tick();
    }
}

auto server::local_port() const -> std::uint16_t {
    return impl_ && impl_->socket ? impl_->socket->local_port() : 0;
}

} // namespace refrain::net
