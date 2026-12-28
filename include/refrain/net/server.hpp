// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <montage/task_group.hpp>
#include <refrain/core/config.hpp>
#include <refrain/core/error.hpp>
#include <refrain/net/crypto.hpp>
#include <refrain/net/message.hpp>
#include <refrain/net/protocol_codec.hpp>
#include <refrain/net/resource_pack.hpp>
#include <refrain/net/status.hpp>
#include <refrain/net/transport.hpp>
#include <refrain/net/wire.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace refrain::core::events {
class typed_bus;
} // namespace refrain::core::events

namespace refrain::net {

/// Profile returned by an injected session verifier (online mode tests).
struct session_profile {
    uuid id{};
    std::string name{};
};

using session_verifier = std::function<result<session_profile>(
    std::string_view name, std::string_view server_hash)>;

/// One player-inventory click observed on a play connection.
struct creative_slot_event {
    std::uint64_t connection{0};
    std::int16_t slot{0};
    std::uint32_t item_id{0};
    std::uint32_t count{0};
};

struct container_close_event {
    std::uint64_t connection{0};
    std::int32_t container_id{0};
};

struct container_click_event {
    std::uint64_t connection{0};
    std::int32_t container_id{0};
    std::int32_t state_id{0};
    std::int16_t slot{0};
    std::int8_t button{0};
    std::uint32_t mode{0};
};

/// Protocol game mode. The network layer only encodes this value; the
/// gameplay layer owns the policy and the current per-player state.
enum class game_mode : std::uint8_t {
    survival = 0,
    creative = 1,
    adventure = 2,
    spectator = 3,
};

/// Identity passed to gameplay callbacks after authentication.
struct player_identity {
    std::uint64_t connection{0};
    uuid id{};
    std::string_view name{};
    /// Opaque world key; empty for the default world. The network layer never
    /// interprets it.
    std::string_view world{};
};

/// Connection-scoped movement report. The network layer does not own entity
/// state; the session/gameplay layer decides what to do with it.
struct movement_event {
    std::uint64_t connection{0};
    double x{0.0};
    double y{0.0};
    double z{0.0};
    float yaw{0.0F};
    float pitch{0.0F};
    bool on_ground{false};
};

/// Keys a client holds this tick, in the wire bit layout of the vanilla input
/// record: forward, backward, left, right, jump, shift, sprint.
struct player_input_event {
    std::uint64_t connection{0};
    std::uint8_t flags{0};
};

/// Flight toggle reported by a client that may fly. The gameplay layer accepts
/// it only while the game mode allows flight and pushes the resulting abilities
/// back.
struct flight_event {
    std::uint64_t connection{0};
    bool flying{false};
};

/// How a teleport acknowledgement's reported pose is handled.
enum class teleport_confirmation_mode : std::uint8_t {
    /// Match the reference game: snap to the server-sent position and run the
    /// reported position and rotation through the movement validator.
    vanilla,
    /// Keep the server-sent position and ignore the reported position; only
    /// the reported view angle is adopted.
    hardened,
};

/// A client acknowledged the pending teleport. `x`, `y`, `z`, `yaw` and
/// `pitch` are the pose the server sent; `reported_*` is the pose the client
/// reported in its acknowledgement. The default vanilla mode validates the
/// reported pose as movement after snapping to the server pose; the hardened
/// mode ignores the reported position and takes only the reported rotation.
struct teleport_confirm_event {
    std::uint64_t connection{0};
    double x{0.0};
    double y{0.0};
    double z{0.0};
    float yaw{0.0F};
    float pitch{0.0F};
    double reported_x{0.0};
    double reported_y{0.0};
    double reported_z{0.0};
    float reported_yaw{0.0F};
    float reported_pitch{0.0F};
    teleport_confirmation_mode mode{teleport_confirmation_mode::vanilla};
};

/// State the gameplay layer assigns to a joining player.
struct join_state {
    game_mode mode{game_mode::creative};
};

/// Context for a server-list status request. Strings are borrowed for the
/// duration of the callback.
struct status_request_context {
    std::int32_t protocol{0};
    std::string_view host{};
    std::uint16_t port{0};
    std::string_view client_ip{};
    std::int32_t online_players{0};
};

/// Header/footer for the tab list. The network layer only encodes this view.
struct tab_view {
    std::string header{};
    std::string footer{};
};

using status_provider =
    std::function<status_info(const status_request_context &)>;
using tab_provider = std::function<tab_view(const player_identity &)>;
/// Optional lifecycle observer. The network layer reports the event but never
/// interprets it. The I/O threads only enqueue the event; `tick()` invokes the
/// observer on the simulation thread, in the order the connection state
/// changed, so a callback may touch simulation-owned state without a lock.
using player_event = std::function<void(const player_identity &)>;
using movement_handler = std::function<void(const movement_event &)>;
using player_input_handler = std::function<void(const player_input_event &)>;
using flight_handler = std::function<void(const flight_event &)>;
using teleport_confirm_handler =
    std::function<void(const teleport_confirm_event &)>;

struct attack_event {
    std::uint64_t connection{0};
    std::int32_t target_entity{0};
};

using attack_handler = std::function<void(const attack_event &)>;
using animation_handler =
    std::function<void(std::uint64_t connection, std::int8_t action)>;
using respawn_handler = std::function<void(std::uint64_t connection)>;

struct view_distance_event {
    std::uint64_t connection{0};
    std::int32_t distance{0};
};

/// Optional protocol-owned encoder for the tab_list packet body. The network
/// layer falls back to its generated encoder when empty.
using tab_encoder = std::function<result<std::vector<std::byte>>(
    std::string_view header, std::string_view footer)>;

/// One block-break action a client reported. The network layer decodes the
/// packet and hands the target to the gameplay layer; the simulation owns the
/// progress state and the world change.
struct break_action_event {
    std::uint64_t connection{0};
    std::int32_t x{0};
    std::int32_t y{0};
    std::int32_t z{0};
};

/// Selected hotbar slot reported by a play connection, `0..8`. Delivered on
/// the simulation thread; the network layer validates the range first.
using held_slot_handler =
    std::function<void(std::uint64_t connection, std::uint8_t slot)>;

using break_action_handler = std::function<void(const break_action_event &)>;

/// World-level policy that is part of the login handshake.
struct server_policy {
    bool hardcore{false};
    std::uint32_t difficulty{2};
    bool difficulty_locked{false};
};

using join_state_provider = std::function<join_state(const player_identity &)>;

/// Feedback returned by the gameplay command handler.
struct command_feedback {
    bool handled{false};
    bool success{true};
    /// The message the command produced, as a key, an English fallback and the
    /// dynamic values. A default-constructed message means the command produced
    /// no feedback. The extension hook observes the rendered English text,
    /// because that contract carries a string; a hook that replaces it supplies
    /// final text, which the bridge wraps as a literal message.
    player_message message{};
};

/// One completion entry. Views must stay valid until the response is encoded;
/// implementations normally point into the immutable command tree.
struct suggestion_entry {
    std::string text{};
    std::string tooltip{};
};

/// Completion result for one client request.
struct suggestion_result {
    std::int32_t request_id{0};
    std::int32_t start{0};
    std::int32_t length{0};
    std::vector<suggestion_entry> entries{};
};

/// Gameplay-owned command surface. The network layer never parses or executes
/// commands itself: it forwards the raw input on the simulation thread and
/// encodes the returned tree/feedback/suggestions.
struct command_bridge {
    std::function<std::shared_ptr<const command_tree>(const player_identity &)>
        tree{};
    std::function<command_feedback(const player_identity &, std::string_view)>
        execute{};
    std::function<suggestion_result(const player_identity &, std::string_view,
                                    std::int32_t)>
        suggest{};
    /// Monotonic command/permission revision for tree cache invalidation.
    std::function<std::uint64_t()> revision{};
};

/// One request to (re)center a connection's chunk view. The runtime owns the
/// world and encodes the missing chunks; the network layer only reports the
/// viewport and sends the resulting batches.
struct chunk_view_request {
    std::uint64_t connection{0};
    std::int32_t chunk_x{0};
    std::int32_t chunk_z{0};
    std::int32_t radius{0};
};

using transport_factory = std::function<result<std::unique_ptr<transport>>(
    transport_handler, std::size_t)>;

/// Cumulative network counters. `connections` counts play connections.
struct server_stats {
    std::size_t connections{0};
    std::uint64_t packets_in{0};
    std::uint64_t packets_out{0};
    std::uint64_t bytes_in{0};
    std::uint64_t bytes_out{0};
};

/// Runtime values the network layer cannot take from configuration: world
/// spawn state, pre-encoded chunks and world callbacks.
/// Clock and weather values a joining client needs. The runtime publishes one
/// snapshot per tick; the login burst reads the newest one and the periodic
/// `set_time` broadcast reuses it.
struct world_state_snapshot {
    /// Level age in server ticks (`set_time.game_time`).
    std::int64_t game_time{0};
    /// Daylight clock ticks of the overworld clock.
    std::int64_t clock_total_ticks{0};
    /// Fractional tick carried by the clock.
    float clock_partial_tick{0.0F};
    /// Clock rate: one means a tick per game tick, zero means paused.
    float clock_rate{1.0F};
    bool raining{false};
    float rain_level{0.0F};
    float thunder_level{0.0F};
};

/// Encode one `set_time` packet body (packet id included) from a world state
/// snapshot. `clock_id` is the protocol registry id of the world clock; the
/// function is the login burst's and the periodic sync's single encoder.
[[nodiscard]] auto encode_world_time(const world_state_snapshot &state,
                                     std::uint32_t clock_id)
    -> result<std::vector<std::byte>>;

struct server_inputs {
    double spawn_x{0.0};
    double spawn_y{64.0};
    double spawn_z{0.0};
    std::int64_t seed{0};
    server_policy policy{};
    join_state_provider join_state{};
    command_bridge commands{};
    status_provider status{};
    tab_provider tab{};
    tab_encoder encode_tab{};
    player_event player_join{};
    player_event player_leave{};
    movement_handler movement{};
    attack_handler attack{};
    animation_handler animation{};
    /// Delivered on the simulation thread by the same `tick()` that delivers
    /// `player_join`, after the join of the same connection.
    player_event play_ready{};
    respawn_handler respawn{};
    /// Decide whether a client's respawn request is legal (the player must be
    /// dead). Unset keeps the historical unconditional respawn behaviour.
    std::function<bool(std::uint64_t)> respawn_request{};
    std::function<void(const view_distance_event &)> view_distance{};
    /// Optional transport provider. Empty uses the built-in Asio TCP
    /// transport.
    transport_factory make_transport{};
    /// Optional Java `server.properties` fallbacks. A key explicitly present
    /// in the network config namespace wins.
    std::optional<std::string> fallback_bind_host{};
    std::optional<std::uint16_t> fallback_port{};
    std::optional<std::int32_t> fallback_compression{};
    std::optional<std::int32_t> fallback_view_distance{};
    std::optional<std::int32_t> fallback_simulation_distance{};
    std::optional<std::int32_t> fallback_max_players{};
    std::optional<bool> fallback_online_mode{};
    std::optional<bool> fallback_secure_chat{};
    std::optional<std::string> fallback_motd{};
    /// Optional protocol codec provider. Empty keeps the built-in 777 codec
    /// for net-only tests.
    std::shared_ptr<protocol_codec> protocol{};
    /// Optional typed event bus for the server extension hooks. When set, the
    /// network layer dispatches `hooks::packet_filter` as a `decide` gate
    /// before packet state handlers and runs the player movement/teleport pose
    /// transforms as `pipeline` events whose final value is passed to the
    /// movement/teleport callbacks; command interception is dispatched by the
    /// command bridge.
    refrain::core::events::typed_bus *hook_events{nullptr};
    /// Generated registry/tag catalog (JSON). Empty disables registry sync.
    std::string registry_catalog_path{};
    /// Pre-encoded `level_chunk_with_light` bodies around the spawn point.
    std::shared_ptr<const std::vector<std::vector<std::byte>>> spawn_chunks{};
    /// Keys the client holds this tick, delivered on the simulation thread.
    player_input_handler input{};
    /// Flight toggle the client requested; the gameplay layer decides whether
    /// the mode allows it.
    flight_handler flight{};
    /// Position a client confirmed after a server teleport.
    teleport_confirm_handler teleport_confirm{};
    /// Policy for the confirmed pose: vanilla validates the reported pose
    /// after snapping to the server pose; hardened ignores the reported
    /// position and keeps only the reported rotation.
    teleport_confirmation_mode teleport_confirmation{
        teleport_confirmation_mode::vanilla};
    /// Selected hotbar slot of a play connection, `0..8`, delivered on the
    /// simulation thread. The gameplay layer mirrors it onto the player record;
    /// the break rules read the held tool from that slot.
    held_slot_handler held_slot{};
    /// The three block-break actions of `player_action`, delivered on the
    /// simulation thread. START begins a break, STOP reports that the client
    /// believes the block is finished, ABORT drops the progress. The network
    /// layer acknowledges the packet sequence for all of them on its own; the
    /// gameplay layer owns the progress state and the world change.
    break_action_handler start_destroy_block{};
    break_action_handler stop_destroy_block{};
    break_action_handler abort_destroy_block{};
    /// Called on the simulation thread for a block placement.
    std::function<bool(std::uint64_t, std::int32_t, std::int32_t, std::int32_t)>
        place_block{};
    /// Initial `resource_pack_push` announcement the server delivers, produced
    /// by the content layer from the composed pack. Empty delivers no pack.
    /// The network layer publishes it to connections and reacts to
    /// acknowledgements; only the content layer knows which packs are mounted,
    /// so it also calls `set_resource_pack` on reload, which is the only moment
    /// a pack's identity can change.
    std::optional<resource_pack_announcement> resource_pack{};
    /// Optional online-mode session verifier. When set, the server does not
    /// create the HTTP session client, which makes online login testable
    /// without the Mojang service.
    session_verifier verify_session{};
    /// Optional online-mode RSA keypair. Empty generates a fresh keypair at
    /// start; an embedding or a test that drives the encrypted login itself
    /// supplies the keypair so it knows the public key the client must encrypt
    /// to.
    std::optional<rsa_keypair> session_keypair{};
    /// Monotonic time source in nanoseconds used for packet timestamps,
    /// keepalive scheduling and the idle timeout. Empty uses the steady clock.
    /// The callable is invoked from the I/O thread and the simulation thread,
    /// so an injected clock must be thread-safe; a test advances it to make a
    /// timeout pass without sleeping.
    std::function<std::int64_t()> now_ns{};
};

/// Minimal protocol server. It currently answers the status/list ping and
/// rejects login with a disconnect; the login/configuration/play state machine
/// is added on top of the same transport and connection table.
class server {
  public:
    /// Start with runtime inputs and the `network` namespace view. The view is
    /// read once; later configuration changes require a restart unless the
    /// host re-applies them.
    [[nodiscard]] static auto start(server_inputs inputs,
                                    core::config::view config)
        -> result<std::unique_ptr<server>>;
    ~server();

