// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

// Public handoff surface for first-party mods; symbols stay in refrain::server.

#include <refrain/contracts/services/permissions_abi.h>
#include <refrain/contracts/services/sim_abi.h>
#include <refrain/contracts/services/storage_abi.h>
#include <refrain/contracts/services/world_abi.h>
#include <refrain/contracts/services/world_migration_abi.h>
#include <refrain/core/error.hpp>
#include <refrain/core/event.hpp>
#include <refrain/data/checksum.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/sim/world_clock.hpp>
#include <refrain/world/maintenance.hpp>
#include <refrain/world/model.hpp>
#include <refrain/world/store.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace refrain::kernel {
class service_registry;
} // namespace refrain::kernel

namespace refrain::permissions {
class admin;
} // namespace refrain::permissions

namespace refrain::server {

/// Datapack inputs of the spawn-area fill. Kept beside the port because the
/// fill is one of the port operations a provider may own.
struct world_bootstrap_config {
    /// Datapack `data` directory the generator reads.
    std::string data_root{};
    /// Extracted structure templates; an empty root still generates
    /// procedural pieces and features.
    std::string templates_root{};
    std::int64_t seed{0};
    /// Chunk radius around the spawn chunk. Zero generates the spawn chunk
    /// only.
    std::int32_t radius{3};
    /// Generator workers; zero selects the hardware concurrency.
    std::size_t workers{0};
};

/// The active providers of the three services the runtime ticks over, plus
/// optional providers the runtime consults outside the tick (world migration
/// and permissions), and their ids. The vtables decide which port
/// implementation the runtime selects, through the capability calls each
/// provider answers; the ids are recorded for operator messages only.
///
/// A handle is null when the composition has no active provider for that
/// service. The pointers stay valid for the lifetime of the mod host, which
/// outlives the tick loop.
struct server_service_handles {
    const refrain_services_world_vtable *world{nullptr};
    void *world_self{nullptr};
    const refrain_services_sim_vtable *sim{nullptr};
    void *sim_self{nullptr};
    const refrain_services_storage_vtable *storage{nullptr};
    void *storage_self{nullptr};
    /// Active provider ids (`refrain.world.vanilla`, ...). Empty when the
    /// service is inactive.
    std::string world_provider{};
    std::string sim_provider{};
    std::string storage_provider{};
    /// Committed registry generation of each cached table, as read by the
    /// composition root's generation-aware query. Zero means the caller
    /// assembled the struct without a registry query (an embedder or a test),
    /// so there is no generation to validate. The tick loop validates the
    /// non-zero stamps at every composition boundary: these services are
    /// restart-required, so a changed generation means the running
    /// composition no longer owns the tables the loop holds and the loop must
    /// not call them.
    std::uint64_t world_generation{0};
    std::uint64_t sim_generation{0};
    std::uint64_t storage_generation{0};
    /// Optional `refrain:world.migration` provider. Null when the composition
    /// selects none: the open path then refuses a world recorded with a data
    /// version this build does not read, instead of interpreting it with the
    /// wrong schema. The vtable and `self` stay valid for the lifetime of the
    /// mod host.
    const refrain_services_world_migration_vtable *migration{nullptr};
    void *migration_self{nullptr};
    std::string migration_provider{};
    /// Generation of the migration table. It is only read before the tick loop
    /// starts, so the loop does not validate it.
    std::uint64_t migration_generation{0};
    /// Optional `refrain:permissions` provider. It is a chain base, so the
    /// active provider is the resolver the command layer queries; the runtime
    /// uses it to build the command permission filter and to invalidate the
    /// command-tree cache when the policy revision changes. Null when the
    /// composition has no permission service, in which case commands fall back
    /// to their declared op levels.
    const refrain_services_permissions_vtable *permissions{nullptr};
    void *permissions_self{nullptr};
    std::string permissions_provider{};
    /// Management surface of the active base resolver, when it is the built-in
    /// provider. The runtime hands it to the command layer so `/permissions`
    /// can change and persist the policy; null when the composition has no
    /// built-in permission provider.
    refrain::permissions::admin *permissions_admin{nullptr};
    /// Committed registry generation of the permission table at boot.
    std::uint64_t permissions_generation{0};
};

/// Which implementation of `world_port` the runtime uses.
enum class world_port_choice : std::uint8_t {
    /// First-party in-process provider: the runtime owns the `sim::world`
    /// directly and its hot paths take no contract hop.
    direct = 0,
    /// Any other registered provider: every port call goes through the
    /// `refrain:world` / `refrain:sim` / `refrain:storage` ABI.
    contract = 1,
};

/// Read-only projection of one player record, as the sim provider hands it to
/// the runtime. The provider owns the authoritative record; the port copies the
/// fields out of the borrowed view, so the runtime never holds a pointer into
/// the provider's table across calls. The projection has no inventory: item
/// operations are a separate contract surface.
struct player_projection {
    /// Network connection that owns the player, or `sim::synthetic_connection`.
    std::uint64_t connection{0};
    /// Profile uuid in wire byte order; zero when the record has none.
    std::array<std::uint8_t, sim::profile_uuid_size> profile_id{};
    std::string name{};
    std::string world{};
    sim::entity_id entity_id{0};
    double x{0.0};
    double y{0.0};
    double z{0.0};
    float yaw{0.0F};
    float pitch{0.0F};
    bool on_ground{false};
    std::uint32_t game_mode{0};
    float health{20.0F};
    std::int32_t view_distance{10};
    bool client_driven{false};
    bool dead{false};
    /// Hunger points, 0..20.
    std::int32_t food_level{20};
    /// Saturation points, 0..food_level.
    float saturation{5.0F};
    /// Progress toward the next experience level, 0..1.
    float experience_progress{0.0F};
    /// Experience level.
    std::int32_t experience_level{0};
    /// Total experience points accumulated.
    std::int32_t total_experience{0};
    /// Connection of the player that dealt the last damaging hit, or zero for
    /// environmental damage.
    std::uint64_t last_attacker{0};
    /// Damage source of the last hit (`sim::damage_source` value).
    std::uint32_t last_damage{0};
    /// Selected hotbar slot, 0..8.
    std::uint8_t selected_slot{0};
};

/// Outcome of one reported movement through the port. A corrected report
/// leaves the provider's authoritative pose in the result.
struct player_move_outcome {
    bool corrected{false};
    double x{0.0};
    double y{0.0};
    double z{0.0};
    float yaw{0.0F};
    float pitch{0.0F};
    std::int32_t view_distance{10};
};

/// Read-only projection of one live runtime entity.
struct entity_projection {
    sim::entity_id id{0};
    std::string type{};
    double x{0.0};
    double y{0.0};
    double z{0.0};
};

/// Clock and weather projection of the overworld level.
struct clock_projection {
    sim::clock_snapshot clock{};
    sim::weather_snapshot weather{};
};

/// The world operations the runtime performs while it boots and ticks.
///
/// This is a port, not a copy of `sim::world`: a method exists here because
/// the runtime, the console, the maintenance service or the chunk pipeline
/// calls it. Operations the runtime never performs stay on `sim::world`.
///
/// Accessors that expose process-local state (`players`, `registry`, `items`,
/// `entities`, `clock`) return null when the implementation has no in-process
/// world to expose; callers treat null as "not available" rather than
/// dereferencing it. The tick loop and its commands read the projections and
/// state calls below instead of these views. `events()` returns the world's
/// own bus on the direct port and a port-owned bus fed by the provider's
/// optional event listener on the contract port; it is null when the provider
/// does not publish events. A port that cannot boot the runtime fails in
/// `open()` or `level()` with a message naming the missing contract surface.
class world_port {
  public:
    world_port() = default;
    world_port(const world_port &) = delete;
    auto operator=(const world_port &) -> world_port & = delete;
    world_port(world_port &&) = delete;
    auto operator=(world_port &&) -> world_port & = delete;
    virtual ~world_port() = default;

    // --- lifecycle ---------------------------------------------------------

    /// Open (or adopt) the world at `path`. A port owns whatever it opens and
    /// releases it in `close()`.
    [[nodiscard]] virtual auto open(std::string_view path) -> status = 0;

    /// Release the world. Idempotent; a dirty world must be flushed first.
    virtual void close() noexcept = 0;

    /// Level projection the runtime reads for seed, spawn, game mode,
    /// difficulty and the empty-world decision. It is a read: the port never
    /// exposes the level directory to a provider.
    [[nodiscard]] virtual auto level() -> result<world::level_projection> = 0;

    [[nodiscard]] virtual auto loaded_chunks() const noexcept
        -> std::size_t = 0;

    /// Storage compression settings the runtime applies while it boots. A port
    /// whose provider does not apply compression settings configures nothing
    /// and reports success; the port implementation decides how the skip is
    /// reported to the operator. A provider that accepts the call and rejects
    /// the value returns an error.
    [[nodiscard]] virtual auto set_zstd_level(int level) -> status = 0;
    [[nodiscard]] virtual auto set_zstd_policy(const sim::zstd_policy &policy)
        -> status = 0;
    /// Effective zstd level the world stores chunks with, or nullopt when the
    /// port's provider applies no compression settings.
    [[nodiscard]] virtual auto zstd_level() const noexcept
        -> std::optional<int> = 0;