    server(const server &) = delete;
    auto operator=(const server &) -> server & = delete;

    /// Stop the transport, release the connection table and deliver the
    /// lifecycle events that were still queued. Call it after `tick()` is no
    /// longer running.
    void stop() noexcept;
    /// Submit connection-scoped asynchronous work to the connection's bounded
    /// task group. Returns `not_found` for an unknown or closed connection,
    /// `cancelled` when the connection is closing, `limit_exceeded` when the
    /// per-connection task or buffered-byte budget is exhausted, and
    /// `invalid_argument` for empty work. Closing or erasing the connection
    /// cancels, drains and retires its task group before effects or session
    /// state are released; suspended task frames are destroyed before stop
    /// returns and completion callbacks of retired work are discarded. A task
    /// body still executing when the grace window expires is waited for until
    /// it reaches an await point or returns, so a blocking body extends close
    /// past the configured grace.
    [[nodiscard]] auto submit_connection_task(
        std::uint64_t connection_id,
        std::function<montage::task(montage::task_context &)> work,
        std::function<void(refrain::status)> completion = {},
        std::size_t buffered_bytes = 0) -> refrain::status;
    /// Upper bound on the join events one `tick()` applies. A join storm
    /// queues far more than this; applying all of them would make the tick's
    /// work grow with the number of connections logging in at once, so the
    /// remaining events keep their order and are delivered by later ticks.
    /// Sixty-four joins drain a thousand-connection storm in at most sixteen
    /// ticks while keeping the per-tick announcement bounded.
    static constexpr std::size_t max_joins_per_tick{64};