    virtual void seed(std::uint64_t value) noexcept = 0;
    virtual void set_item_table(sim::item_table table) = 0;
    /// Install the content block-light table before any column is loaded.
    /// A port whose provider cannot accept the table returns an error so the
    /// runtime does not silently run with the fallback table.
    [[nodiscard]] virtual auto
    set_block_light_table(sim::block_light_table table) -> status = 0;

    // --- in-process state --------------------------------------------------

    [[nodiscard]] virtual auto players() noexcept -> sim::player_table * = 0;
    [[nodiscard]] virtual auto registry() noexcept -> sim::block_registry * = 0;
    [[nodiscard]] virtual auto events() noexcept -> core::events::bus * = 0;
    [[nodiscard]] virtual auto items() const noexcept
        -> const sim::item_table * = 0;
    [[nodiscard]] virtual auto entities() const noexcept
        -> const std::map<sim::entity_id, sim::entity_state> * = 0;

    /// In-process simulation for operations that need the live object, such
    /// as the generated entity source of the chunk streamer. Null for a port
    /// whose provider keeps the simulation elsewhere; those optional views
    /// stay empty.
    [[nodiscard]] virtual auto sim_world() noexcept -> sim::world * {
        return nullptr;
    }
    [[nodiscard]] virtual auto sim_world() const noexcept
        -> const sim::world * {
        return nullptr;
    }

    // --- chunk tickets -----------------------------------------------------

    [[nodiscard]] virtual auto add_ticket(sim::chunk_pos pos,
                                          sim::ticket_kind kind) -> status = 0;
    [[nodiscard]] virtual auto ticket_count(sim::chunk_pos pos) const noexcept
        -> std::size_t = 0;

    // --- chunk residency ---------------------------------------------------

    /// Record a residency ticket without requiring the column to exist yet.
    /// A port whose provider implements no residency calls keeps the default,
    /// which reports `unsupported` and leaves the chunk pipeline's residency
    /// policy off.
    [[nodiscard]] virtual auto hold_ticket(sim::chunk_pos pos,
                                           sim::ticket_kind kind) -> status;

    /// Release one residency ticket. Default: `unsupported`, like
    /// `hold_ticket()`.
    [[nodiscard]] virtual auto remove_ticket(sim::chunk_pos pos) -> status;

    /// Flush every dirty column of `positions` and drop them from memory. A
    /// single store commit is made for the whole batch when `commit` is true;
    /// false writes the records without publishing the store index, so the
    /// caller can let the normal commit points (autosave, save, shutdown)
    /// cover them. Default: `unsupported`, like `hold_ticket()`.
    [[nodiscard]] virtual auto
    unload_chunks(std::span<const sim::chunk_pos> positions, bool commit)
        -> status;

    /// Loaded column positions in ascending position order. Empty for a port
    /// whose provider exposes no residency projection.
    [[nodiscard]] virtual auto resident_chunks() const
        -> std::vector<sim::chunk_pos>;

    /// Loaded columns that hold no ticket, in ascending position order. This is
    /// the residency sweep's input. Empty for a port whose provider exposes no
    /// residency projection.
    [[nodiscard]] virtual auto unticketed_chunks() const
        -> std::vector<sim::resident_column>;

    /// True when `hold_ticket()`, `remove_ticket()` and `unload_chunks()`
    /// reach a provider side column store, so the chunk pipeline can enforce a
    /// residency bound. False skips the policy entirely.
    [[nodiscard]] virtual auto controls_residency() const noexcept -> bool;

    // --- players -----------------------------------------------------------

    /// Number of player records. A port whose provider implements no player
    /// projection reports `unsupported` naming this operation instead of
    /// returning an empty table.
    [[nodiscard]] virtual auto player_count() -> result<std::uint32_t> = 0;

    /// One player record by index, in ascending entity id order. The order is
    /// the order the state hash covers, so a caller that walks the whole
    /// projection hashes every player in the same sequence.
    [[nodiscard]] virtual auto player_at(std::uint32_t index)
        -> result<player_projection> = 0;

    /// One player record by connection. A packet names a connection, not a
    /// table index, so this is the lookup a packet-driven path uses to refresh
    /// a single record after a write.
    [[nodiscard]] virtual auto player(std::uint64_t connection)
        -> result<player_projection> = 0;

    /// One player record by entity id. Used by gameplay rules that hold the
    /// target entity id from a packet and must validate the victim's pose and
    /// state.
    [[nodiscard]] virtual auto player_by_entity(sim::entity_id id)
        -> result<player_projection> = 0;

    /// Register a player and allocate its entity id.
    [[nodiscard]] virtual auto
    add_player(sim::player_table::registration record)
        -> result<sim::entity_id> = 0;

    /// Remove the player owned by `connection`; false when it owns none.
    [[nodiscard]] virtual auto remove_player(std::uint64_t connection)
        -> result<bool> = 0;

    /// Set position and rotation in one call, leaving velocity untouched. This
    /// is the session's movement update: a movement packet carries both.
    [[nodiscard]] virtual auto set_player_transform(std::uint64_t connection,
                                                    double x, double y,
                                                    double z, float yaw,
                                                    float pitch) -> status = 0;

    /// Validate one reported movement and return the provider's authoritative
    /// pose. The provider applies its own reach and collision rules.
    [[nodiscard]] virtual auto
    submit_player_move(std::uint64_t connection, double x, double y, double z,
                       float yaw, float pitch, bool on_ground)
        -> result<player_move_outcome> = 0;

    /// Set position and clear velocity and the ground flag: the teleport
    /// semantics the console move command uses.
    [[nodiscard]] virtual auto set_player_position(std::uint64_t connection,
                                                   double x, double y, double z)
        -> status = 0;

    /// Replace the view distance the provider keeps for the player.
    [[nodiscard]] virtual auto
    set_player_view_distance(std::uint64_t connection, std::int32_t distance)
        -> status = 0;

    /// Move by a relative offset with the provider's collision response; false
    /// when the move was fully blocked.
    [[nodiscard]] virtual auto move_player(std::uint64_t connection, double dx,
                                           double dy, double dz)
        -> result<bool> = 0;