    /// Deliver the lifecycle events and the play packets that arrived since
    /// the previous call. Must be called on the simulation thread:
    /// login/configuration handling stays on the I/O thread, and play packets
    /// and lifecycle callbacks are applied here.
    void tick();
    [[nodiscard]] auto local_port() const -> std::uint16_t;

    /// Send one already encoded body (packet id included) to several
    /// connections. The body is encoded once and the frame is shared, so one
    /// announcement for a whole cohort costs one compression instead of one
    /// per recipient. Unknown or closed connections are skipped.
    void send_raw_many(std::span<const std::uint64_t> connections,
                       std::span<const std::byte> body);

    /// Publish the world clock and weather the next login burst sends.
    /// Thread-safe: the runtime calls it from the simulation thread while an
    /// I/O thread may be completing a login.
    void set_world_state(const world_state_snapshot &state);

    /// Encode the current world clock as one `set_time` packet body (packet id
    /// included), or an empty vector when the world clock registry is missing.
    [[nodiscard]] auto encode_world_time() const -> std::vector<std::byte>;

    /// Broadcast the current world clock to every play connection.
    void broadcast_world_time();

    /// Broadcast one game event (rain, thunder, level start) to every play
    /// connection.
    void broadcast_game_event(std::uint8_t event, float value);