    /// Make the player jump when it stands on the ground.
    [[nodiscard]] virtual auto jump(std::uint64_t connection) -> status = 0;

    /// Set hunger points and clamp saturation to the new level. A level
    /// outside 0..20 is `invalid_argument`.
    [[nodiscard]] virtual auto set_player_food(std::uint64_t connection,
                                               std::int32_t food_level)
        -> status = 0;

    /// Add experience points and return the resulting experience level.
    [[nodiscard]] virtual auto add_player_experience(std::uint64_t connection,
                                                     std::int32_t points)
        -> result<std::int32_t> = 0;

    [[nodiscard]] virtual auto set_player_on_ground(std::uint64_t connection,
                                                    bool value) -> status = 0;
    [[nodiscard]] virtual auto set_player_health(std::uint64_t connection,
                                                 float health) -> status = 0;
    [[nodiscard]] virtual auto set_player_game_mode(std::uint64_t connection,
                                                    std::uint32_t mode)
        -> status = 0;
    [[nodiscard]] virtual auto set_player_input(std::uint64_t connection,
                                                std::uint8_t flags)
        -> status = 0;
    [[nodiscard]] virtual auto set_player_flying(std::uint64_t connection,
                                                 bool value) -> status = 0;
    [[nodiscard]] virtual auto
    set_player_selected_slot(std::uint64_t connection, std::uint8_t slot)
        -> status = 0;
    [[nodiscard]] virtual auto damage_player(std::uint64_t connection,
                                             std::uint32_t source, float amount,
                                             std::uint64_t attacker)
        -> result<bool> = 0;
    [[nodiscard]] virtual auto respawn_player(std::uint64_t connection,
                                              double x, double y, double z,
                                              float yaw, float pitch)
        -> status = 0;

    /// Resolve the provider-side simulation settings the runtime reads from
    /// the level record.
    [[nodiscard]] virtual auto
    set_spawn_point(const sim::world::spawn_point &point) -> status = 0;
    [[nodiscard]] virtual auto set_difficulty(std::uint32_t value)
        -> status = 0;
    [[nodiscard]] virtual auto set_hardcore(bool value) -> status = 0;

    // --- inventory ---------------------------------------------------------

    [[nodiscard]] virtual auto add_item(std::uint64_t connection,
                                        std::string_view item,
                                        std::uint32_t count = 1) -> status = 0;
    [[nodiscard]] virtual auto remove_item(std::uint64_t connection,
                                           std::string_view item,
                                           std::uint32_t count = 1)
        -> result<bool> = 0;
    [[nodiscard]] virtual auto damage_item(std::uint64_t connection,
                                           std::size_t index,
                                           std::uint32_t amount = 1)
        -> result<sim::damage_result> = 0;
    /// Full copy of one player's inventory in slot order.
    [[nodiscard]] virtual auto player_inventory(std::uint64_t connection)
        -> result<std::vector<sim::item_stack>> = 0;
    /// One inventory stack by slot index. A missing player is `not_found`, an
    /// index past the inventory is `invalid_argument`.
    [[nodiscard]] virtual auto player_inventory_at(std::uint64_t connection,
                                                   std::size_t index)
        -> result<sim::item_stack> = 0;
    [[nodiscard]] virtual auto
    set_player_inventory_slot(std::uint64_t connection, std::size_t index,
                              const sim::item_stack &stack) -> status = 0;

    // --- entities ----------------------------------------------------------

    [[nodiscard]] virtual auto spawn_entity(std::string_view type, double x,
                                            double y, double z)
        -> result<sim::entity_id> = 0;
    [[nodiscard]] virtual auto remove_entity(sim::entity_id id) -> bool = 0;
    /// Number of live runtime entities. A port whose provider implements no
    /// entity projection reports `unsupported` naming the operation.
    [[nodiscard]] virtual auto entity_count() -> result<std::uint32_t> = 0;
    /// One live entity by index in ascending entity id order.
    [[nodiscard]] virtual auto entity_at(std::uint32_t index)
        -> result<entity_projection> = 0;

    // --- blocks ------------------------------------------------------------

    [[nodiscard]] virtual auto
    block_at(const sim::block_pos &pos) const noexcept
        -> sim::block_state_id = 0;
    [[nodiscard]] virtual auto set_block(const sim::block_pos &pos,
                                         sim::block_state_id value)
        -> status = 0;
    /// Apply a batch and publish the block event the world bus carries. The
    /// contract implementation forwards to `refrain:sim`'s `set_blocks`, which
    /// publishes the same event itself.
    [[nodiscard]] virtual auto
    set_blocks(std::span<const sim::block_change> changes)
        -> result<std::size_t> = 0;
    [[nodiscard]] virtual auto block_key(sim::block_state_id id) const
        -> std::string_view = 0;
    [[nodiscard]] virtual auto intern_block(std::string key)
        -> result<sim::block_state_id> = 0;
    [[nodiscard]] virtual auto block_state_count() const noexcept
        -> std::size_t = 0;
    /// True when the column that holds the block is resident in this port's
    /// world. A gameplay rule that must not act on a column the runtime has not
    /// loaded (block breaking is the first one) asks this instead of loading
    /// the column as a side effect of reading one block. A port whose provider
    /// exposes no residency query reports true, leaving the decision to the
    /// provider's `block_at`.
    [[nodiscard]] virtual auto
    column_loaded(const sim::chunk_pos &pos) const noexcept -> bool {
        static_cast<void>(pos);
        return true;
    }

    // --- chunks ------------------------------------------------------------

    /// Load (or adopt) a column and return the runtime view the packet encoder
    /// reads. Invalidated by `close()`/`rebuild_palette()`.
    [[nodiscard]] virtual auto chunk_load(const sim::chunk_pos &pos)
        -> result<sim::chunk *> = 0;

    /// Adopt a generated column into the runtime world.
    [[nodiscard]] virtual auto chunk_insert(const sim::chunk_pos &pos,
                                            sim::storage_chunk column)
        -> result<sim::chunk *> = 0;

    /// Persist one storage record and commit the store. Used by the spawn-area
    /// fill, which writes columns before the runtime world holds them.
    [[nodiscard]] virtual auto write_chunk(const sim::chunk_pos &pos,
                                           const sim::storage_chunk &column)
        -> status = 0;
    [[nodiscard]] virtual auto commit() -> status = 0;
    [[nodiscard]] virtual auto chunk_stored(const sim::chunk_pos &pos)
        -> result<bool> = 0;

    // --- snapshots and store maintenance -----------------------------------

    /// Capture dirty columns on the simulation thread. A contract provider
    /// returns lightweight descriptors that the writer encodes later; a
    /// missing or failed snapshot path is an error, not an empty success. A
    /// caller that drops a returned batch without `write_pending()` must call
    /// `discard_pending()` so provider-side captures are released.
    [[nodiscard]] virtual auto snapshot_pending()
        -> result<std::vector<sim::pending_snapshot>> = 0;
    [[nodiscard]] virtual auto
    write_pending(std::span<const sim::pending_snapshot> pending)
        -> result<std::vector<sim::snapshot_entry>> = 0;
    /// Release provider-side captures referenced by `pending` without
    /// writing them. The default is a no-op because a direct snapshot owns
    /// its detached column; a provider that captures behind opaque tokens
    /// frees them here when a batch is rejected or discarded.
    virtual void
    discard_pending(std::span<const sim::pending_snapshot> pending) noexcept {
        static_cast<void>(pending);
    }
    virtual void
    mark_clean(std::span<const sim::snapshot_entry> snapshot) noexcept = 0;
    [[nodiscard]] virtual auto flush() -> status = 0;
    [[nodiscard]] virtual auto compact_stores()
        -> result<world::world_compact> = 0;
    [[nodiscard]] virtual auto compact_regions(std::uint64_t min_bytes,
                                               std::uint32_t garbage_percent)
        -> result<std::size_t> = 0;
    [[nodiscard]] virtual auto rebuild_palette(unsigned threads)
        -> result<world::palette_maintenance_report> = 0;
    [[nodiscard]] virtual auto store_valid() const noexcept -> bool = 0;