    /// Drain viewport changes observed since the previous call.
    [[nodiscard]] auto take_chunk_view_requests()
        -> std::vector<chunk_view_request>;

    /// Tell the client to drop one chunk from its cache.
    void send_forget_chunk(std::uint64_t connection, std::int32_t chunk_x,
                           std::int32_t chunk_z);

    /// Send one chunk batch (bodies include their packet id). `update_center`
    /// also emits `set_chunk_cache_center`; an empty batch with a center
    /// update is valid.
    void send_chunk_batch(std::uint64_t connection, std::int32_t chunk_x,
                          std::int32_t chunk_z,
                          std::span<const std::vector<std::byte>> packets,
                          bool update_center);

    /// Connections currently in play (closed connections excluded), in
    /// ascending connection id order.
    [[nodiscard]] auto active_connections() const -> std::vector<std::uint64_t>;

    /// Bytes still queued for one connection. Optional updates skip a client
    /// that is this far behind.
    [[nodiscard]] auto backlog(std::uint64_t connection) const -> std::size_t;

    /// Cumulative counters since `start`.
    [[nodiscard]] auto stats() const -> server_stats;

    /// Drain container clicks observed since the previous call.
    [[nodiscard]] auto take_container_clicks()
        -> std::vector<container_click_event>;
    [[nodiscard]] auto take_container_closes()
        -> std::vector<container_close_event>;
    [[nodiscard]] auto take_creative_slots()
        -> std::vector<creative_slot_event>;

    /// Re-send the tab header/footer to every play connection or one
    /// connection after the session view changed.
    void refresh_tab();
    void refresh_tab(std::uint64_t connection);

    /// Send an already encoded packet body (packet id included) to one
    /// connection. Used by the session/gameplay layer.
    void send_raw(std::uint64_t connection, std::span<const std::byte> body);
    /// Broadcast an encoded body to every play connection except `except`.
    void broadcast_raw(std::span<const std::byte> body,
                       std::uint64_t except = 0);

    /// Re-send the command tree to every play connection or one connection.
    /// Call after the gameplay bridge changes commands or permissions.
    void resend_commands();
    void resend_commands(std::uint64_t connection);

    /// Update the world difficulty and notify every play connection.
    /// Hardcore only affects the next login handshake.
    void set_difficulty(std::uint32_t difficulty, bool locked = false);
    void set_hardcore(bool hardcore);

    /// Send one system chat message to a connection. The message carries a
    /// translation key and its dynamic arguments, so a client shows it in the
    /// recipient's language; text a player wrote stays an unmodified argument.
    /// An empty message sends nothing.
    void send_system_chat(std::uint64_t connection,
                          const player_message &message);
    /// Send one system chat message to every play connection, in ascending
    /// connection id order.
    void broadcast_system_chat(const player_message &message);