    // --- tick, hash, gameplay settings -------------------------------------

    virtual void tick() noexcept = 0;
    [[nodiscard]] virtual auto ticks() const noexcept -> std::int64_t = 0;

    // --- clock, weather and pending updates --------------------------------

    /// In-process clock and weather. Null for a port whose provider keeps time
    /// elsewhere; callers use `read_clock()` and the mutators below instead.
    [[nodiscard]] virtual auto clock() noexcept -> sim::world_clock * {
        return nullptr;
    }
    [[nodiscard]] virtual auto clock() const noexcept
        -> const sim::world_clock * {
        return nullptr;
    }

    /// Read the overworld clock and weather snapshot through the provider's
    /// state call. A port whose provider exposes only an in-process clock
    /// returns it from `clock()` and serves this call from the same state.
    [[nodiscard]] virtual auto read_clock() -> result<clock_projection> = 0;
    /// Move the daylight clock to `ticks` and reset its fractional carry.
    [[nodiscard]] virtual auto set_clock_ticks(std::int64_t ticks)
        -> status = 0;
    /// Advance the daylight clock by `ticks` and reset its fractional carry.
    /// The total never drops below zero.
    [[nodiscard]] virtual auto add_clock_ticks(std::int64_t ticks)
        -> status = 0;
    /// Pause or resume the daylight clock.
    [[nodiscard]] virtual auto set_clock_paused(bool paused) -> status = 0;
    /// Set weather flags and transition timers. A negative duration is stored
    /// as zero so the state machine resamples that timer.
    [[nodiscard]] virtual auto
    set_weather(bool raining, bool thundering, std::int32_t clear_time,
                std::int32_t rain_duration, std::int32_t thunder_duration)
        -> status = 0;

    /// Light sections whose contents changed since the previous call, in
    /// section order. Empty for a port that cannot expose in-process light.
    [[nodiscard]] virtual auto take_light_changes()
        -> std::vector<sim::light_section_change> {
        return {};
    }

    /// Block mutations applied since the previous call, in application order.
    /// Empty for a port that cannot expose its in-process edits.
    [[nodiscard]] virtual auto take_block_edits()
        -> std::vector<sim::block_change> {
        return {};
    }
    [[nodiscard]] virtual auto state_hash() const -> data::digest32 = 0;

    [[nodiscard]] virtual auto read_gameplay()
        -> result<world::gameplay_settings> = 0;
    [[nodiscard]] virtual auto
    write_gameplay(const world::gameplay_settings &settings) -> status = 0;

    // --- spawn resolution and persistence ----------------------------------

    [[nodiscard]] virtual auto spawn_resolution_pending() -> result<bool> = 0;
    [[nodiscard]] virtual auto set_spawn_resolution_pending(bool pending)
        -> status = 0;
    /// False when the containing column is absent from the store.
    [[nodiscard]] virtual auto stored_spawn_free(const sim::block_pos &pos)
        -> result<std::optional<bool>> = 0;
    [[nodiscard]] virtual auto
    locate_surface_spawn(const sim::chunk_pos &center,
                         std::int32_t chunk_radius)
        -> result<std::optional<sim::world::surface_spawn>> = 0;
    [[nodiscard]] virtual auto write_spawn(std::int32_t x, std::int32_t y,
                                           std::int32_t z) -> status = 0;
    [[nodiscard]] virtual auto
    write_resolved_spawn(std::int32_t x, std::int32_t y, std::int32_t z)
        -> status = 0;

    // --- spawn-area fill ---------------------------------------------------

    /// Generate every column of the square around `center` that the store does
    /// not already hold. Safe to repeat after an interrupted start.
    [[nodiscard]] virtual auto
    fill_spawn_area(const world_bootstrap_config &config,
                    world::chunk_pos center) -> result<std::size_t> = 0;
};

/// True when the selected providers all declare, through their own contracts,
/// that the runtime may serve world operations on their in-process objects.
///
/// The answer comes from the capability calls of the active providers, never
/// from a provider id: a third-party implementation of any of the three
/// services selects the contract path by reporting what it actually does.
[[nodiscard]] auto
supports_direct_world_port(const server_service_handles &services) noexcept
    -> bool;

/// Validate the generation stamps of the provider tables the tick loop cached
/// in `services` against the committed registry.
///
/// A zero stamp means the struct was assembled without a registry query (an
/// embedder or a test) and is skipped. A non-zero stamp that is no longer the
/// committed generation of its `(service, instance)` slot means the running
/// composition no longer owns the table the loop holds: `refrain:world`,
/// `refrain:sim` and `refrain:storage` are restart-required, so there is no
/// hand-over contract and the loop must stop instead of calling a retired
/// provider. `refrain:world.migration` is checked only before the loop starts
/// and is not validated here.
[[nodiscard]] auto
validate_cached_providers(const server_service_handles &services,
                          const kernel::service_registry &registry) -> status;

/// The selection rule.
///
/// A provider set whose three contracts each declare an in-process object can
/// be served directly: the tick loop stays on that object and that store with
/// no per-operation ABI hop. Any set that does not declare it is reached
/// through the contract, because there is no in-process object to borrow. The
/// declaration, not a provider id, decides.
[[nodiscard]] auto
select_world_port(const server_service_handles &services) noexcept
    -> world_port_choice;

/// Build the port selected by `select_world_port`. The direct port owns the
/// `sim::world` it opens, so the caller keeps the returned port alive for as
/// long as the tick loop runs.
///
/// Cost of the two choices:
///  * direct: no ABI hop and no handle validation per operation; the port call
///    itself is one virtual dispatch, which devirtualization cannot remove
///    across the public boundary. The block, chunk and snapshot paths are
///    batched, so that is one dispatch per batch, not per block.
///  * contract: one ABI call per port operation plus the provider's own
///    bookkeeping. Process-local accessors (raw player tables, block
///    registries, in-process clocks and entity maps) return null on this path;
///    `events()` is a port-owned bus fed by the provider's optional event
///    listener. The item table is cached locally when the provider accepts
///    the item rules. The contract calls cover the runtime's block, chunk
///    payload, residency, deferred snapshot, maintenance, gameplay, spawn,
///    light-table, clock, player, entity and incremental block-edit and
///    light-change operations.
[[nodiscard]] auto make_world_port(const server_service_handles &services)
    -> std::unique_ptr<world_port>;

/// Build the contract port regardless of what the providers declare. A host
/// that wants ABI isolation even from a provider set sharing its in-process
/// objects uses this; `make_world_port` follows the declarations instead.
[[nodiscard]] auto
make_contract_world_port(const server_service_handles &services)
    -> std::unique_ptr<world_port>;

/// Wrap an already-open `sim::world` in the direct port. The caller keeps the
/// world alive for at least as long as the returned port; `open()` on it fails
/// because the port already holds a world.
[[nodiscard]] auto make_borrowed_world_port(sim::world &world)
    -> std::unique_ptr<world_port>;

/// Build the direct port regardless of what the providers declare. The port
/// opens and owns its own `sim::world`; the provider tables are not called. A
/// host that serves the tick loop from an in-process world of its own uses
/// this; `make_world_port` follows the declarations instead.
[[nodiscard]] auto make_direct_world_port() -> std::unique_ptr<world_port>;

} // namespace refrain::server