    /// Change the resource-pack announcement the server delivers. An empty
    /// announcement withdraws the current pack from every connection that
    /// received it; a new one replaces it, which pops the previous pack before
    /// pushing the new one so a client never renders two overlays. A connection
    /// already past configuration gets the change in the play state, one still
    /// configuring gets it in configuration, and a connection that has not
    /// reached configuration yet receives the current announcement as usual.
    /// Called on the simulation thread by the content layer after it composes a
    /// pack; delivery order across connections follows ascending connection id,
    /// so the call is deterministic for a given connection set.
    void set_resource_pack(std::optional<resource_pack_announcement> pack);

    struct player_name {
        std::uint64_t connection{0};
        std::string name{};
    };

    /// Snapshot of players currently in play, in ascending connection id order.
    [[nodiscard]] auto player_names() const -> std::vector<player_name>;

    /// Push a gameplay-owned game mode change. The network layer updates its
    /// cached value, sends abilities to the target and broadcasts the player
    /// info entry. No configuration is read or written.
    void set_player_game_mode(std::uint64_t connection, game_mode mode);

    /// Teleport one client to a server-chosen position. Sends the
    /// `player_position` packet with a fresh teleport id and marks the
    /// connection as awaiting the client's acknowledgement.
    void teleport_player(std::uint64_t connection, double x, double y, double z,
                         float yaw, float pitch);

    /// Send one `set_health` update (health, food level, saturation).
    void send_player_health(std::uint64_t connection, float health,
                            std::int32_t food, float saturation);

    /// Send one `set_experience` update (progress, level, total points).
    void send_player_experience(std::uint64_t connection, float progress,
                                std::int32_t level, std::int32_t total);

    /// Send one `player_combat_kill` packet: the death screen and its message.
    void send_player_combat_kill(std::uint64_t connection,
                                 std::int32_t entity_id,
                                 const player_message &message);

    /// Send one entity event (hurt, death, permission level) for an entity.
    void send_entity_event(std::uint64_t connection, std::int32_t entity_id,
                           std::uint8_t event);

    /// Send one `block_destruction` packet: the destroy-stage animation of a
    /// block, owned by the entity that is mining it. The stage is the packet's
    /// progress field; `0..9` animate and anything else removes the animation.
    void send_block_destroy_stage(std::uint64_t connection,
                                  std::int32_t entity_id, std::int32_t x,
                                  std::int32_t y, std::int32_t z,
                                  std::int32_t stage);

    /// Send a full container snapshot (player inventory uses container 0).
    void send_container_content(std::uint64_t connection,
                                std::int32_t container_id,
                                std::int32_t state_id,
                                std::span<const item_stack> items,
                                const item_stack &carried);

    /// Send one container slot update.
    void send_container_set_slot(std::uint64_t connection,
                                 std::int32_t container_id,
                                 std::int32_t state_id, std::int16_t slot,
                                 const item_stack &item);

    /// Send the stack held on the cursor. Carried stacks have no container
    /// slot and no state id on the wire.
    void send_cursor_item(std::uint64_t connection, const item_stack &item);

  private:
    struct impl;
    explicit server(std::unique_ptr<impl> state);

    std::unique_ptr<impl> impl_;
};

} // namespace refrain::net
