// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// World port routing.
//
// The tick loop reads and writes the world through `server::world_port`.
// These tests pin both sides of the seam:
//  * the direct port forwards every operation to the in-process `sim::world`
//    without changing its result;
//  * the selection rule keeps that path for the first-party provider set and
//    picks the contract port for anything else;
//  * the contract port turns each operation into the matching
//    `refrain:world` / `refrain:sim` / `refrain:storage` call, proven by an
//    instrumented provider set the test swaps in (the same ids the gamepack
//    pins, different code);
//  * the contract port projects the level record the runtime boots from, and a
//    scripted world booted over it ticks to the same state hashes as the
//    direct port;
//  * the runtime refuses a composition whose provider does not answer that
//    projection instead of ignoring the replacement.

#include <refrain/builtin/image.hpp>
#include <refrain/command/command.hpp>
#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/services/sim.hpp>
#include <refrain/contracts/services/sim_abi.h>
#include <refrain/contracts/services/storage_abi.h>
#include <refrain/contracts/services/world.hpp>
#include <refrain/contracts/services/world_abi.h>
#include <refrain/core/config.hpp>
#include <refrain/core/error.hpp>
#include <refrain/core/log.hpp>
#include <refrain/data/checksum.hpp>
#include <refrain/data/vanilla.hpp>
#include <refrain/host/abi_bridge.hpp>
#include <refrain/kernel/service_registry.hpp>
#include <refrain/mod/discovery.hpp>
#include <refrain/mod/gamepack.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/server/chunk_packet.hpp>
#include <refrain/server/command_bridge.hpp>
#include <refrain/server/maintenance_service.hpp>
#include <refrain/server/player_store.hpp>
#include <refrain/server/server_runtime.hpp>
#include <refrain/server/world_port.hpp>
#include <refrain/session/play_session.hpp>
#include <refrain/sim/light.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/chunk_codec.hpp>
#include <refrain/world/create.hpp>
#include <refrain/world/model.hpp>
#include <refrain/world/store.hpp>

#include <boost/ut.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "net/test_protocol.hpp"
#include "support/direct_world_handles.hpp"
#include "support/scratch_directory.hpp"

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;
using boost::ut::operators::operator/;

namespace abi = refrain::contracts;
namespace host_abi = refrain::host::abi;
namespace command = refrain::command;
namespace data = refrain::data;
namespace kernel = refrain::kernel;
namespace mod = refrain::mod;
namespace server = refrain::server;
namespace sim = refrain::sim;
namespace world = refrain::world;
namespace test_support = refrain::test_support;

[[nodiscard]] auto read_text(const std::filesystem::path &path) -> std::string {
    std::ifstream in{path, std::ios::binary};
    return std::string{std::istreambuf_iterator<char>{in},
                       std::istreambuf_iterator<char>{}};
}

[[nodiscard]] auto count_occurrences(std::string_view text,
                                     std::string_view needle) -> std::size_t {
    std::size_t count{0};
    for (auto at{text.find(needle)}; at != std::string_view::npos;
         at = text.find(needle, at + needle.size())) {
        ++count;
    }
    return count;
}

/// Instrumented provider set. All three services share one `sim::world`, which
/// is what a correctly composed replacement would do at the process level.
struct recording_provider {
    sim::world *world{nullptr};
    std::uint64_t next_handle{1};
    std::string hash_hex{};
    /// Backing store for the borrowed projection string.
    std::string level_name{};
    /// The handle the runtime handed to each provider, so a test can prove
    /// that one store serves the whole composition.
    refrain_services_storage_storage_handle world_storage{};
    refrain_services_storage_storage_handle sim_storage{};
    refrain_core_handle_storage_world storage_world{};

    int world_opens{0};
    int world_closes{0};
    int world_block_reads{0};
    int world_block_writes{0};
    int world_chunks{0};
    int world_levels{0};
    int world_stored_checks{0};
    int world_loaded_checks{0};
    /// Compression settings the provider was asked to apply. An implementing
    /// provider records the exact value; a rejected value is not applied.
    int zstd_level_calls{0};
    int zstd_policy_calls{0};
    std::int32_t zstd_level_requested{0};
    std::int32_t effective_zstd_level{3};
    sim::zstd_policy zstd_policy_applied{};
    int sim_opens{0};
    int sim_set_blocks{0};
    int sim_ticks{0};
    int sim_spawns{0};
    /// Player-call counters, one per operation the contract appends for the
    /// player table.
    int sim_player_counts{0};
    int sim_player_reads{0};
    int sim_player_lookups{0};
    int sim_player_adds{0};
    int sim_player_removals{0};
    int sim_player_transforms{0};
    int sim_player_positions{0};
    int sim_player_view_distances{0};
    int sim_player_moves{0};
    int sim_player_jumps{0};
    int storage_opens{0};
    int storage_writes{0};
    int storage_syncs{0};
    int storage_level_writes{0};
    int world_tickets_added{0};
    int world_tickets_removed{0};
    int world_unloads{0};
    int world_resident_counts{0};
    int world_unticketed_counts{0};
    int world_payloads{0};
    int world_inserts{0};
    int world_block_keys{0};
    int world_interns{0};
    int world_state_counts{0};
    int world_snapshot_requests{0};
    int world_clean_marks{0};
    int world_revisions{0};
    int world_snapshot_captures{0};
    int world_snapshot_encodes{0};
    int world_snapshot_releases{0};
    int world_clock_states{0};
    int world_clock_reads{0};
    int world_clock_mutations{0};
    int world_light_tables{0};
    int world_dirty_checks{0};
    bool block_storage_writes{false};
    bool storage_write_waiting{false};
    bool release_storage_writes{false};
    std::mutex storage_gate_mutex{};
    std::condition_variable storage_gate_cv{};
    int world_compacts{0};
    int world_region_compacts{0};
    std::uint64_t world_region_min_bytes{0};
    std::uint32_t world_region_min_percent{0};
    int world_palette_rebuilds{0};
    std::uint32_t world_palette_threads{0};
    int world_seeds{0};
    int world_item_tables{0};
    int world_gameplay_reads{0};
    int world_gameplay_writes{0};
    int world_spawn_writes{0};
    int world_spawn_pending_writes{0};
    int world_spawn_checks{0};
    int world_spawn_locations{0};
    int sim_seeds{0};
    int sim_state_writes{0};
    int sim_items_added{0};
    int sim_items_removed{0};
    int sim_items_damaged{0};
    int sim_inventory_slots_read{0};
    int sim_inventory_slots_written{0};
    int sim_item_tables{0};
    int sim_light_tables{0};
    int sim_move_submits{0};
    int sim_player_entity_lookups{0};
    int sim_food_sets{0};
    int sim_experience_adds{0};
    int sim_entity_counts{0};
    int sim_entity_reads{0};
    int sim_block_edit_drains{0};
    int sim_light_drains{0};
    int sim_event_listeners{0};
    std::vector<refrain_services_world_resident_column> unticketed_columns{};
    std::vector<refrain_core_chunk_pos> resident_positions{};
    std::vector<std::byte> chunk_payload_bytes{};
    std::vector<std::vector<std::byte>> snapshot_bytes{};
    std::vector<refrain_services_world_snapshot_payload> snapshot_entries{};
    std::uint64_t next_snapshot_token{1};
    std::map<std::uint64_t, sim::pending_snapshot> captured_snapshots{};
    std::vector<refrain_services_world_snapshot_capture_entry>
        snapshot_capture_entries{};
    std::vector<std::uint8_t> encoded_snapshot_bytes{};
    std::mutex snapshot_mutex{};
    std::string inventory_item_name{};
    std::string inventory_custom_name{};
    std::string entity_type{};
    std::vector<refrain_services_sim_inventory_enchantment>
        inventory_enchantments{};
    std::vector<refrain_core_block_change> block_edit_cache{};
    std::vector<refrain_services_sim_light_section_change> light_change_cache{};
    refrain_services_sim_sim_event_listener sim_event_listener{nullptr};
    void *sim_event_listener_userdata{nullptr};
};

[[nodiscard]] auto chunk_pos(refrain_core_chunk_pos pos) -> sim::chunk_pos {
    return sim::chunk_pos{pos.x, pos.z};
}

[[nodiscard]] auto block_pos(refrain_core_block_pos pos) -> sim::block_pos {
    return sim::block_pos{pos.x, static_cast<std::int16_t>(pos.y), pos.z};
}

template <typename Payload>
void notify_sim_event(recording_provider &provider, std::uint64_t type,
                      const Payload &payload) {
    if (provider.sim_event_listener == nullptr) {
        return;
    }
    provider.sim_event_listener(provider.sim_event_listener_userdata, type,
                                const_cast<Payload *>(&payload),
                                sizeof(payload));
}

refrain_status
record_world_open(void *self,
                  const refrain_services_world_world_config *config) {
    if (self == nullptr || config == nullptr ||
        config->struct_size != REFRAIN_SERVICES_WORLD_WORLD_CONFIG_SIZE) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OPEN_FAILED;
    }
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->world_opens;
    provider->world_storage = config->storage;
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_close(void *self) {
    ++static_cast<recording_provider *>(self)->world_closes;
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_chunk_at(void *self,
                                     const refrain_core_chunk_pos *pos,
                                     refrain_core_chunk_view *out) {
    if (self == nullptr || pos == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->world_chunks;
    auto *loaded{provider->world->find_chunk(chunk_pos(*pos))};
    if (loaded == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    out->struct_size = REFRAIN_CORE_CHUNK_VIEW_SIZE;
    out->pos = *pos;
    out->status =
        static_cast<refrain_core_chunk_status>(loaded->storage.status);
    out->section_count = static_cast<std::uint32_t>(loaded->sections.size());
    out->sections = refrain_core_slice_chunk_section_view{};
    return REFRAIN_STATUS_OK;
}

std::uint32_t record_world_block_at(void *self,
                                    const refrain_core_block_pos *pos) {
    if (self == nullptr || pos == nullptr) {
        return sim::air_block;
    }
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->world_block_reads;
    return provider->world->block_at(block_pos(*pos));
}

std::int32_t record_world_height_at(void *, const refrain_core_block_pos *pos) {
    return pos == nullptr ? -1 : pos->y;
}

std::uint8_t record_world_is_chunk_loaded(void *self,
                                          const refrain_core_chunk_pos *pos) {
    auto *provider{static_cast<recording_provider *>(self)};
    return provider != nullptr && pos != nullptr &&
                   provider->world->find_chunk(chunk_pos(*pos)) != nullptr
               ? 1
               : 0;
}

refrain_status
record_world_apply_changes(void *self, refrain_core_slice_block_change changes,
                           std::uint32_t *out_value) {
    if (self == nullptr || out_value == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OUT_OF_BOUNDS;
    }
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->world_block_writes;
    std::vector<sim::block_change> batch{};
    for (std::uint64_t index{0}; index < changes.len; ++index) {
        const auto &change{changes.data[index]};
        batch.push_back(sim::block_change{.pos = block_pos(change.pos),
                                          .old_state = change.old_state,
                                          .new_state = change.new_state});
    }
    auto applied{provider->world->set_blocks(batch)};
    if (!applied) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    *out_value = static_cast<std::uint32_t>(*applied);
    return REFRAIN_STATUS_OK;
}

std::int64_t record_world_tick(void *self) {
    return static_cast<recording_provider *>(self)->world->ticks();
}

refrain_status
record_world_level(void *self, refrain_services_world_level_projection *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || provider->world == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_levels;
    auto projected{provider->world->store().project_level()};
    if (!projected) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    const auto &record{projected->level};
    provider->level_name = record.level_name;
    out->struct_size = REFRAIN_SERVICES_WORLD_LEVEL_PROJECTION_SIZE;
    out->has_chunks = projected->has_chunks ? 1 : 0;
    out->level.struct_size = REFRAIN_SERVICES_WORLD_LEVEL_INFO_SIZE;
    out->level.data_version = record.data_version;
    out->level.seed = record.seed;
    out->level.spawn_x = record.spawn_x;
    out->level.spawn_y = record.spawn_y;
    out->level.spawn_z = record.spawn_z;
    out->level.time = record.time;
    out->level.level_name = abi::to_borrowed(provider->level_name);
    out->level.game_mode = record.game_mode;
    out->level.hardcore = record.hardcore ? 1 : 0;
    out->level.difficulty = record.difficulty;
    out->level.difficulty_locked = record.difficulty_locked ? 1 : 0;
    return REFRAIN_STATUS_OK;
}

std::int32_t record_world_zstd_level(void *self) {
    auto *provider{static_cast<recording_provider *>(self)};
    return provider == nullptr ? 0 : provider->effective_zstd_level;
}

refrain_status record_world_set_zstd_level(void *self, std::int32_t level) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->zstd_level_calls;
    provider->zstd_level_requested = level;
    if (level < 1 || level > 19) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OUT_OF_BOUNDS;
    }
    provider->effective_zstd_level = level;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_world_set_zstd_policy(void *self,
                             const refrain_services_world_zstd_policy *policy) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || policy == nullptr ||
        policy->struct_size != REFRAIN_SERVICES_WORLD_ZSTD_POLICY_SIZE) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->zstd_policy_calls;
    provider->zstd_policy_applied = sim::zstd_policy{
        .near_level = policy->near_level,
        .mid_level = policy->mid_level,
        .far_level = policy->far_level,
        .near_radius = policy->near_radius,
        .mid_radius = policy->mid_radius,
    };
    if (policy->near_level < 1 || policy->near_level > 19 ||
        policy->mid_level < 1 || policy->mid_level > 19 ||
        policy->far_level < 1 || policy->far_level > 19 ||
        policy->near_radius < 0 || policy->mid_radius < policy->near_radius) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OUT_OF_BOUNDS;
    }
    return REFRAIN_STATUS_OK;
}

std::uint64_t record_world_loaded_chunks(void *self) {
    auto *provider{static_cast<recording_provider *>(self)};
    return provider == nullptr || provider->world == nullptr
               ? 0
               : static_cast<std::uint64_t>(provider->world->loaded_chunks());
}

std::uint8_t record_world_column_loaded(void *self,
                                        const refrain_core_chunk_pos *pos) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider != nullptr) {
        ++provider->world_loaded_checks;
    }
    return provider != nullptr && pos != nullptr &&
                   provider->world->find_chunk(chunk_pos(*pos)) != nullptr
               ? 1
               : 0;
}

std::uint8_t record_world_chunk_stored(void *self,
                                       const refrain_core_chunk_pos *pos) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider != nullptr) {
        ++provider->world_stored_checks;
    }
    return provider != nullptr && pos != nullptr &&
                   provider->world->store().contains(chunk_pos(*pos))
               ? 1
               : 0;
}

refrain_status
record_world_add_ticket(void *self, const refrain_core_chunk_pos *pos,
                        refrain_services_world_ticket_kind kind) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || pos == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_tickets_added;
    auto added{provider->world->add_ticket(
        chunk_pos(*pos), static_cast<sim::ticket_kind>(kind))};
    return added ? REFRAIN_STATUS_OK
                 : REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
}

std::uint32_t record_world_ticket_count(void *self,
                                        const refrain_core_chunk_pos *pos) {
    auto *provider{static_cast<recording_provider *>(self)};
    return provider == nullptr || pos == nullptr
               ? 0
               : provider->world->ticket_count(chunk_pos(*pos));
}

refrain_status
record_world_hold_ticket(void *self, const refrain_core_chunk_pos *pos,
                         refrain_services_world_ticket_kind kind) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || pos == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_tickets_added;
    auto held{provider->world->hold_ticket(
        chunk_pos(*pos), static_cast<sim::ticket_kind>(kind))};
    return held ? REFRAIN_STATUS_OK
                : REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
}

refrain_status record_world_remove_ticket(void *self,
                                          const refrain_core_chunk_pos *pos) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || pos == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_tickets_removed;
    auto removed{provider->world->remove_ticket(chunk_pos(*pos))};
    return !removed && removed.error().code == refrain::error_code::not_found
               ? REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED
               : REFRAIN_STATUS_OK;
}

refrain_status
record_world_unload_chunks(void *self, refrain_core_slice_chunk_pos positions,
                           std::uint8_t commit) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr ||
        (positions.data == nullptr && positions.len != 0)) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_unloads;
    std::vector<sim::chunk_pos> batch{};
    for (std::uint64_t index{0}; index < positions.len; ++index) {
        batch.push_back(chunk_pos(positions.data[index]));
    }
    auto unloaded{provider->world->unload_chunks(batch, commit != 0)};
    return unloaded ? REFRAIN_STATUS_OK
                    : REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
}

std::uint64_t record_world_resident_count(void *self) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return 0;
    }
    ++provider->world_resident_counts;
    provider->resident_positions.clear();
    for (const auto &pos : provider->world->chunk_positions()) {
        auto entry{refrain_core_chunk_pos{}};
        entry.struct_size = REFRAIN_CORE_CHUNK_POS_SIZE;
        entry.x = pos.x;
        entry.z = pos.z;
        provider->resident_positions.push_back(entry);
    }
    return provider->resident_positions.size();
}

refrain_status record_world_resident_at(void *self, std::uint64_t index,
                                        refrain_core_chunk_pos *pos) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || pos == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    if (index >= provider->resident_positions.size()) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OUT_OF_BOUNDS;
    }
    *pos = provider->resident_positions[index];
    return REFRAIN_STATUS_OK;
}

std::uint64_t record_world_unticketed_count(void *self) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return 0;
    }
    ++provider->world_unticketed_counts;
    provider->unticketed_columns.clear();
    for (const auto &entry : provider->world->unticketed_chunks()) {
        auto projected{refrain_services_world_resident_column{}};
        projected.struct_size = REFRAIN_SERVICES_WORLD_RESIDENT_COLUMN_SIZE;
        projected.pos.struct_size = REFRAIN_CORE_CHUNK_POS_SIZE;
        projected.pos.x = entry.pos.x;
        projected.pos.z = entry.pos.z;
        projected.dirty = entry.dirty ? 1 : 0;
        provider->unticketed_columns.push_back(projected);
    }
    return provider->unticketed_columns.size();
}

refrain_status
record_world_unticketed_at(void *self, std::uint64_t index,
                           refrain_services_world_resident_column *column) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || column == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    if (index >= provider->unticketed_columns.size()) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OUT_OF_BOUNDS;
    }
    *column = provider->unticketed_columns[index];
    return REFRAIN_STATUS_OK;
}

refrain_status
record_world_chunk_payload(void *self, const refrain_core_chunk_pos *pos,
                           refrain_services_world_chunk_payload *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || pos == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    ++provider->world_payloads;
    auto loaded{provider->world->loaded_chunk_record_at(chunk_pos(*pos))};
    if (!loaded) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    if (!loaded->has_value()) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    auto encoded{world::encode_chunk((*loaded)->chunk, nullptr, true,
                                     world::chunk_palette_mode::inline_keys)};
    if (!encoded) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    provider->chunk_payload_bytes = std::move(*encoded);
    out->pos.struct_size = REFRAIN_CORE_CHUNK_POS_SIZE;
    out->pos.x = pos->x;
    out->pos.z = pos->z;
    out->revision = (*loaded)->revision;
    out->dirty = (*loaded)->dirty ? 1 : 0;
    out->payload = host_abi::to_bytes(
        std::span<const std::uint8_t>{reinterpret_cast<const std::uint8_t *>(
                                          provider->chunk_payload_bytes.data()),
                                      provider->chunk_payload_bytes.size()});
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_chunk_insert(void *self,
                                         const refrain_core_chunk_pos *pos,
                                         refrain_bytes payload) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || pos == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_inserts;
    const auto bytes{abi::as_bytes(payload)};
    auto decoded{world::decode_chunk(std::span<const std::byte>{
        reinterpret_cast<const std::byte *>(bytes.data()), bytes.size()})};
    if (!decoded) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    auto inserted{
        provider->world->insert_chunk(chunk_pos(*pos), std::move(*decoded))};
    if (!inserted) {
        return inserted.error().code == refrain::error_code::already_exists
                   ? REFRAIN_SERVICES_WORLD_WORLD_ERROR_ALREADY_EXISTS
                   : REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    return REFRAIN_STATUS_OK;
}

refrain_str record_world_block_key(void *self, std::uint32_t state) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return abi::to_borrowed(std::string_view{});
    }
    ++provider->world_block_keys;
    return abi::to_borrowed(provider->world->registry().key(state));
}

refrain_status record_world_intern_block(void *self, refrain_str key,
                                         std::uint32_t *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_interns;
    *out = provider->world->registry().intern(host_abi::to_string(key));
    return REFRAIN_STATUS_OK;
}

std::uint32_t record_world_block_state_count(void *self) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider != nullptr) {
        ++provider->world_state_counts;
    }
    return provider == nullptr
               ? 0
               : static_cast<std::uint32_t>(provider->world->registry().size());
}

refrain_status record_world_chunk_revision(void *self,
                                           const refrain_core_chunk_pos *pos,
                                           std::uint64_t *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->world_revisions;
    if (provider == nullptr || pos == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    auto loaded{provider->world->ensure_chunk(chunk_pos(*pos))};
    if (!loaded) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    *out = (*loaded)->revision;
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_chunk_dirty(void *self,
                                        const refrain_core_chunk_pos *pos,
                                        std::uint8_t *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || pos == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    ++provider->world_dirty_checks;
    auto loaded{provider->world->ensure_chunk(chunk_pos(*pos))};
    if (!loaded) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    *out = (*loaded)->dirty ? 1 : 0;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_world_snapshot_pending(void *self,
                              refrain_services_world_snapshot_batch *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_snapshot_requests;
    auto dirty{provider->world->snapshot_dirty()};
    if (!dirty) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    provider->snapshot_bytes.clear();
    provider->snapshot_entries.clear();
    for (const auto &entry : *dirty) {
        auto bytes{world::encode_chunk(entry.chunk, nullptr, true,
                                       world::chunk_palette_mode::inline_keys)};
        if (!bytes) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
        }
        provider->snapshot_bytes.push_back(std::move(*bytes));
        auto projected{refrain_services_world_snapshot_payload{}};
        projected.struct_size = REFRAIN_SERVICES_WORLD_SNAPSHOT_PAYLOAD_SIZE;
        projected.pos.struct_size = REFRAIN_CORE_CHUNK_POS_SIZE;
        projected.pos.x = entry.pos.x;
        projected.pos.z = entry.pos.z;
        projected.revision = entry.revision;
        projected.zstd_level = entry.level;
        projected.payload = host_abi::to_bytes(std::span<const std::uint8_t>{
            reinterpret_cast<const std::uint8_t *>(
                provider->snapshot_bytes.back().data()),
            provider->snapshot_bytes.back().size()});
        provider->snapshot_entries.push_back(projected);
    }
    out->struct_size = REFRAIN_SERVICES_WORLD_SNAPSHOT_BATCH_SIZE;
    out->entries.data = provider->snapshot_entries.data();
    out->entries.len = provider->snapshot_entries.size();
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_snapshot_capture(
    void *self, refrain_services_world_snapshot_capture_batch *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_snapshot_captures;
    auto pending{provider->world->snapshot_pending()};
    const std::lock_guard lock{provider->snapshot_mutex};
    provider->snapshot_capture_entries.clear();
    provider->snapshot_capture_entries.reserve(pending.size());
    for (auto &entry : pending) {
        const auto token{provider->next_snapshot_token++};
        const auto pos{entry.pos};
        const auto revision{entry.revision};
        const auto level{entry.level};
        provider->captured_snapshots.insert_or_assign(token, std::move(entry));
        auto &descriptor{provider->snapshot_capture_entries.emplace_back()};
        descriptor.struct_size =
            REFRAIN_SERVICES_WORLD_SNAPSHOT_CAPTURE_ENTRY_SIZE;
        descriptor.pos.struct_size = REFRAIN_CORE_CHUNK_POS_SIZE;
        descriptor.pos.x = pos.x;
        descriptor.pos.z = pos.z;
        descriptor.revision = revision;
        descriptor.zstd_level = level;
        descriptor.token = token;
    }
    out->struct_size = REFRAIN_SERVICES_WORLD_SNAPSHOT_CAPTURE_BATCH_SIZE;
    out->entries.data = provider->snapshot_capture_entries.data();
    out->entries.len = provider->snapshot_capture_entries.size();
    return REFRAIN_STATUS_OK;
}

refrain_status
record_world_snapshot_encode(void *self, std::uint64_t token,
                             refrain_services_world_snapshot_encoded *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_snapshot_encodes;
    sim::pending_snapshot captured{};
    {
        const std::lock_guard lock{provider->snapshot_mutex};
        const auto found{provider->captured_snapshots.find(token)};
        if (found == provider->captured_snapshots.end()) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        captured = std::move(found->second);
        provider->captured_snapshots.erase(found);
    }
    auto encoded{provider->world->encode_snapshot(captured)};
    if (!encoded) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    auto bytes{world::encode_chunk(encoded->chunk, nullptr, true,
                                   world::chunk_palette_mode::inline_keys)};
    if (!bytes) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    {
        const std::lock_guard lock{provider->snapshot_mutex};
        provider->encoded_snapshot_bytes.assign(
            reinterpret_cast<const std::uint8_t *>(bytes->data()),
            reinterpret_cast<const std::uint8_t *>(bytes->data()) +
                bytes->size());
    }
    out->struct_size = REFRAIN_SERVICES_WORLD_SNAPSHOT_ENCODED_SIZE;
    out->payload = host_abi::to_bytes(
        std::span<const std::uint8_t>{provider->encoded_snapshot_bytes.data(),
                                      provider->encoded_snapshot_bytes.size()});
    return REFRAIN_STATUS_OK;
}

void record_world_snapshot_release(void *self, std::uint64_t token) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider != nullptr) {
        ++provider->world_snapshot_releases;
        const std::lock_guard lock{provider->snapshot_mutex};
        provider->captured_snapshots.erase(token);
    }
}

void record_world_mark_clean(
    void *self, refrain_services_world_slice_snapshot_ack entries) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return;
    }
    ++provider->world_clean_marks;
    std::vector<sim::snapshot_entry> acks{};
    for (std::uint64_t index{0}; index < entries.len; ++index) {
        const auto &entry{entries.data[index]};
        sim::snapshot_entry ack{};
        ack.pos = sim::chunk_pos{entry.pos.x, entry.pos.z};
        ack.revision = entry.revision;
        acks.push_back(std::move(ack));
    }
    provider->world->mark_clean(acks);
}

refrain_status
record_world_compact_stores(void *self,
                            refrain_services_world_world_compact *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_compacts;
    auto compacted{provider->world->compact_stores()};
    if (!compacted) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    out->struct_size = REFRAIN_SERVICES_WORLD_WORLD_COMPACT_SIZE;
    out->objects.struct_size = REFRAIN_SERVICES_WORLD_OBJECT_STORE_STATS_SIZE;
    out->objects.objects = compacted->objects.objects;
    out->objects.segments = compacted->objects.segments;
    out->objects.live_bytes = compacted->objects.live_bytes;
    out->objects.garbage_bytes = compacted->objects.garbage_bytes;
    out->blobs.struct_size = REFRAIN_SERVICES_WORLD_OBJECT_STORE_STATS_SIZE;
    out->blobs.objects = compacted->blobs.objects;
    out->blobs.segments = compacted->blobs.segments;
    out->blobs.live_bytes = compacted->blobs.live_bytes;
    out->blobs.garbage_bytes = compacted->blobs.garbage_bytes;
    out->repaired = compacted->repaired ? 1 : 0;
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_compact_regions(void *self, std::uint64_t min_bytes,
                                            std::uint32_t min_percent,
                                            std::uint64_t *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_region_compacts;
    provider->world_region_min_bytes = min_bytes;
    provider->world_region_min_percent = min_percent;
    auto compacted{provider->world->compact_regions(
        min_bytes, static_cast<unsigned>(min_percent))};
    if (!compacted) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    *out = static_cast<std::uint64_t>(*compacted);
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_rebuild_palette(
    void *self, std::uint32_t threads,
    refrain_services_world_palette_maintenance_report *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_palette_rebuilds;
    provider->world_palette_threads = threads;
    auto rebuilt{provider->world->rebuild_palette_in_place(
        threads, provider->world->store().zstd_level())};
    if (!rebuilt) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_NOT_IMPLEMENTED;
    }
    out->struct_size = REFRAIN_SERVICES_WORLD_PALETTE_MAINTENANCE_REPORT_SIZE;
    out->entries_before = rebuilt->entries_before;
    out->entries_after = rebuilt->entries_after;
    out->chunks = rebuilt->chunks;
    out->regions = rebuilt->regions;
    out->bytes_before = rebuilt->bytes_before;
    out->bytes_after = rebuilt->bytes_after;
    out->recovered = rebuilt->recovered ? 1 : 0;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_world_read_gameplay(void *self,
                           refrain_services_world_gameplay_settings *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_gameplay_reads;
    auto settings{provider->world->store().read_gameplay()};
    if (!settings) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    out->struct_size = REFRAIN_SERVICES_WORLD_GAMEPLAY_SETTINGS_SIZE;
    out->game_mode = settings->game_mode;
    out->hardcore = settings->hardcore ? 1 : 0;
    out->difficulty = settings->difficulty;
    out->difficulty_locked = settings->difficulty_locked ? 1 : 0;
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_write_gameplay(
    void *self, const refrain_services_world_gameplay_settings *settings) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || settings == nullptr ||
        settings->struct_size !=
            REFRAIN_SERVICES_WORLD_GAMEPLAY_SETTINGS_SIZE) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_gameplay_writes;
    auto written{
        provider->world->store().write_gameplay(world::gameplay_settings{
            .game_mode = settings->game_mode,
            .hardcore = settings->hardcore != 0,
            .difficulty = settings->difficulty,
            .difficulty_locked = settings->difficulty_locked != 0,
        })};
    return written ? REFRAIN_STATUS_OK
                   : REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
}

void record_world_seed(void *self, std::uint64_t value) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return;
    }
    ++provider->world_seeds;
    provider->world->seed(value);
}

refrain_status
record_world_set_item_table(void *self,
                            refrain_services_world_slice_item_rule entries) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || (entries.data == nullptr && entries.len != 0)) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_item_tables;
    sim::item_table table{};
    for (std::uint64_t index{0}; index < entries.len; ++index) {
        const auto &rule{entries.data[index]};
        if (rule.struct_size != REFRAIN_SERVICES_WORLD_ITEM_RULE_SIZE) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
        }
        table.insert(host_abi::to_string(rule.name),
                     sim::item_definition{.max_stack_size = rule.max_stack_size,
                                          .max_damage = rule.max_damage});
    }
    provider->world->set_item_table(std::move(table));
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_spawn_resolution_pending(void *self,
                                                     std::uint8_t *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    auto pending{provider->world->store().spawn_resolution_pending()};
    if (!pending) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    *out = *pending ? 1 : 0;
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_set_spawn_resolution_pending(void *self,
                                                         std::uint8_t pending) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_spawn_pending_writes;
    auto marked{
        provider->world->store().set_spawn_resolution_pending(pending != 0)};
    return marked ? REFRAIN_STATUS_OK
                  : REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
}

refrain_status
record_world_stored_spawn_free(void *self, const refrain_core_block_pos *pos,
                               refrain_services_world_spawn_check *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || pos == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_spawn_checks;
    out->struct_size = REFRAIN_SERVICES_WORLD_SPAWN_CHECK_SIZE;
    out->stored = 0;
    out->free = 0;
    if (pos->y < std::numeric_limits<std::int16_t>::min() ||
        pos->y > std::numeric_limits<std::int16_t>::max()) {
        out->stored = provider->world->store().contains(
                          sim::chunk_pos{pos->x / 16, pos->z / 16})
                          ? 1
                          : 0;
        return REFRAIN_STATUS_OK;
    }
    auto check{provider->world->stored_spawn_free(block_pos(*pos))};
    if (!check) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    if (check->has_value()) {
        out->stored = 1;
        out->free = **check ? 1 : 0;
    }
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_locate_surface_spawn(
    void *self, const refrain_core_chunk_pos *center, std::int32_t radius,
    refrain_services_world_surface_spawn *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || center == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_spawn_locations;
    auto located{
        provider->world->locate_surface_spawn(chunk_pos(*center), radius)};
    if (!located) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    out->struct_size = REFRAIN_SERVICES_WORLD_SURFACE_SPAWN_SIZE;
    out->found = located->has_value() ? 1 : 0;
    out->x = located->has_value() ? (**located).x : 0;
    out->y = located->has_value() ? (**located).y : 0;
    out->z = located->has_value() ? (**located).z : 0;
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_write_spawn(void *self, std::int32_t x,
                                        std::int32_t y, std::int32_t z) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_spawn_writes;
    auto written{provider->world->store().write_spawn(x, y, z)};
    return written ? REFRAIN_STATUS_OK
                   : REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
}

refrain_status record_world_write_resolved_spawn(void *self, std::int32_t x,
                                                 std::int32_t y,
                                                 std::int32_t z) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_spawn_writes;
    auto written{provider->world->store().write_resolved_spawn(x, y, z)};
    return written ? REFRAIN_STATUS_OK
                   : REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
}

refrain_status record_world_store_clock_state(void *self) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_clock_states;
    auto stored{provider->world->store_clock_state()};
    return stored ? REFRAIN_STATUS_OK
                  : REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
}

refrain_status record_world_set_block_light_table(void *self,
                                                  refrain_bytes payload) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    ++provider->world_light_tables;
    const auto bytes{host_abi::to_span(payload)};
    auto parsed{sim::block_light_table::deserialize(std::span<const std::byte>{
        reinterpret_cast<const std::byte *>(bytes.data()), bytes.size()})};
    if (!parsed) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
    }
    provider->world->set_block_light_table(std::move(*parsed));
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_open(void *self,
                               const refrain_services_sim_sim_config *config,
                               refrain_services_sim_handle_sim_world *out) {
    if (self == nullptr || config == nullptr || out == nullptr ||
        config->struct_size != REFRAIN_SERVICES_SIM_SIM_CONFIG_SIZE) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_opens;
    provider->sim_storage = config->storage;
    *out = provider->next_handle++;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_close(void *self,
                                refrain_services_sim_handle_sim_world) {
    if (self == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_tick(void *self,
                               refrain_services_sim_handle_sim_world world_id) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || world_id == REFRAIN_HANDLE_INVALID) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    ++provider->sim_ticks;
    provider->world->tick();
    refrain_services_sim_tick_event tick_payload{};
    tick_payload.tick = provider->world->ticks();
    notify_sim_event(*provider, REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_TYPE,
                     tick_payload);
    return REFRAIN_STATUS_OK;
}

std::int64_t record_sim_ticks(void *self,
                              refrain_services_sim_handle_sim_world) {
    auto *provider{static_cast<recording_provider *>(self)};
    return provider == nullptr ? -1 : provider->world->ticks();
}

refrain_str record_sim_state_hash(void *self,
                                  refrain_services_sim_handle_sim_world) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return {};
    }
    provider->hash_hex = data::to_hex(provider->world->state_hash());
    return abi::to_borrowed(provider->hash_hex);
}

refrain_status record_sim_set_blocks(void *self,
                                     refrain_services_sim_handle_sim_world,
                                     refrain_core_slice_block_change changes,
                                     std::uint32_t *out) {
    if (self == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_set_blocks;
    std::vector<sim::block_change> batch{};
    batch.reserve(static_cast<std::size_t>(changes.len));
    for (std::uint64_t index{0}; index < changes.len; ++index) {
        const auto &change{changes.data[index]};
        batch.push_back(sim::block_change{.pos = block_pos(change.pos),
                                          .old_state = change.old_state,
                                          .new_state = change.new_state});
    }
    std::vector<sim::block_change> applied_changes{};
    auto subscription{
        provider->world->events().subscribe<sim::block_batch_event>(
            [&applied_changes](const sim::block_batch_event &event) {
                applied_changes.assign(event.changes.begin(),
                                       event.changes.end());
            })};
    auto applied{provider->world->set_blocks(batch)};
    provider->world->events().unsubscribe(subscription);
    if (!applied) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INTERNAL;
    }
    std::stable_sort(
        applied_changes.begin(), applied_changes.end(),
        [](const sim::block_change &left, const sim::block_change &right) {
            if (left.pos.x != right.pos.x) {
                return left.pos.x < right.pos.x;
            }
            if (left.pos.y != right.pos.y) {
                return left.pos.y < right.pos.y;
            }
            return left.pos.z < right.pos.z;
        });
    for (const auto &change : applied_changes) {
        refrain_services_sim_block_changed payload{};
        payload.x = change.pos.x;
        payload.y = change.pos.y;
        payload.z = change.pos.z;
        payload.old_state = change.old_state;
        payload.new_state = change.new_state;
        notify_sim_event(
            *provider, REFRAIN_SERVICES_SIM_EVENT_BLOCK_CHANGED_TYPE, payload);
    }
    *out = static_cast<std::uint32_t>(*applied);
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_spawn_entity(void *self,
                                       refrain_services_sim_handle_sim_world,
                                       refrain_str type, double x, double y,
                                       double z, std::uint64_t *out) {
    if (self == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_spawns;
    auto spawned{
        provider->world->spawn_entity(abi::as_string_view(type), x, y, z)};
    if (!spawned) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INTERNAL;
    }
    *out = *spawned;
    refrain_services_sim_entity_spawned payload{};
    payload.id = *spawned;
    payload.type = type;
    payload.x = x;
    payload.y = y;
    payload.z = z;
    notify_sim_event(*provider, REFRAIN_SERVICES_SIM_EVENT_ENTITY_SPAWNED_TYPE,
                     payload);
    return REFRAIN_STATUS_OK;
}

std::uint8_t record_sim_remove_entity(void *self,
                                      refrain_services_sim_handle_sim_world,
                                      std::uint64_t id) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || !provider->world->remove_entity(id)) {
        return 0;
    }
    refrain_services_sim_entity_removed payload{};
    payload.id = id;
    notify_sim_event(*provider, REFRAIN_SERVICES_SIM_EVENT_ENTITY_REMOVED_TYPE,
                     payload);
    return 1;
}

std::uint32_t record_sim_entity_count(void *self,
                                      refrain_services_sim_handle_sim_world) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return 0;
    }
    ++provider->sim_entity_counts;
    return static_cast<std::uint32_t>(provider->world->entities().size());
}

refrain_status record_sim_entity_at(void *self,
                                    refrain_services_sim_handle_sim_world,
                                    std::uint32_t index,
                                    refrain_services_sim_entity_info *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    ++provider->sim_entity_reads;
    auto state{provider->world->entities().at(index)};
    if (!state) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    provider->entity_type = state->type;
    out->struct_size = REFRAIN_SERVICES_SIM_ENTITY_INFO_SIZE;
    out->id = state->id;
    out->type = abi::to_borrowed(provider->entity_type);
    out->x = state->x;
    out->y = state->y;
    out->z = state->z;
    return REFRAIN_STATUS_OK;
}

/// Copy one player record into the contract projection. The strings and the
/// profile uuid are borrowed from the record, which the provider's table owns
/// for the duration of the call.
void fill_player_info(const sim::player_state &record,
                      refrain_services_sim_player_info &out) {
    out.connection = record.connection;
    out.profile_id = abi::to_borrowed(std::span<const std::uint8_t>{
        record.profile_id.data(), record.profile_id.size()});
    out.name = abi::to_borrowed(std::string_view{record.name});
    out.world = abi::to_borrowed(std::string_view{record.world});
    out.entity_id = record.id;
    out.x = record.x;
    out.y = record.y;
    out.z = record.z;
    out.yaw = record.yaw;
    out.pitch = record.pitch;
    out.on_ground = record.on_ground ? 1 : 0;
    out.game_mode = record.game_mode;
    out.health = record.health;
    out.view_distance = record.view_distance;
    if (out.struct_size >=
        offsetof(refrain_services_sim_player_info, food_level)) {
        out.client_driven = record.client_driven ? 1 : 0;
        out.dead = record.dead ? 1 : 0;
    }
    if (out.struct_size >= REFRAIN_SERVICES_SIM_PLAYER_INFO_SIZE) {
        out.food_level = record.food_level;
        out.saturation = record.saturation;
        out.experience_progress = record.experience_progress;
        out.experience_level = record.experience_level;
        out.total_experience = record.total_experience;
        out.last_attacker = record.last_attacker;
        out.last_damage = static_cast<std::uint32_t>(record.last_damage);
        out.selected_slot = record.selected_slot;
    }
}

std::uint32_t record_sim_player_count(void *self,
                                      refrain_services_sim_handle_sim_world) {
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_player_counts;
    return static_cast<std::uint32_t>(provider->world->players().size());
}

refrain_status record_sim_player_at(void *self,
                                    refrain_services_sim_handle_sim_world,
                                    std::uint32_t index,
                                    refrain_services_sim_player_info *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_player_reads;
    if (provider == nullptr || out == nullptr ||
        out->struct_size <
            offsetof(refrain_services_sim_player_info, client_driven)) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    const auto *record{provider->world->players().nth(index)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_OUT_OF_BOUNDS;
    }
    fill_player_info(*record, *out);
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_player_by_connection(
    void *self, refrain_services_sim_handle_sim_world, std::uint64_t connection,
    refrain_services_sim_player_info *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_player_lookups;
    if (provider == nullptr || out == nullptr ||
        out->struct_size <
            offsetof(refrain_services_sim_player_info, client_driven)) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    const auto *record{
        provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    fill_player_info(*record, *out);
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_player_by_entity(void *self, refrain_services_sim_handle_sim_world,
                            std::uint64_t entity_id,
                            refrain_services_sim_player_info *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr ||
        out->struct_size <
            offsetof(refrain_services_sim_player_info, client_driven)) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    ++provider->sim_player_entity_lookups;
    const auto *record{provider->world->players().find(entity_id)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    fill_player_info(*record, *out);
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_add_player(
    void *self, refrain_services_sim_handle_sim_world,
    const refrain_services_sim_player_registration *registration,
    std::uint64_t *out_value) {
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_player_adds;
    if (provider == nullptr || registration == nullptr ||
        out_value == nullptr ||
        registration->struct_size <
            offsetof(refrain_services_sim_player_registration, client_driven)) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    const auto profile{abi::as_bytes(registration->profile_id)};
    sim::player_table::registration record{};
    record.connection = registration->connection;
    std::copy(profile.begin(), profile.end(), record.profile_id.begin());
    record.name = std::string{abi::as_string_view(registration->name)};
    record.world = std::string{abi::as_string_view(registration->world)};
    record.x = registration->x;
    record.y = registration->y;
    record.z = registration->z;
    record.game_mode = registration->game_mode;
    record.inventory_slots = registration->inventory_slots;
    record.client_driven =
        registration->struct_size >
            offsetof(refrain_services_sim_player_registration, client_driven) &&
        registration->client_driven != 0;
    auto added{provider->world->add_player(std::move(record))};
    if (!added) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    *out_value = *added;
    return REFRAIN_STATUS_OK;
}

std::uint8_t record_sim_remove_player(void *self,
                                      refrain_services_sim_handle_sim_world,
                                      std::uint64_t connection) {
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_player_removals;
    return provider != nullptr && provider->world->remove_player(connection)
               ? 1
               : 0;
}

refrain_status record_sim_set_player_transform(
    void *self, refrain_services_sim_handle_sim_world, std::uint64_t connection,
    double x, double y, double z, float yaw, float pitch) {
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_player_transforms;
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    record->x = x;
    record->y = y;
    record->z = z;
    record->yaw = yaw;
    record->pitch = pitch;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_set_player_position(
    void *self, refrain_services_sim_handle_sim_world, std::uint64_t connection,
    double x, double y, double z) {
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_player_positions;
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    provider->world->set_player_position(*record, x, y, z);
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_set_player_view_distance(
    void *self, refrain_services_sim_handle_sim_world, std::uint64_t connection,
    std::int32_t distance) {
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_player_view_distances;
    if (provider == nullptr || distance < 0) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    record->view_distance = distance;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_move_player(void *self,
                                      refrain_services_sim_handle_sim_world,
                                      std::uint64_t connection, double dx,
                                      double dy, double dz,
                                      std::uint8_t *out_value) {
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_player_moves;
    if (provider == nullptr || out_value == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    *out_value = provider->world->move_player(*record, dx, dy, dz) ? 1 : 0;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_jump(void *self,
                               refrain_services_sim_handle_sim_world,
                               std::uint64_t connection) {
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->sim_player_jumps;
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    provider->world->jump(*record);
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_set_player_food(void *self,
                                          refrain_services_sim_handle_sim_world,
                                          std::uint64_t connection,
                                          std::int32_t food_level) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    if (food_level < 0 || food_level > 20) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    record->food_level = food_level;
    record->saturation =
        std::min(record->saturation, static_cast<float>(food_level));
    ++provider->sim_food_sets;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_add_player_experience(
    void *self, refrain_services_sim_handle_sim_world, std::uint64_t connection,
    std::int32_t points, std::int32_t *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    sim::add_experience(*record, points);
    *out = record->experience_level;
    ++provider->sim_experience_adds;
    return REFRAIN_STATUS_OK;
}

void record_sim_seed(void *self, refrain_services_sim_handle_sim_world,
                     std::uint64_t value) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return;
    }
    ++provider->sim_seeds;
    provider->world->seed(value);
}

refrain_status record_sim_set_spawn_point(void *self,
                                          refrain_services_sim_handle_sim_world,
                                          double x, double y, double z,
                                          float yaw, float pitch) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    provider->world->set_spawn_point(sim::world::spawn_point{
        .x = x, .y = y, .z = z, .yaw = yaw, .pitch = pitch});
    ++provider->sim_state_writes;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_set_difficulty(void *self,
                                         refrain_services_sim_handle_sim_world,
                                         std::uint32_t value) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    provider->world->set_difficulty(value);
    ++provider->sim_state_writes;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_set_hardcore(void *self,
                                       refrain_services_sim_handle_sim_world,
                                       std::uint8_t value) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    provider->world->set_hardcore(value != 0);
    ++provider->sim_state_writes;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_set_player_on_ground(void *self,
                                refrain_services_sim_handle_sim_world,
                                std::uint64_t connection, std::uint8_t value) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    record->on_ground = value != 0;
    ++provider->sim_state_writes;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_set_player_health(void *self, refrain_services_sim_handle_sim_world,
                             std::uint64_t connection, float health) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    record->health = health;
    ++provider->sim_state_writes;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_set_player_game_mode(void *self,
                                refrain_services_sim_handle_sim_world,
                                std::uint64_t connection, std::uint32_t mode) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    sim::set_player_game_mode(*provider->world, *record, mode);
    ++provider->sim_state_writes;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_set_player_input(void *self, refrain_services_sim_handle_sim_world,
                            std::uint64_t connection, std::uint8_t flags) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    record->input = static_cast<sim::player_input>(flags);
    ++provider->sim_state_writes;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_set_player_flying(void *self, refrain_services_sim_handle_sim_world,
                             std::uint64_t connection, std::uint8_t value) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    record->flying = value != 0;
    ++provider->sim_state_writes;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_set_player_selected_slot(
    void *self, refrain_services_sim_handle_sim_world, std::uint64_t connection,
    std::uint8_t slot) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    record->selected_slot = slot;
    ++provider->sim_state_writes;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_damage_player(void *self,
                                        refrain_services_sim_handle_sim_world,
                                        std::uint64_t connection,
                                        std::uint32_t source, float amount,
                                        std::uint64_t attacker,
                                        std::uint8_t *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr ||
        source > static_cast<std::uint32_t>(sim::damage_source::mob_attack)) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    *out =
        !record->dead && provider->world->damage_player(
                             *record, static_cast<sim::damage_source>(source),
                             amount, attacker)
            ? 1
            : 0;
    ++provider->sim_state_writes;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_respawn_player(void *self,
                                         refrain_services_sim_handle_sim_world,
                                         std::uint64_t connection, double x,
                                         double y, double z, float yaw,
                                         float pitch) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    provider->world->respawn_player(*record, x, y, z, yaw, pitch);
    ++provider->sim_state_writes;
    return REFRAIN_STATUS_OK;
}

void fill_inventory_item(recording_provider &provider,
                         const sim::item_stack &stack,
                         refrain_services_sim_inventory_item &out) {
    provider.inventory_item_name = stack.item;
    const auto *custom{sim::stack_custom_name(stack)};
    provider.inventory_custom_name =
        custom != nullptr ? *custom : std::string{};
    provider.inventory_enchantments.clear();
    if (const auto *enchantments{sim::stack_enchantments(stack)};
        enchantments != nullptr) {
        for (const auto &entry : *enchantments) {
            auto projected{refrain_services_sim_inventory_enchantment{}};
            projected.struct_size =
                REFRAIN_SERVICES_SIM_INVENTORY_ENCHANTMENT_SIZE;
            projected.name = abi::to_borrowed(entry.enchantment);
            projected.level = entry.level;
            provider.inventory_enchantments.push_back(projected);
        }
    }
    out.struct_size = REFRAIN_SERVICES_SIM_INVENTORY_ITEM_SIZE;
    out.item = abi::to_borrowed(provider.inventory_item_name);
    out.count = stack.count;
    out.damage = sim::stack_damage(stack);
    out.custom_name = abi::to_borrowed(provider.inventory_custom_name);
    out.enchantments.data = provider.inventory_enchantments.data();
    out.enchantments.len = provider.inventory_enchantments.size();
}

refrain_status record_sim_player_inventory_count(
    void *self, refrain_services_sim_handle_sim_world, std::uint64_t connection,
    std::uint32_t *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    *out = static_cast<std::uint32_t>(record->inventory.size());
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_player_inventory_at(
    void *self, refrain_services_sim_handle_sim_world, std::uint64_t connection,
    std::uint32_t index, refrain_services_sim_inventory_item *entry) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || entry == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    if (index >= record->inventory.size()) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_OUT_OF_BOUNDS;
    }
    fill_inventory_item(*provider, record->inventory[index], *entry);
    ++provider->sim_inventory_slots_read;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_set_player_inventory_at(
    void *self, refrain_services_sim_handle_sim_world, std::uint64_t connection,
    std::uint32_t index, const refrain_services_sim_inventory_item *entry) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || entry == nullptr ||
        entry->struct_size != REFRAIN_SERVICES_SIM_INVENTORY_ITEM_SIZE) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    if (index >= record->inventory.size()) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_OUT_OF_BOUNDS;
    }
    sim::item_stack stack{.item = host_abi::to_string(entry->item),
                          .count = entry->count};
    if (entry->damage != 0) {
        sim::set_stack_damage(stack, entry->damage);
    }
    if (entry->custom_name.len != 0) {
        sim::set_stack_custom_name(stack,
                                   host_abi::to_string(entry->custom_name));
    }
    if (entry->enchantments.len != 0) {
        std::vector<sim::item_enchantment> enchantments{};
        for (std::uint64_t at{0}; at < entry->enchantments.len; ++at) {
            const auto &element{entry->enchantments.data[at]};
            enchantments.push_back(sim::item_enchantment{
                .enchantment = host_abi::to_string(element.name),
                .level = element.level,
            });
        }
        if (auto applied{
                sim::set_stack_enchantments(stack, std::move(enchantments))};
            !applied) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
    }
    record->inventory[index] = std::move(stack);
    ++provider->sim_inventory_slots_written;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_add_item(void *self,
                                   refrain_services_sim_handle_sim_world,
                                   std::uint64_t connection, refrain_str item,
                                   std::uint32_t count) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    auto added{
        provider->world->add_item(*record, host_abi::to_string(item), count)};
    if (!added) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    ++provider->sim_items_added;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_remove_item(void *self,
                                      refrain_services_sim_handle_sim_world,
                                      std::uint64_t connection,
                                      refrain_str item, std::uint32_t count,
                                      std::uint8_t *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    *out =
        provider->world->remove_item(*record, host_abi::to_string(item), count)
            ? 1
            : 0;
    ++provider->sim_items_removed;
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_damage_item(void *self,
                                      refrain_services_sim_handle_sim_world,
                                      std::uint64_t connection,
                                      std::uint32_t index, std::uint32_t amount,
                                      refrain_services_sim_damage_result *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    const auto result{provider->world->damage_item(*record, index, amount)};
    *out = static_cast<refrain_services_sim_damage_result>(result);
    ++provider->sim_items_damaged;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_set_item_table(void *self, refrain_services_sim_handle_sim_world,
                          refrain_services_sim_slice_item_rule entries) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || (entries.data == nullptr && entries.len != 0)) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    ++provider->sim_item_tables;
    sim::item_table table{};
    for (std::uint64_t index{0}; index < entries.len; ++index) {
        const auto &rule{entries.data[index]};
        if (rule.struct_size != REFRAIN_SERVICES_SIM_ITEM_RULE_SIZE) {
            return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
        }
        table.insert(host_abi::to_string(rule.name),
                     sim::item_definition{
                         .max_stack_size = rule.max_stack_size,
                         .max_damage = rule.max_damage,
                     });
    }
    provider->world->set_item_table(std::move(table));
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_set_block_light_table(
    void *self, refrain_services_sim_handle_sim_world, refrain_bytes payload) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    ++provider->sim_light_tables;
    const auto bytes{host_abi::to_span(payload)};
    auto parsed{sim::block_light_table::deserialize(std::span<const std::byte>{
        reinterpret_cast<const std::byte *>(bytes.data()), bytes.size()})};
    if (!parsed) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    provider->world->set_block_light_table(std::move(*parsed));
    return REFRAIN_STATUS_OK;
}

refrain_status record_sim_submit_player_move(
    void *self, refrain_services_sim_handle_sim_world, std::uint64_t connection,
    double x, double y, double z, float yaw, float pitch,
    std::uint8_t on_ground, refrain_services_sim_player_move_result *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    ++provider->sim_move_submits;
    auto *record{provider->world->players().find_by_connection(connection)};
    if (record == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_NOT_FOUND;
    }
    const auto verdict{provider->world->submit_player_move(
        *record, sim::player_move_request{
                     .x = x,
                     .y = y,
                     .z = z,
                     .yaw = yaw,
                     .pitch = pitch,
                     .on_ground = on_ground != 0,
                 })};
    *out = {};
    out->struct_size = REFRAIN_SERVICES_SIM_PLAYER_MOVE_RESULT_SIZE;
    out->corrected = verdict == sim::player_move_verdict::corrected ? 1 : 0;
    out->x = record->x;
    out->y = record->y;
    out->z = record->z;
    out->yaw = record->yaw;
    out->pitch = record->pitch;
    out->view_distance = record->view_distance;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_take_block_edits(void *self, refrain_services_sim_handle_sim_world,
                            refrain_services_sim_block_edit_batch *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    ++provider->sim_block_edit_drains;
    const auto edits{provider->world->take_block_edits()};
    provider->block_edit_cache.clear();
    provider->block_edit_cache.reserve(edits.size());
    for (const auto &change : edits) {
        refrain_core_block_change entry{};
        entry.struct_size = REFRAIN_CORE_BLOCK_CHANGE_SIZE;
        entry.pos.struct_size = REFRAIN_CORE_BLOCK_POS_SIZE;
        entry.pos.x = change.pos.x;
        entry.pos.y = change.pos.y;
        entry.pos.z = change.pos.z;
        entry.old_state = change.old_state;
        entry.new_state = change.new_state;
        provider->block_edit_cache.push_back(entry);
    }
    out->struct_size = REFRAIN_SERVICES_SIM_BLOCK_EDIT_BATCH_SIZE;
    out->entries.data = provider->block_edit_cache.data();
    out->entries.len = provider->block_edit_cache.size();
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_take_light_changes(void *self, refrain_services_sim_handle_sim_world,
                              refrain_services_sim_light_change_batch *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_ARGUMENT;
    }
    ++provider->sim_light_drains;
    const auto changes{provider->world->take_light_changes()};
    provider->light_change_cache.clear();
    provider->light_change_cache.reserve(changes.size());
    for (const auto &change : changes) {
        refrain_services_sim_light_section_change entry{};
        entry.struct_size = REFRAIN_SERVICES_SIM_LIGHT_SECTION_CHANGE_SIZE;
        entry.pos.struct_size = REFRAIN_CORE_CHUNK_POS_SIZE;
        entry.pos.x = change.pos.x;
        entry.pos.z = change.pos.z;
        entry.section_y = change.section_y;
        provider->light_change_cache.push_back(entry);
    }
    out->struct_size = REFRAIN_SERVICES_SIM_LIGHT_CHANGE_BATCH_SIZE;
    out->entries.data = provider->light_change_cache.data();
    out->entries.len = provider->light_change_cache.size();
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_set_event_listener(void *self, refrain_services_sim_handle_sim_world,
                              refrain_services_sim_sim_event_listener listener,
                              void *userdata) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    ++provider->sim_event_listeners;
    provider->sim_event_listener = listener;
    provider->sim_event_listener_userdata =
        listener == nullptr ? nullptr : userdata;
    return REFRAIN_STATUS_OK;
}

extern const refrain_services_storage_vtable recording_storage_vtable;

refrain_status
record_storage_open(void *self,
                    const refrain_services_storage_world_open_config *config,
                    refrain_services_storage_storage_handle *out) {
    if (self == nullptr || config == nullptr || out == nullptr ||
        config->struct_size !=
            REFRAIN_SERVICES_STORAGE_WORLD_OPEN_CONFIG_SIZE) {
        return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_OPEN_FAILED;
    }
    auto *provider{static_cast<recording_provider *>(self)};
    ++provider->storage_opens;
    provider->storage_world = provider->next_handle++;
    refrain_services_storage_storage_handle value{};
    abi::init_struct(value);
    value.world = provider->storage_world;
    value.owner.struct_size = REFRAIN_HOST_CORE_PROVIDER_REF_SIZE;
    value.owner.vtable = const_cast<void *>(
        static_cast<const void *>(&recording_storage_vtable));
    value.owner.self = provider;
    value.owner.abi_major = REFRAIN_SERVICES_STORAGE_ABI_MAJOR;
    // The recorded provider set keeps no in-process store and does not answer
    // `resolve_store`, so the nonce is opaque here; the world and sim providers
    // record the handle they were given.
    value.store_token = provider->next_handle++;
    *out = value;
    return REFRAIN_STATUS_OK;
}

refrain_status record_storage_close(void *self,
                                    refrain_core_handle_storage_world) {
    return self == nullptr ? REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_OPEN_FAILED
                           : REFRAIN_STATUS_OK;
}

refrain_status
record_storage_read(void *, refrain_core_handle_storage_world,
                    const refrain_services_storage_chunk_key *,
                    refrain_core_chunk_buffer *,
                    refrain_services_storage_chunk_read_result *) {
    return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_NOT_FOUND;
}

void wait_storage_gate(recording_provider *provider) {
    if (provider == nullptr || !provider->block_storage_writes) {
        return;
    }
    std::unique_lock lock{provider->storage_gate_mutex};
    provider->storage_write_waiting = true;
    provider->storage_gate_cv.notify_all();
    provider->storage_gate_cv.wait(
        lock, [provider] { return provider->release_storage_writes; });
}

refrain_status record_storage_write(void *self,
                                    refrain_core_handle_storage_world,
                                    const refrain_services_storage_chunk_key *,
                                    refrain_bytes) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR;
    }
    wait_storage_gate(provider);
    ++provider->storage_writes;
    return REFRAIN_STATUS_OK;
}

refrain_status record_storage_sync(void *self,
                                   refrain_core_handle_storage_world) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR;
    }
    ++provider->storage_syncs;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_storage_write_level(void *self, refrain_core_handle_storage_world,
                           const refrain_services_storage_chunk_key *,
                           refrain_bytes, std::int32_t) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr) {
        return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR;
    }
    wait_storage_gate(provider);
    ++provider->storage_level_writes;
    return REFRAIN_STATUS_OK;
}

std::uint8_t record_storage_is_open(void *self,
                                    refrain_core_handle_storage_world) {
    return self == nullptr ? 0 : 1;
}

refrain_status
record_world_clock_state(void *self, refrain_services_world_clock_state *out) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || out == nullptr || provider->world == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    ++provider->world_clock_reads;
    const auto &clock{provider->world->clock()};
    const auto snapshot{clock.snapshot()};
    const auto weather{clock.weather()};
    out->struct_size = REFRAIN_SERVICES_WORLD_CLOCK_STATE_SIZE;
    out->game_time = snapshot.game_time;
    out->total_ticks = snapshot.total_ticks;
    out->partial_tick = snapshot.partial_tick;
    out->rate = snapshot.rate;
    out->paused = snapshot.paused ? 1 : 0;
    out->raining = weather.raining ? 1 : 0;
    out->thundering = weather.thundering ? 1 : 0;
    out->rain_time = weather.rain_time;
    out->thunder_time = weather.thunder_time;
    out->clear_weather_time = weather.clear_weather_time;
    out->rain_level = weather.rain_level;
    out->thunder_level = weather.thunder_level;
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_set_clock_ticks(void *self, std::int64_t ticks) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || provider->world == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    ++provider->world_clock_mutations;
    provider->world->clock().set_total_ticks(ticks);
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_add_clock_ticks(void *self, std::int64_t ticks) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || provider->world == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    ++provider->world_clock_mutations;
    provider->world->clock().add_total_ticks(ticks);
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_set_clock_paused(void *self, std::uint8_t paused) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || provider->world == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    ++provider->world_clock_mutations;
    provider->world->clock().set_paused(paused != 0);
    return REFRAIN_STATUS_OK;
}

refrain_status record_world_set_weather(void *self, std::uint8_t raining,
                                        std::uint8_t thundering,
                                        std::int32_t clear_time,
                                        std::int32_t rain_duration,
                                        std::int32_t thunder_duration) {
    auto *provider{static_cast<recording_provider *>(self)};
    if (provider == nullptr || provider->world == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
    }
    ++provider->world_clock_mutations;
    provider->world->clock().set_weather(raining != 0, thundering != 0,
                                         clear_time, rain_duration,
                                         thunder_duration);
    return REFRAIN_STATUS_OK;
}

// The instrumented provider set keeps its state behind the ABI calls: it
// answers the ownership declarations with "nothing in process" and refuses the
// in-process lookups, so it always takes the contract port regardless of the
// ids it is filed under.

refrain_status
record_world_capabilities(void *self,
                          refrain_services_world_world_capabilities *out) {
    if (self == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OPEN_FAILED;
    }
    abi::init_struct(*out);
    out->in_process_world = 0U;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_capabilities(void *self,
                        refrain_services_sim_sim_capabilities *out) {
    if (self == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
    }
    abi::init_struct(*out);
    out->in_process_aggregate = 0U;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_sim_acquire_aggregate(void *, refrain_services_sim_handle_sim_world,
                             refrain_services_sim_sim_aggregate *) {
    // No in-process aggregate to lend.
    return REFRAIN_SERVICES_SIM_SIM_ERROR_INVALID_HANDLE;
}

refrain_status record_storage_capabilities(
    void *self, refrain_services_storage_storage_capabilities *out) {
    if (self == nullptr || out == nullptr) {
        return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_OPEN_FAILED;
    }
    abi::init_struct(*out);
    out->in_process_store = 0U;
    return REFRAIN_STATUS_OK;
}

refrain_status
record_storage_resolve_store(void *,
                             const refrain_services_storage_storage_handle *,
                             refrain_services_storage_in_process_store *) {
    // The recorded set has no store object behind a handle, so a lookup fails
    // rather than naming a store the caller cannot use.
    return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_NOT_FOUND;
}

/// Declares an in-process store inside a capability struct stamped shorter
/// than the contract's own size, the shape an older or mismatched provider
/// build would answer with.
refrain_status
declare_misstamped_store(void *,
                         refrain_services_storage_storage_capabilities *out) {
    if (out == nullptr) {
        return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_OPEN_FAILED;
    }
    abi::init_struct(*out);
    out->struct_size = REFRAIN_SERVICES_STORAGE_STORAGE_CAPABILITIES_SIZE - 4U;
    out->in_process_store = 1U;
    return REFRAIN_STATUS_OK;
}

const refrain_services_world_vtable recording_world_vtable{
    .struct_size = REFRAIN_SERVICES_WORLD_VTABLE_SIZE,
    .abi_major = REFRAIN_SERVICES_WORLD_ABI_MAJOR,
    .abi_minor = REFRAIN_SERVICES_WORLD_ABI_MINOR,
    .abi_patch = REFRAIN_SERVICES_WORLD_ABI_PATCH,
    .open_world = &record_world_open,
    .close_world = &record_world_close,
    .chunk_at = &record_world_chunk_at,
    .block_at = &record_world_block_at,
    .height_at = &record_world_height_at,
    .is_chunk_loaded = &record_world_is_chunk_loaded,
    .apply_block_changes = &record_world_apply_changes,
    .world_tick = &record_world_tick,
    .level = &record_world_level,
    .zstd_level = &record_world_zstd_level,
    .set_zstd_level = &record_world_set_zstd_level,
    .set_zstd_policy = &record_world_set_zstd_policy,
    .loaded_chunks = &record_world_loaded_chunks,
    .column_loaded = &record_world_column_loaded,
    .chunk_stored = &record_world_chunk_stored,
    .add_ticket = &record_world_add_ticket,
    .ticket_count = &record_world_ticket_count,
    .hold_ticket = &record_world_hold_ticket,
    .remove_ticket = &record_world_remove_ticket,
    .unload_chunks = &record_world_unload_chunks,
    .resident_count = &record_world_resident_count,
    .resident_at = &record_world_resident_at,
    .unticketed_count = &record_world_unticketed_count,
    .unticketed_at = &record_world_unticketed_at,
    .chunk_payload = &record_world_chunk_payload,
    .chunk_insert = &record_world_chunk_insert,
    .block_key = &record_world_block_key,
    .intern_block = &record_world_intern_block,
    .block_state_count = &record_world_block_state_count,
    .snapshot_pending = &record_world_snapshot_pending,
    .mark_clean = &record_world_mark_clean,
    .compact_stores = &record_world_compact_stores,
    .compact_regions = &record_world_compact_regions,
    .rebuild_palette = &record_world_rebuild_palette,
    .read_gameplay = &record_world_read_gameplay,
    .write_gameplay = &record_world_write_gameplay,
    .seed = &record_world_seed,
    .set_item_table = &record_world_set_item_table,
    .spawn_resolution_pending = &record_world_spawn_resolution_pending,
    .set_spawn_resolution_pending = &record_world_set_spawn_resolution_pending,
    .stored_spawn_free = &record_world_stored_spawn_free,
    .locate_surface_spawn = &record_world_locate_surface_spawn,
    .write_spawn = &record_world_write_spawn,
    .write_resolved_spawn = &record_world_write_resolved_spawn,
    .chunk_revision = &record_world_chunk_revision,
    .snapshot_capture = &record_world_snapshot_capture,
    .snapshot_encode = &record_world_snapshot_encode,
    .snapshot_release = &record_world_snapshot_release,
    .store_clock_state = &record_world_store_clock_state,
    .set_block_light_table = &record_world_set_block_light_table,
    .chunk_dirty = &record_world_chunk_dirty,
    .clock_state = &record_world_clock_state,
    .set_clock_ticks = &record_world_set_clock_ticks,
    .add_clock_ticks = &record_world_add_clock_ticks,
    .set_clock_paused = &record_world_set_clock_paused,
    .set_weather = &record_world_set_weather,
    .capabilities = &record_world_capabilities,
};

const refrain_services_sim_vtable recording_sim_vtable{
    .struct_size = REFRAIN_SERVICES_SIM_VTABLE_SIZE,
    .abi_major = REFRAIN_SERVICES_SIM_ABI_MAJOR,
    .abi_minor = REFRAIN_SERVICES_SIM_ABI_MINOR,
    .abi_patch = REFRAIN_SERVICES_SIM_ABI_PATCH,
    .open_world = &record_sim_open,
    .close_world = &record_sim_close,
    .tick = &record_sim_tick,
    .ticks = &record_sim_ticks,
    .state_hash = &record_sim_state_hash,
    .set_blocks = &record_sim_set_blocks,
    .spawn_entity = &record_sim_spawn_entity,
    .remove_entity = &record_sim_remove_entity,
    .player_count = &record_sim_player_count,
    .player_at = &record_sim_player_at,
    .player_by_connection = &record_sim_player_by_connection,
    .add_player = &record_sim_add_player,
    .remove_player = &record_sim_remove_player,
    .set_player_transform = &record_sim_set_player_transform,
    .set_player_position = &record_sim_set_player_position,
    .set_player_view_distance = &record_sim_set_player_view_distance,
    .move_player = &record_sim_move_player,
    .jump = &record_sim_jump,
    .seed = &record_sim_seed,
    .set_spawn_point = &record_sim_set_spawn_point,
    .set_difficulty = &record_sim_set_difficulty,
    .set_hardcore = &record_sim_set_hardcore,
    .set_player_on_ground = &record_sim_set_player_on_ground,
    .set_player_health = &record_sim_set_player_health,
    .set_player_game_mode = &record_sim_set_player_game_mode,
    .set_player_input = &record_sim_set_player_input,
    .set_player_flying = &record_sim_set_player_flying,
    .set_player_selected_slot = &record_sim_set_player_selected_slot,
    .damage_player = &record_sim_damage_player,
    .respawn_player = &record_sim_respawn_player,
    .player_inventory_count = &record_sim_player_inventory_count,
    .player_inventory_at = &record_sim_player_inventory_at,
    .set_player_inventory_at = &record_sim_set_player_inventory_at,
    .add_item = &record_sim_add_item,
    .remove_item = &record_sim_remove_item,
    .damage_item = &record_sim_damage_item,
    .set_item_table = &record_sim_set_item_table,
    .set_block_light_table = &record_sim_set_block_light_table,
    .submit_player_move = &record_sim_submit_player_move,
    .player_by_entity = &record_sim_player_by_entity,
    .set_player_food = &record_sim_set_player_food,
    .add_player_experience = &record_sim_add_player_experience,
    .entity_count = &record_sim_entity_count,
    .entity_at = &record_sim_entity_at,
    .take_block_edits = &record_sim_take_block_edits,
    .take_light_changes = &record_sim_take_light_changes,
    .set_event_listener = &record_sim_set_event_listener,
    .capabilities = &record_sim_capabilities,
    .acquire_aggregate = &record_sim_acquire_aggregate,
};

const refrain_services_storage_vtable recording_storage_vtable{
    .struct_size = REFRAIN_SERVICES_STORAGE_VTABLE_SIZE,
    .abi_major = REFRAIN_SERVICES_STORAGE_ABI_MAJOR,
    .abi_minor = REFRAIN_SERVICES_STORAGE_ABI_MINOR,
    .abi_patch = REFRAIN_SERVICES_STORAGE_ABI_PATCH,
    .open_world = &record_storage_open,
    .close_world = &record_storage_close,
    .read_chunk = &record_storage_read,
    .write_chunk = &record_storage_write,
    .sync = &record_storage_sync,
    .is_open = &record_storage_is_open,
    .write_chunk_level = &record_storage_write_level,
    .capabilities = &record_storage_capabilities,
    .resolve_store = &record_storage_resolve_store,
};

/// One full stone section, enough for block reads and writes to be visible.
[[nodiscard]] auto flat_chunk() -> world::chunk {
    world::chunk chunk{};
    chunk.format_version = world::chunk_format_version;
    chunk.status = refrain::storage::chunk_status::full;
    chunk.y_pos = 0;
    refrain::storage::section_record section{};
    section.y = 0;
    section.kind = refrain::storage::section_kind::single_value;
    section.bits_per_entry = 0;
    section.block_count = static_cast<std::uint16_t>(world::section_volume);
    section.biome_kind = refrain::storage::section_kind::single_value;
    section.biome_bits_per_entry = 0;
    section.biome_palette.push_back("minecraft:plains");
    section.palette.push_back(refrain::storage::palette_entry{
        .key = "minecraft:stone",
        .count = static_cast<std::uint16_t>(world::section_volume),
        .state = 0,
    });
    chunk.sections.push_back(std::move(section));
    return chunk;
}

[[nodiscard]] auto stone_tables_bytes() -> std::vector<std::byte> {
    data::vanilla_spec spec{};
    spec.data_version = 5023;
    data::block_spec stone{};
    stone.name = "minecraft:stone";
    data::state_spec state{};
    state.vanilla_id = 1;
    state.is_default = true;
    stone.states.push_back(std::move(state));
    spec.blocks.push_back(std::move(stone));
    auto bytes{data::build_vanilla_tables(spec)};
    expect(bytes.has_value());
    return bytes ? std::move(*bytes) : std::vector<std::byte>{};
}

[[nodiscard]] auto light_tables_bytes() -> std::vector<std::byte> {
    data::vanilla_spec spec{};
    spec.data_version = 5023;
    const auto add_block = [&spec](std::string_view name,
                                   std::uint16_t vanilla_id) {
        data::block_spec block{};
        block.name = std::string{name};
        data::state_spec state{};
        state.vanilla_id = vanilla_id;
        state.is_default = true;
        block.states.push_back(std::move(state));
        spec.blocks.push_back(std::move(block));
    };
    add_block("minecraft:air", 0);
    add_block("minecraft:stone", 1);
    add_block("minecraft:torch", 2);
    spec.block_lights = {
        data::block_light_spec{.vanilla_id = 0,
                               .emission = 0,
                               .dampening = 0,
                               .can_occlude = false,
                               .use_shape_for_light_occlusion = false,
                               .shape = data::no_light_shape},
        data::block_light_spec{.vanilla_id = 1,
                               .emission = 0,
                               .dampening = 15,
                               .can_occlude = true,
                               .use_shape_for_light_occlusion = false,
                               .shape = data::no_light_shape},
        data::block_light_spec{.vanilla_id = 2,
                               .emission = 14,
                               .dampening = 0,
                               .can_occlude = false,
                               .use_shape_for_light_occlusion = false,
                               .shape = data::no_light_shape},
    };
    auto bytes{data::build_vanilla_tables(spec)};
    expect(bytes.has_value());
    return bytes ? std::move(*bytes) : std::vector<std::byte>{};
}

[[nodiscard]] auto open_flat_world(const std::filesystem::path &directory,
                                   std::int64_t seed = 0, bool load = true,
                                   int columns = 1)
    -> std::optional<sim::world> {
    if (!world::create_world(directory.string(), seed, "world")) {
        return std::nullopt;
    }
    auto store{world::world_store::open(directory.string())};
    if (!store) {
        return std::nullopt;
    }
    for (int column{0}; column < columns; ++column) {
        auto chunk{flat_chunk()};
        if (!store->write_chunk({column, 0}, chunk)) {
            return std::nullopt;
        }
    }
    if (!store->commit()) {
        return std::nullopt;
    }
    store = {};
    auto opened{sim::world::open(directory.string())};
    if (!opened) {
        return std::nullopt;
    }
    // The runtime loads columns on demand; a test that reads blocks first has
    // to load the column, otherwise `block_at` correctly reports air.
    if (load && !opened->ensure_chunk({0, 0})) {
        return std::nullopt;
    }
    return std::optional<sim::world>{std::move(*opened)};
}

[[nodiscard]] auto recording_handles(recording_provider &provider)
    -> server::server_service_handles {
    return server::server_service_handles{
        .world = &recording_world_vtable,
        .world_self = &provider,
        .sim = &recording_sim_vtable,
        .sim_self = &provider,
        .storage = &recording_storage_vtable,
        .storage_self = &provider,
        .world_provider = "refrain.world.vanilla",
        .sim_provider = "refrain.sim.vanilla",
        .storage_provider = "refrain.storage.rwf",
    };
}

/// The same instrumented tables under ids a composition would not recognise.
/// The ids carry no weight in the selection rule: what decides is what the
/// capability calls answer, and these tables declare out-of-process state.
[[nodiscard]] auto recording_contract_handles(recording_provider &provider)
    -> server::server_service_handles {
    auto handles{recording_handles(provider)};
    handles.world_provider = "test.recording.world";
    handles.sim_provider = "test.recording.sim";
    handles.storage_provider = "test.recording.storage";
    return handles;
}

/// The active providers under ids that name no known composition. The tables
/// still answer their own capability calls, so the selection rule reaches them
/// the same way it reaches the first-party ones: an identifier decides nothing.
[[nodiscard]] auto real_contract_handles(const refrain::mod::host &host)
    -> std::optional<server::server_service_handles> {
    const auto world{host.services().active_provider("refrain:world")};
    const auto sim{host.services().active_provider("refrain:sim")};
    const auto storage{host.services().active_provider("refrain:storage")};
    if (!world || !sim || !storage || world->instance == nullptr ||
        sim->instance == nullptr || storage->instance == nullptr) {
        return std::nullopt;
    }
    const auto *world_api{
        static_cast<const refrain::mod::provider_api *>(world->instance)};
    const auto *sim_api{
        static_cast<const refrain::mod::provider_api *>(sim->instance)};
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

[[maybe_unused]] const suite world_port_tests = [] {
    "world port/cached provider generations are validated at the boundary"_test =
        [] {
            kernel::service_registry registry;
            int world_table{0};
            int world_self{0};
            mod::provider_api api{
                .vtable = &world_table, .self = &world_self, .abi_major = 1};
            kernel::provider_info info{};
            info.service = "refrain:world";
            info.id = "test.world";
            info.version = "1.0.0";
            info.instance = &api;
            expect(registry.add_provider(std::move(info)).has_value());
            expect(registry.select_active("refrain:world", "test.world")
                       .has_value());
            expect(registry.commit_epoch().has_value());

            server::server_service_handles handles{};
            handles.world =
                reinterpret_cast<const refrain_services_world_vtable *>(
                    &world_table);
            handles.world_self = &world_self;
            // No stamp means the struct was not built from a registry query;
            // there is no generation to validate.
            expect(server::validate_cached_providers(handles, registry)
                       .has_value());
            handles.world_generation = 1;
            expect(server::validate_cached_providers(handles, registry)
                       .has_value());
            // A committed replacement stales the cached stamp.
            handles.world_generation = 2;
            const auto stale{
                server::validate_cached_providers(handles, registry)};
            expect(!stale.has_value());
            if (!stale) {
                expect(stale.error().code == refrain::error_code::stale);
            }
            // A retired slot is stale for the generation that was committed.
            expect(registry.stage_retire("refrain:world").has_value());
            expect(registry.commit_epoch().has_value());
            handles.world_generation = 1;
            const auto retired{
                server::validate_cached_providers(handles, registry)};
            expect(!retired.has_value());
            if (!retired) {
                expect(retired.error().code == refrain::error_code::stale);
            }
        };

    "world port/direct forwards block, chunk, hash and snapshot operations"_test =
        [] {
            test_support::scratch_directory directory{};
            const auto world_path{directory.path() / "world"};
            auto opened{open_flat_world(world_path)};
            expect(opened.has_value());
            if (!opened) {
                return;
            }
            auto port{server::make_borrowed_world_port(*opened)};
            expect(port != nullptr);
            if (!port) {
                return;
            }

            const sim::block_pos stone_pos{0, 2, 0};
            expect(port->block_at(stone_pos) == opened->block_at(stone_pos));
            expect(port->block_at(stone_pos) != sim::air_block);
            expect(port->block_key(port->block_at(stone_pos)) ==
                   "minecraft:stone");
            expect(port->players() != nullptr);
            expect(port->registry() != nullptr);
            expect(port->events() != nullptr);
            expect(port->items() != nullptr);
            expect(port->entities() != nullptr);
            expect(port->ticks() == 0);

            // The entity projection follows the simulation's ascending logical
            // id order and carries the component values; the console entity
            // listing reads this map.
            const auto pig{port->spawn_entity("minecraft:pig", 0.5, 20.5, 0.5)};
            const auto cow{port->spawn_entity("minecraft:cow", 3.5, 30.0, 3.5)};
            expect(pig.has_value() && *pig == 1U);
            expect(cow.has_value() && *cow == 2U);
            const auto *entities{port->entities()};
            expect(entities != nullptr);
            if (entities != nullptr) {
                expect(entities->size() == 2U);
                expect(entities->begin()->first == 1U);
                expect(entities->begin()->second.type == "minecraft:pig");
                expect(entities->begin()->second.y == 20.5);
                expect(entities->rbegin()->first == 2U);
                expect(entities->rbegin()->second.type == "minecraft:cow");
            }
            expect(port->remove_entity(1U));
            const auto *remaining{port->entities()};
            expect(remaining != nullptr);
            if (remaining != nullptr) {
                expect(remaining->size() == 1U);
                expect(remaining->begin()->first == 2U);
            }

            const auto loaded{port->chunk_load({0, 0})};
            expect(loaded.has_value());
            if (loaded) {
                expect(*loaded != nullptr);
                expect((*loaded)->sections.size() == 1U);
            }

            const auto interned{port->intern_block("minecraft:dirt")};
            expect(interned.has_value());
            if (!interned) {
                return;
            }
            expect(*interned != sim::air_block);
            expect(port->block_key(*interned) == "minecraft:dirt");

            const sim::block_change change{.pos = stone_pos,
                                           .old_state =
                                               port->block_at(stone_pos),
                                           .new_state = *interned};
            auto applied{port->set_blocks(
                std::span<const sim::block_change>{&change, 1})};
            expect(applied.has_value());
            if (applied) {
                expect(*applied == 1U);
            }
            expect(port->block_at(stone_pos) == *interned);
            expect(port->state_hash() == opened->state_hash());

            auto pending{port->snapshot_pending()};
            expect(pending.has_value() && !pending->empty());
            auto written{port->write_pending(*pending)};
            expect(written.has_value());
            if (written) {
                port->mark_clean(*written);
            }
            const auto after{port->snapshot_pending()};
            expect(after.has_value() && after->empty());
            expect(port->flush().has_value());
            expect(port->store_valid());
            expect(!port->open(world_path.string()).has_value());
        };

    "world port/selection follows declarations, never provider ids"_test = [] {
        // The instrumented tables do not answer the capability calls, so no
        // id they are filed under selects the direct port.
        recording_provider provider{};
        const auto first_party_ids{recording_handles(provider)};
        expect(!server::supports_direct_world_port(first_party_ids));
        expect(server::select_world_port(first_party_ids) ==
               server::world_port_choice::contract);

        const auto other_ids{recording_contract_handles(provider)};
        expect(!server::supports_direct_world_port(other_ids));
        expect(server::select_world_port(other_ids) ==
               server::world_port_choice::contract);

        // A provider that declares an in-process object selects the direct
        // port under an id naming no known composition, which is what an
        // independent implementation of the contract sees.
        auto declaring{other_ids};
        refrain_services_world_vtable world_table{recording_world_vtable};
        world_table.capabilities =
            &refrain::test::detail::declare_in_process_world;
        refrain_services_sim_vtable sim_table{recording_sim_vtable};
        sim_table.capabilities =
            &refrain::test::detail::declare_in_process_aggregate;
        refrain_services_storage_vtable storage_table{recording_storage_vtable};
        storage_table.capabilities =
            &refrain::test::detail::declare_in_process_store;
        declaring.world = &world_table;
        declaring.sim = &sim_table;
        declaring.storage = &storage_table;
        expect(server::supports_direct_world_port(declaring));
        expect(server::select_world_port(declaring) ==
               server::world_port_choice::direct);

        // One provider withholding the declaration is enough: a set that
        // cannot be served wholly in process takes the contract path.
        auto withheld{declaring};
        refrain_services_storage_vtable silent_storage{
            recording_storage_vtable};
        withheld.storage = &silent_storage;
        expect(!server::supports_direct_world_port(withheld));
        expect(server::select_world_port(withheld) ==
               server::world_port_choice::contract);

        // An incomplete handle set is not a direct-capable set: the probe
        // needs a table and an instance for each of the three services.
        auto missing{declaring};
        missing.sim_self = nullptr;
        expect(!server::supports_direct_world_port(missing));

        // A table stamped with the length of an earlier layout is not read
        // past that length even if it happens to carry a capability slot: the
        // provider may not have initialised it, so the set stays on the
        // contract path.
        auto predating{declaring};
        refrain_services_world_vtable old_world{world_table};
        old_world.struct_size =
            static_cast<std::uint32_t>(old_world.struct_size - sizeof(void *));
        predating.world = &old_world;
        expect(!server::supports_direct_world_port(predating));
        expect(server::select_world_port(predating) ==
               server::world_port_choice::contract);

        // A full-length table that leaves the capability slot empty does not
        // declare anything; the probe is only offered when the slot is filled.
        auto silent{declaring};
        refrain_services_sim_vtable silent_sim{sim_table};
        silent_sim.capabilities = nullptr;
        silent.sim = &silent_sim;
        expect(!server::supports_direct_world_port(silent));
        expect(server::select_world_port(silent) ==
               server::world_port_choice::contract);

        // An answer whose own length stamp does not match the contract's
        // version is treated as an unknown layout, not as a declaration: a
        // provider that filled the wrong struct must not select the direct
        // port on the strength of a field the runtime cannot locate.
        auto misstamped{declaring};
        refrain_services_storage_vtable misstamped_storage{storage_table};
        misstamped_storage.capabilities = &declare_misstamped_store;
        misstamped.storage = &misstamped_storage;
        expect(!server::supports_direct_world_port(misstamped));
        expect(server::select_world_port(misstamped) ==
               server::world_port_choice::contract);
    };

    "world port/contract routes every operation through the provider ABI"_test =
        [] {
            test_support::scratch_directory directory{};
            const auto world_path{directory.path() / "world"};
            auto opened{open_flat_world(world_path)};
            expect(opened.has_value());
            if (!opened) {
                return;
            }
            recording_provider provider{.world = &*opened};
            auto handles{recording_contract_handles(provider)};
            auto port{server::make_world_port(handles)};
            expect(port != nullptr);
            if (!port) {
                return;
            }
            expect(port->open(world_path.string()).has_value());
            expect(provider.storage_opens == 1);
            expect(provider.world_opens == 1);
            expect(provider.sim_opens == 1);
            // One store, handed down: both providers received the handle the
            // runtime opened from the level directory.
            expect(provider.world_storage.world == provider.storage_world);
            expect(provider.sim_storage.world == provider.storage_world);
            expect(provider.world_storage.owner.vtable != nullptr);
            expect(provider.sim_storage.owner.vtable != nullptr);

            const sim::block_pos stone_pos{0, 2, 0};
            expect(port->block_at(stone_pos) != sim::air_block);
            expect(provider.world_block_reads > 0);

            auto applied{port->set_block(stone_pos, sim::air_block)};
            expect(applied.has_value());
            expect(provider.sim_set_blocks == 1);
            expect(port->block_at(stone_pos) == sim::air_block);

            const auto interned{port->intern_block("minecraft:stone")};
            expect(interned.has_value());
            if (interned) {
                expect(*interned != sim::air_block);
                expect(port->block_key(*interned) == "minecraft:stone");
            }

            const auto hash{port->state_hash()};
            expect(data::to_hex(hash) == data::to_hex(opened->state_hash()));
            expect(port->ticks() == opened->ticks());
            port->tick();
            expect(provider.sim_ticks == 1);

            expect(port->flush().has_value());
            // The dirty column was snapshotted through `refrain:world`,
            // written through `refrain:storage` at the adaptive level, and
            // committed; `flush()` then syncs the store once more.
            expect(provider.world_snapshot_requests == 0);
            expect(provider.world_snapshot_captures == 1);
            expect(provider.world_snapshot_encodes == 1);
            expect(provider.world_snapshot_releases == 0);
            expect(provider.world_clock_states == 1);
            expect(provider.storage_level_writes == 1);
            expect(provider.world_clean_marks == 1);
            expect(provider.storage_syncs == 2);
            expect(port->store_valid());

            auto chunk{flat_chunk()};
            expect(port->write_chunk({0, 0}, chunk).has_value());
            expect(provider.storage_writes == 1);
            expect(port->commit().has_value());
            expect(provider.storage_syncs == 3);

            // The boot projection is one ABI call; its fields come from the
            // same level record and chunk state the direct port reads.
            const auto level{port->level()};
            const auto expected{opened->store().project_level()};
            expect(level.has_value());
            expect(expected.has_value());
            if (level && expected) {
                expect(level->level.data_version ==
                       expected->level.data_version);
                expect(level->level.seed == expected->level.seed);
                expect(level->level.spawn_x == expected->level.spawn_x);
                expect(level->level.spawn_y == expected->level.spawn_y);
                expect(level->level.spawn_z == expected->level.spawn_z);
                expect(level->level.time == expected->level.time);
                expect(level->level.level_name == expected->level.level_name);
                expect(level->level.game_mode == expected->level.game_mode);
                expect(level->level.hardcore == expected->level.hardcore);
                expect(level->level.difficulty == expected->level.difficulty);
                expect(level->level.difficulty_locked ==
                       expected->level.difficulty_locked);
                expect(level->has_chunks == expected->has_chunks);
            }
            expect(provider.world_levels == 1);

            // The packet payload and snapshot lifecycle cross the contract:
            // the loaded column decodes back into a runtime chunk and an empty
            // pending batch still syncs cleanly.
            const auto loaded{port->chunk_load({0, 0})};
            expect(loaded.has_value());
            if (loaded) {
                expect(*loaded != nullptr);
                expect(provider.world_payloads >= 1);
            }
            const auto payload_calls{provider.world_payloads};
            const auto cached{port->chunk_load({0, 0})};
            expect(cached.has_value());
            if (loaded && cached) {
                expect(*cached == *loaded);
            }
            expect(provider.world_revisions >= 1);
            expect(provider.world_dirty_checks >= 1);
            expect(provider.world_payloads == payload_calls);
            // A provider-side cleanup outside the port is reflected by the
            // lightweight dirty query without reloading the payload.
            if (interned) {
                expect(opened->set_block(stone_pos, *interned).has_value());
            }
            const auto refreshed{port->chunk_load({0, 0})};
            expect(refreshed.has_value());
            const auto payloads_after_dirty{provider.world_payloads};
            auto *live{opened->find_chunk({0, 0})};
            expect(live != nullptr);
            if (live != nullptr) {
                expect(live->dirty);
                sim::snapshot_entry ack{};
                ack.pos = {0, 0};
                ack.revision = live->revision;
                const std::span<const sim::snapshot_entry> acks{&ack, 1};
                opened->mark_clean(acks);
                expect(!live->dirty);
            }
            const auto reflected{port->chunk_load({0, 0})};
            expect(reflected.has_value());
            if (reflected) {
                expect(!(*reflected)->dirty);
            }
            expect(provider.world_payloads == payloads_after_dirty);
            expect(port->write_pending(std::span<const sim::pending_snapshot>{})
                       .has_value());

            port->close();
            expect(provider.world_closes == 1);
        };

    "world port/a mixed composition opens through the contract port"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        // One first-party id used to make the port refuse the composition,
        // because that provider would have opened its own store.
        handles.world_provider = "refrain.world.vanilla";
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(world_path.string()).has_value());
        expect(provider.storage_opens == 1);
        expect(provider.world_opens == 1);
        expect(provider.sim_opens == 1);
        expect(provider.world_storage.world == provider.storage_world);
        port->close();
    };

    "world port/a second runtime over one level directory is refused"_test =
        [] {
            auto spec{refrain::mod::load_gamepack_spec(
                std::string{REFRAIN_SOURCE_DIR} + "/gamepack/gamepack.toml",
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
            refrain::mod::host host{};
            const std::span<const std::byte> image{
                refrain::builtin::image_data(), refrain::builtin::image_size()};
            expect(static_cast<bool>(host.load(*plan, image)));
            const auto handles{real_contract_handles(host)};
            expect(handles.has_value());
            if (!handles) {
                return;
            }

            test_support::scratch_directory directory{};
            const auto world_path{directory.path() / "world"};
            {
                auto store{world::world_store::create(world_path.string())};
                expect(store.has_value());
                if (!store) {
                    return;
                }
                auto chunk{flat_chunk()};
                expect(static_cast<bool>(store->write_chunk({0, 0}, chunk)));
                expect(static_cast<bool>(store->commit()));
            }

            auto first{server::make_contract_world_port(*handles)};
            expect(first != nullptr);
            if (!first) {
                return;
            }
            expect(first->open(world_path.string()).has_value());
            expect(first->store_valid());

            // A second runtime over the same directory gets no second store:
            // the storage provider already owns it.
            auto second{server::make_contract_world_port(*handles)};
            expect(second != nullptr);
            if (second) {
                const auto reopened{second->open(world_path.string())};
                expect(!reopened.has_value());
                if (!reopened) {
                    expect(reopened.error().message.find("refrain:storage") !=
                           std::string::npos);
                }
                second->close();
            }
            // The refused open left the running runtime untouched.
            expect(first->store_valid());
            expect(first->ticks() == 0);

            first->close();
            expect(!first->store_valid());

            // The first runtime released the directory, so the next one opens
            // it.
            auto third{server::make_contract_world_port(*handles)};
            expect(third != nullptr);
            if (third) {
                expect(third->open(world_path.string()).has_value());
                third->close();
            }
        };

    "world port/contract boot projection matches the direct port"_test = [] {
        test_support::scratch_directory directory{};
        const auto direct_path{directory.path() / "direct"};
        const auto contract_path{directory.path() / "contract"};
        auto direct_world{open_flat_world(direct_path, 424242)};
        expect(direct_world.has_value());
        if (!direct_world) {
            return;
        }
        auto direct_port{server::make_borrowed_world_port(*direct_world)};
        expect(direct_port != nullptr);
        if (!direct_port) {
            return;
        }

        auto contract_world{open_flat_world(contract_path, 424242)};
        expect(contract_world.has_value());
        if (!contract_world) {
            return;
        }
        recording_provider provider{.world = &*contract_world};
        auto contract_port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(contract_port != nullptr);
        if (!contract_port) {
            return;
        }
        expect(contract_port->open(contract_path.string()).has_value());

        const auto direct{direct_port->level()};
        const auto contract{contract_port->level()};
        expect(direct.has_value());
        expect(contract.has_value());
        if (direct && contract) {
            expect(contract->level.data_version == direct->level.data_version);
            expect(contract->level.seed == direct->level.seed);
            expect(contract->level.spawn_x == direct->level.spawn_x);
            expect(contract->level.spawn_y == direct->level.spawn_y);
            expect(contract->level.spawn_z == direct->level.spawn_z);
            expect(contract->level.time == direct->level.time);
            expect(contract->level.level_name == direct->level.level_name);
            expect(contract->level.level_name == "world");
            expect(contract->level.game_mode == direct->level.game_mode);
            expect(contract->level.hardcore == direct->level.hardcore);
            expect(contract->level.difficulty == direct->level.difficulty);
            expect(contract->level.difficulty_locked ==
                   direct->level.difficulty_locked);
            // The flat column written at creation is the "resume this world"
            // signal the boot path reads.
            expect(contract->has_chunks);
            expect(contract->has_chunks == direct->has_chunks);
        }
        contract_port->close();

        // A store without a column projects as empty, so the runtime fills the
        // spawn area instead of resuming a world that does not exist yet.
        const auto fresh_path{directory.path() / "fresh"};
        expect(static_cast<bool>(
            world::create_world(fresh_path.string(), 7, "fresh")));
        auto fresh{sim::world::open(fresh_path.string())};
        expect(fresh.has_value());
        if (!fresh) {
            return;
        }
        recording_provider fresh_provider{.world = &*fresh};
        auto fresh_port{server::make_world_port(
            recording_contract_handles(fresh_provider))};
        expect(fresh_port != nullptr);
        if (!fresh_port) {
            return;
        }
        expect(fresh_port->open(fresh_path.string()).has_value());
        const auto fresh_projection{fresh_port->level()};
        expect(fresh_projection.has_value());
        if (fresh_projection) {
            expect(!fresh_projection->has_chunks);
            expect(fresh_projection->level.seed == 7);
        }
        fresh_port->close();
    };

    "world port/contract boots a scripted world and matches direct tick "
    "hashes"_test = [] {
        test_support::scratch_directory directory{};
        const auto direct_path{directory.path() / "direct"};
        const auto contract_path{directory.path() / "contract"};
        auto direct_world{open_flat_world(direct_path)};
        expect(direct_world.has_value());
        if (!direct_world) {
            return;
        }
        auto direct_port{server::make_borrowed_world_port(*direct_world)};
        expect(direct_port != nullptr);
        if (!direct_port) {
            return;
        }

        auto contract_world{open_flat_world(contract_path)};
        expect(contract_world.has_value());
        if (!contract_world) {
            return;
        }
        recording_provider provider{.world = &*contract_world};
        auto contract_port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(contract_port != nullptr);
        if (!contract_port) {
            return;
        }
        expect(contract_port->open(contract_path.string()).has_value());

        // Boot: read the projection and take the empty-world decision from
        // it. The flat column means no spawn fill is due.
        const auto direct_boot{direct_port->level()};
        const auto contract_boot{contract_port->level()};
        expect(direct_boot.has_value());
        expect(contract_boot.has_value());
        if (!direct_boot || !contract_boot) {
            contract_port->close();
            return;
        }
        expect(contract_boot->has_chunks);
        expect(provider.world_levels == 1);

        // The same script over both ports: dig, place, tick, hash. A block
        // state id of 1 is `minecraft:stone`, which both worlds intern in the
        // same order from the same stored column.
        constexpr sim::block_state_id stone{1};
        const auto script = [](server::world_port &port) {
            std::vector<data::digest32> hashes{};
            hashes.reserve(8);
            for (int tick = 0; tick < 8; ++tick) {
                if (tick == 1) {
                    expect(
                        port.set_block({0, 1, 0}, sim::air_block).has_value());
                } else if (tick == 3) {
                    expect(port.set_block({1, 40, 1}, stone).has_value());
                } else if (tick == 5) {
                    expect(
                        port.set_block({2, 2, 2}, sim::air_block).has_value());
                } else if (tick == 6) {
                    expect(port.set_block({3, 40, 3}, stone).has_value());
                }
                port.tick();
                hashes.push_back(port.state_hash());
            }
            return hashes;
        };
        const auto direct_hashes{script(*direct_port)};
        const auto contract_hashes{script(*contract_port)};
        expect(direct_hashes.size() == 8U);
        expect(direct_hashes.size() == contract_hashes.size());
        expect(provider.sim_ticks == 8);
        for (std::size_t index{0}; index < direct_hashes.size(); ++index) {
            expect(data::to_hex(direct_hashes[index]) ==
                   data::to_hex(contract_hashes[index]));
        }
        contract_port->close();
    };

    "world port/contract reports unsupported when the provider has no level "
    "projection"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        // A table of the current length may still leave the slot empty; the
        // port must report the operation by name instead of calling through
        // null.
        auto without_level{recording_world_vtable};
        without_level.level = nullptr;
        handles.world = &without_level;
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(world_path.string()).has_value());
        const auto level{port->level()};
        expect(!level.has_value());
        if (!level) {
            expect(level.error() ==
                   refrain::services::world::world_error::not_implemented);
            expect(refrain::error_segment(level.error().code) ==
                   refrain::services::world::world_error_domain.segment);
            expect(level.error().message.find("level") != std::string::npos);
        }
        expect(provider.world_levels == 0);
        port->close();
    };

    "world port/contract refuses a provider table from an older layout"_test =
        [] {
            test_support::scratch_directory directory{};
            const auto world_path{directory.path() / "world"};
            auto opened{open_flat_world(world_path)};
            expect(opened.has_value());
            if (!opened) {
                return;
            }
            recording_provider provider{.world = &*opened};
            auto handles{recording_contract_handles(provider)};
            // Before the compression settings the table ended after `level`,
            // so a provider built against it declares a shorter table.
            auto previous{recording_world_vtable};
            previous.struct_size = static_cast<std::uint32_t>(
                REFRAIN_SERVICES_WORLD_VTABLE_SIZE - 3 * sizeof(void *));
            handles.world = &previous;
            auto port{server::make_world_port(handles)};
            expect(port != nullptr);
            if (!port) {
                return;
            }
            const auto result{port->open(world_path.string())};
            expect(!result.has_value());
            if (!result) {
                expect(result.error().code ==
                       refrain::error_code::version_mismatch);
                expect(result.error().message.find("refrain:world") !=
                       std::string::npos);
            }
            expect(provider.storage_opens == 0);
        };

    boost::ut::tag("slow") /
        "world port/run_server applies the compression settings through the "
        "contract port"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        server::server_run_options options{};
        options.world_path = world_path.string();
        options.ticks = 1;
        options.world_zstd_level = 12;
        options.zstd_near_level = 2;
        options.zstd_mid_level = 4;
        options.zstd_far_level = 8;
        options.zstd_near_radius = 3;
        options.zstd_mid_radius = 9;
        // The runtime boots past the projection, asks the provider for it
        // again after configuring the store, registers the console player and
        // reaches the tick loop over the player projection.
        expect(server::run_server(options, handles, *port) == 0);
        expect(provider.storage_opens == 1);
        expect(provider.world_opens == 1);
        expect(provider.sim_opens == 1);
        expect(provider.world_levels == 2);
        expect(provider.zstd_level_calls == 1);
        expect(provider.zstd_level_requested == 12);
        expect(provider.effective_zstd_level == 12);
        expect(provider.zstd_policy_calls == 1);
        expect(provider.zstd_policy_applied.near_level == 2);
        expect(provider.zstd_policy_applied.mid_level == 4);
        expect(provider.zstd_policy_applied.far_level == 8);
        expect(provider.zstd_policy_applied.near_radius == 3);
        expect(provider.zstd_policy_applied.mid_radius == 9);
        // One tick ran; the console player was registered through the
        // connection-addressed call and the whole table was read once at boot,
        // once at the tick boundary and once for the survival sync after it.
        expect(provider.sim_ticks == 1);
        expect(provider.sim_player_adds == 1);
        expect(provider.sim_player_counts == 3);
        expect(provider.sim_player_reads == 3);
    };

    "world port/contract hands the compression settings to the provider"_test =
        [] {
            test_support::scratch_directory directory{};
            const auto world_path{directory.path() / "world"};
            auto opened{open_flat_world(world_path)};
            expect(opened.has_value());
            if (!opened) {
                return;
            }
            recording_provider provider{.world = &*opened};
            auto port{
                server::make_world_port(recording_contract_handles(provider))};
            expect(port != nullptr);
            if (!port) {
                return;
            }
            expect(port->open(world_path.string()).has_value());

            // A provider that applies compression settings answers with the
            // level it currently uses, then the one the port configured.
            const auto initial{port->zstd_level()};
            expect(initial.has_value());
            if (initial) {
                expect(*initial == 3);
            }
            expect(port->set_zstd_level(14).has_value());
            expect(provider.zstd_level_calls == 1);
            expect(provider.zstd_level_requested == 14);
            expect(provider.effective_zstd_level == 14);
            const auto configured{port->zstd_level()};
            expect(configured.has_value());
            if (configured) {
                expect(*configured == 14);
            }

            const sim::zstd_policy policy{.near_level = 2,
                                          .mid_level = 5,
                                          .far_level = 9,
                                          .near_radius = 4,
                                          .mid_radius = 10};
            expect(port->set_zstd_policy(policy).has_value());
            expect(provider.zstd_policy_calls == 1);
            expect(provider.zstd_policy_applied.near_level == 2);
            expect(provider.zstd_policy_applied.mid_level == 5);
            expect(provider.zstd_policy_applied.far_level == 9);
            expect(provider.zstd_policy_applied.near_radius == 4);
            expect(provider.zstd_policy_applied.mid_radius == 10);
            port->close();
        };

    "world port/contract reports a rejected compression setting"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(world_path.string()).has_value());

        // A provider that answers the call and rejects the value is an error;
        // the provider's own state shows it was asked.
        const auto rejected{port->set_zstd_level(0)};
        expect(!rejected.has_value());
        if (!rejected) {
            expect(rejected.error() ==
                   refrain::services::world::world_error::out_of_bounds);
            expect(refrain::error_segment(rejected.error().code) ==
                   refrain::services::world::world_error_domain.segment);
            expect(rejected.error().message.find("set_zstd_level") !=
                   std::string::npos);
        }
        expect(provider.zstd_level_calls == 1);
        expect(provider.effective_zstd_level == 3);
        // The rejected value was not applied: the provider still reports the
        // level it had before.
        const auto level{port->zstd_level()};
        expect(level.has_value());
        if (level) {
            expect(*level == 3);
        }

        const auto rejected_policy{
            port->set_zstd_policy(sim::zstd_policy{.near_radius = -1})};
        expect(!rejected_policy.has_value());
        if (!rejected_policy) {
            expect(rejected_policy.error() ==
                   refrain::services::world::world_error::out_of_bounds);
            expect(refrain::error_segment(rejected_policy.error().code) ==
                   refrain::services::world::world_error_domain.segment);
            expect(rejected_policy.error().message.find("set_zstd_policy") !=
                   std::string::npos);
        }
        expect(provider.zstd_policy_calls == 1);
        port->close();
    };

    boost::ut::tag("slow") /
        "world port/run_server proceeds when the provider has no compression "
        "settings"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        auto without_settings{recording_world_vtable};
        without_settings.zstd_level = nullptr;
        without_settings.set_zstd_level = nullptr;
        without_settings.set_zstd_policy = nullptr;
        handles.world = &without_settings;
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }

        // Capture the skip through the logger's file sink: the port reports
        // the setting once so an operator who pinned it learns it was ignored.
        const auto log_path{directory.path() / "zstd-skip.log"};
        refrain::log::shutdown();
        refrain::log::config cfg{};
        cfg.console_level = refrain::log::level::off;
        cfg.file_path = log_path.string();
        cfg.file_level = refrain::log::level::info;
        expect(static_cast<bool>(refrain::log::init(cfg)));

        server::server_run_options options{};
        options.world_path = world_path.string();
        options.ticks = 1;
        options.world_zstd_level = 12;
        expect(server::run_server(options, handles, *port) == 0);
        refrain::log::shutdown();
        const auto text{read_text(log_path)};

        // The runtime got past the configuration step (it projected the level
        // a second time afterwards) and ran the tick loop.
        expect(provider.world_levels == 2);
        expect(provider.zstd_level_calls == 0);
        expect(provider.zstd_policy_calls == 0);
        expect(provider.sim_ticks == 1);
        expect(text.find("zstd level 12 is not applied") != std::string::npos)
            << text;
        expect(count_occurrences(text, "zstd level 12 is not applied") == 1U)
            << text;
        expect(text.find("zstd policy is not applied") != std::string::npos)
            << text;
        expect(count_occurrences(text, "zstd policy is not applied") == 1U)
            << text;
        expect(text.find("ran 1 ticks") != std::string::npos) << text;
    };

    "world port/run_server reports a provider that rejects the zstd "
    "level"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }

        const auto log_path{directory.path() / "zstd-rejected.log"};
        refrain::log::shutdown();
        refrain::log::config cfg{};
        cfg.console_level = refrain::log::level::off;
        cfg.file_path = log_path.string();
        cfg.file_level = refrain::log::level::info;
        expect(static_cast<bool>(refrain::log::init(cfg)));

        server::server_run_options options{};
        options.world_path = world_path.string();
        options.ticks = 1;
        options.world_zstd_level = 0;
        expect(server::run_server(options, handles, *port) == 1);
        refrain::log::shutdown();
        const auto text{read_text(log_path)};

        // The rejected value stops the boot and the failure is reported; the
        // second projection never happens.
        expect(provider.world_levels == 1);
        expect(provider.zstd_level_calls == 1);
        expect(provider.zstd_level_requested == 0);
        expect(provider.effective_zstd_level == 3);
        expect(text.find("set_zstd_level") != std::string::npos) << text;
        expect(text.find("world_error::out_of_bounds") != std::string::npos)
            << text;
        expect(text.find("contract_error") != std::string::npos) << text;
    };

    "world port/run_server stops the listener before unwinding when console "
    "setup fails"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        const auto network_path{directory.path() / "network.toml"};
        {
            std::ofstream stream{network_path,
                                 std::ios::binary | std::ios::trunc};
            stream << "bind_host = \"127.0.0.1\"\nport = 0\n"
                      "online_mode = false\n";
        }
        auto store{refrain::core::config::store::empty()};
        expect(static_cast<bool>(
            store.mount({.name = "network", .path = network_path.string()})));
        expect(static_cast<bool>(store.load_all()));
        auto view{store.module("network")};
        expect(static_cast<bool>(view));
        if (!view) {
            return;
        }
        server::server_run_options options{};
        options.world_path = world_path.string();
        options.ticks = 1;
        options.network = *view;
        options.protocol = refrain::test::make_test_protocol();
        // The console rejects a command file and a replay script together
        // after the listener has already started.
        options.command_file = "commands.txt";
        options.script_file = "script.txt";
        expect(server::run_server(options, handles, *port) == 1);
        expect(provider.sim_ticks == 0);
    };

    "world port/run_server stops when no provider answers the level "
    "projection"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        auto without_level{recording_world_vtable};
        without_level.level = nullptr;
        handles.world = &without_level;
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        server::server_run_options options{};
        options.world_path = world_path.string();
        options.ticks = 1;
        // The contract port opens the provider set, the runtime asks for the
        // level projection and stops; no listener, no tick loop.
        expect(server::run_server(options, handles, *port) == 1);
        expect(provider.world_opens == 1);
        expect(provider.sim_opens == 1);
        expect(provider.storage_opens == 1);
        expect(provider.world_levels == 0);
        expect(provider.sim_ticks == 0);
    };

    "world port/contract projects the player table and addresses writes by "
    "connection"_test = [] {
        test_support::scratch_directory directory{};
        const auto direct_path{directory.path() / "direct"};
        const auto contract_path{directory.path() / "contract"};
        auto direct_world{open_flat_world(direct_path, 99)};
        expect(direct_world.has_value());
        if (!direct_world) {
            return;
        }
        auto direct_port{server::make_borrowed_world_port(*direct_world)};
        expect(direct_port != nullptr);
        if (!direct_port) {
            return;
        }
        auto contract_world{open_flat_world(contract_path, 99)};
        expect(contract_world.has_value());
        if (!contract_world) {
            return;
        }
        recording_provider provider{.world = &*contract_world};
        auto contract_port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(contract_port != nullptr);
        if (!contract_port) {
            return;
        }
        expect(contract_port->open(contract_path.string()).has_value());

        const auto same_registration =
            [](server::world_port &port, std::uint64_t connection,
               std::string name, std::uint32_t slots) {
                return port.add_player(sim::player_table::registration{
                    .connection = connection,
                    .name = std::move(name),
                    .world = "overworld",
                    .x = 1.5,
                    .y = 64.0,
                    .z = -2.5,
                    .game_mode = 1,
                    .inventory_slots = slots,
                });
            };
        const auto direct_console{
            same_registration(*direct_port, 0, "@console", 0)};
        const auto contract_console{
            same_registration(*contract_port, 0, "@console", 0)};
        expect(direct_console.has_value());
        expect(contract_console.has_value());
        if (!direct_console || !contract_console) {
            contract_port->close();
            return;
        }
        expect(*direct_console == *contract_console);
        const auto direct_alice{
            same_registration(*direct_port, 5, "Alice", 36)};
        const auto contract_alice{
            same_registration(*contract_port, 5, "Alice", 36)};
        expect(direct_alice.has_value());
        expect(contract_alice.has_value());
        if (!direct_alice || !contract_alice) {
            contract_port->close();
            return;
        }
        expect(*direct_alice == *contract_alice);
        expect(provider.sim_player_adds == 2);

        // One bulk read per tick: the count plus the indexed accessor. The
        // projection matches the direct port field for field.
        const auto direct_count{direct_port->player_count()};
        const auto contract_count{contract_port->player_count()};
        expect(direct_count.has_value());
        expect(contract_count.has_value());
        if (direct_count && contract_count) {
            expect(*direct_count == *contract_count);
            expect(*contract_count == 2U);
        }
        for (std::uint32_t index{0}; index < 2; ++index) {
            const auto direct_player{direct_port->player_at(index)};
            const auto contract_player{contract_port->player_at(index)};
            expect(direct_player.has_value());
            expect(contract_player.has_value());
            if (!direct_player || !contract_player) {
                continue;
            }
            expect(contract_player->connection == direct_player->connection);
            expect(contract_player->entity_id == direct_player->entity_id);
            expect(contract_player->name == direct_player->name);
            expect(contract_player->world == direct_player->world);
            expect(contract_player->x == direct_player->x);
            expect(contract_player->y == direct_player->y);
            expect(contract_player->z == direct_player->z);
            expect(contract_player->yaw == direct_player->yaw);
            expect(contract_player->pitch == direct_player->pitch);
            expect(contract_player->on_ground == direct_player->on_ground);
            expect(contract_player->game_mode == direct_player->game_mode);
            expect(contract_player->health == direct_player->health);
            expect(contract_player->view_distance ==
                   direct_player->view_distance);
        }
        expect(provider.sim_player_reads == 2);

        // A packet names a connection, so the single-record lookup and the
        // writes are addressed the same way.
        const auto by_connection{contract_port->player(5)};
        expect(by_connection.has_value());
        if (by_connection) {
            expect(by_connection->name == "Alice");
            expect(by_connection->connection == 5U);
        }
        expect(provider.sim_player_lookups == 1);

        expect(
            contract_port->set_player_transform(5, 4.0, 65.0, 6.0, 90.0F, -5.0F)
                .has_value());
        expect(provider.sim_player_transforms == 1);
        expect(
            contract_port->set_player_position(5, 0.5, 70.0, 0.5).has_value());
        expect(provider.sim_player_positions == 1);
        expect(contract_port->set_player_view_distance(5, 6).has_value());
        expect(provider.sim_player_view_distances == 1);
        const auto moved{contract_port->move_player(5, 1.0, 0.0, 0.0)};
        expect(moved.has_value());
        if (moved) {
            expect(*moved);
        }
        expect(provider.sim_player_moves == 1);
        expect(contract_port->jump(5).has_value());
        expect(provider.sim_player_jumps == 1);

        const auto after{contract_port->player(5)};
        expect(after.has_value());
        if (after) {
            expect(after->x == 1.5) << after->x;
            expect(after->view_distance == 6);
        }

        const auto removed{contract_port->remove_player(5)};
        expect(removed.has_value());
        if (removed) {
            expect(*removed);
        }
        expect(provider.sim_player_removals == 1);
        expect(!contract_port->player(5).has_value());
        contract_port->close();
    };

    "world port/a scripted session ticks to the same hashes through the "
    "contract port"_test = [] {
        test_support::scratch_directory directory{};
        const auto direct_path{directory.path() / "direct"};
        const auto contract_path{directory.path() / "contract"};
        auto direct_world{open_flat_world(direct_path, 777)};
        expect(direct_world.has_value());
        if (!direct_world) {
            return;
        }
        auto direct_port{server::make_borrowed_world_port(*direct_world)};
        expect(direct_port != nullptr);
        if (!direct_port) {
            return;
        }
        auto contract_world{open_flat_world(contract_path, 777)};
        expect(contract_world.has_value());
        if (!contract_world) {
            return;
        }
        recording_provider provider{.world = &*contract_world};
        auto contract_port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(contract_port != nullptr);
        if (!contract_port) {
            return;
        }
        expect(contract_port->open(contract_path.string()).has_value());

        // Join, move, aim and leave: the calls a session makes, in the order a
        // client would drive them. The synthetic console player is the one the
        // runtime registers before the listener accepts joins.
        const auto script = [](server::world_port &port) {
            std::vector<data::digest32> hashes{};
            hashes.reserve(6);
            expect(port.add_player(sim::player_table::registration{
                                       .connection = sim::synthetic_connection,
                                       .name = "@console",
                                       .world = "overworld",
                                       .x = 0.5,
                                       .y = 64.0,
                                       .z = 0.5,
                                       .game_mode = 1,
                                       .inventory_slots = 0,
                                   })
                       .has_value());
            expect(port.add_player(sim::player_table::registration{
                                       .connection = 7,
                                       .client_driven = true,
                                       .name = "Alice",
                                       .world = "overworld",
                                       .x = 2.5,
                                       .y = 64.0,
                                       .z = 2.5,
                                       .game_mode = 0,
                                       .inventory_slots = 36,
                                   })
                       .has_value());
            const auto alice{port.player(7)};
            expect(alice.has_value());
            if (alice) {
                expect(alice->client_driven);
            }
            port.tick();
            hashes.push_back(port.state_hash());
            // Walk and turn in one movement packet.
            expect(port.set_player_transform(7, 4.5, 64.0, 3.5, 45.0F, 10.0F)
                       .has_value());
            port.tick();
            hashes.push_back(port.state_hash());
            // The console teleport, a blocked-aware relative move and a jump.
            expect(port.set_player_position(sim::synthetic_connection, 1.5,
                                            70.0, 1.5)
                       .has_value());
            static_cast<void>(port.move_player(7, 0.5, 0.0, -0.5));
            expect(port.jump(7).has_value());
            port.tick();
            hashes.push_back(port.state_hash());
            const auto removed{port.remove_player(7)};
            expect(removed.has_value());
            if (removed) {
                expect(*removed);
            }
            port.tick();
            hashes.push_back(port.state_hash());
            return hashes;
        };
        const auto direct_hashes{script(*direct_port)};
        const auto contract_hashes{script(*contract_port)};
        expect(direct_hashes.size() == 4U);
        expect(direct_hashes.size() == contract_hashes.size());
        expect(provider.sim_ticks == 4);
        for (std::size_t index{0}; index < direct_hashes.size(); ++index) {
            expect(data::to_hex(direct_hashes[index]) ==
                   data::to_hex(contract_hashes[index]));
        }
        contract_port->close();
    };

    "world port/a session over the contract store reads the per-tick "
    "projection"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path, 5)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(world_path.string()).has_value());
        auto store{server::make_world_port_player_store(*port)};
        expect(store != nullptr);
        if (!store) {
            port->close();
            return;
        }
        refrain::session::play_session players{*store};

        const auto added{players.add_player(5, refrain::net::uuid{}, "Alice",
                                            "overworld", 1.5, 64.0, 2.5, 1)};
        expect(added.has_value());
        if (!added) {
            port->close();
            return;
        }
        expect(provider.sim_player_adds == 1);
        // The store read the record back from the provider, so the session
        // sees the authoritative defaults rather than the request.
        const auto *alice{players.player_of(5)};
        expect(alice != nullptr);
        if (alice != nullptr) {
            expect(alice->name == "Alice");
            expect(alice->x == 1.5);
            expect(alice->health == 20.0F);
        }

        // A provider-side change appears after the per-tick refresh, not
        // before: the session reads the cached projection.
        auto *record{opened->players().find_by_connection(5)};
        expect(record != nullptr);
        if (record != nullptr) {
            expect(record->client_driven);
            record->x = 9.5;
        }
        expect(players.player_of(5) != nullptr);
        if (players.player_of(5) != nullptr) {
            expect(players.player_of(5)->x == 1.5);
        }
        expect(players.refresh().has_value());
        const auto *refreshed{players.player_of(5)};
        expect(refreshed != nullptr);
        if (refreshed != nullptr) {
            expect(refreshed->x == 9.5) << refreshed->x;
        }

        // A movement packet writes through to the provider.
        expect(players.update_position(5, 3.0, 65.0, 4.0, 180.0F, 0.0F));
        expect(provider.sim_player_transforms == 1);
        expect(opened->players().find_by_connection(5)->x == 3.0);
        expect(players.update_position(99, 0.0, 0.0, 0.0, 0.0F, 0.0F) == false);

        // Inventory and health are connection-addressed provider calls; the
        // store refreshes its value copy from the provider at the tick
        // boundary rather than writing the cached copy only.
        expect(players.inventory_of(5) != nullptr);
        expect(players.set_health(5, 10.0F));
        expect(provider.sim_state_writes >= 1);
        expect(port->add_item(5, "minecraft:stone", 2).has_value());
        expect(provider.sim_items_added == 1);
        expect(players.refresh().has_value());
        const auto *inventory{players.inventory_of(5)};
        expect(inventory != nullptr);
        bool has_stone{false};
        if (inventory != nullptr) {
            for (const auto &stack : *inventory) {
                if (stack.item == "minecraft:stone" && stack.count == 2U) {
                    has_stone = true;
                }
            }
        }
        expect(has_stone);
        expect(players.remove_player(5));
        expect(provider.sim_player_removals == 1);
        port->close();
    };

    "world port/contract reports unsupported when the provider has no player "
    "calls"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        auto without_players{recording_sim_vtable};
        without_players.player_count = nullptr;
        without_players.player_at = nullptr;
        without_players.player_by_connection = nullptr;
        without_players.add_player = nullptr;
        without_players.remove_player = nullptr;
        without_players.set_player_transform = nullptr;
        without_players.set_player_position = nullptr;
        without_players.set_player_view_distance = nullptr;
        without_players.move_player = nullptr;
        without_players.jump = nullptr;
        handles.sim = &without_players;
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(world_path.string()).has_value());

        // Every call names the operation and fails; none of them reports an
        // empty table or a silent success.
        const auto count{port->player_count()};
        expect(!count.has_value());
        if (!count) {
            expect(count.error().code == refrain::error_code::unsupported);
            expect(count.error().message.find("player_count") !=
                   std::string::npos);
        }
        const auto projected{port->player_at(0)};
        expect(!projected.has_value());
        if (!projected) {
            expect(projected.error().code == refrain::error_code::unsupported);
            expect(projected.error().message.find("player_at") !=
                   std::string::npos);
        }
        const auto added{port->add_player(sim::player_table::registration{
            .connection = 1, .name = "Alice", .world = "overworld"})};
        expect(!added.has_value());
        if (!added) {
            expect(added.error().code == refrain::error_code::unsupported);
            expect(added.error().message.find("add_player") !=
                   std::string::npos);
        }
        const auto removed{port->remove_player(1)};
        expect(!removed.has_value());
        if (!removed) {
            expect(removed.error().message.find("remove_player") !=
                   std::string::npos);
        }
        const auto jumped{port->jump(1)};
        expect(!jumped.has_value());
        if (!jumped) {
            expect(jumped.error().message.find("jump") != std::string::npos);
        }
        port->close();
    };

    "world port/run_server stops on a provider that implements no player "
    "projection"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        // Registration works, so the runtime gets past the console player and
        // stops at the projection read that the session needs to start.
        auto without_projection{recording_sim_vtable};
        without_projection.player_count = nullptr;
        without_projection.player_at = nullptr;
        without_projection.player_by_connection = nullptr;
        handles.sim = &without_projection;
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        const auto log_path{directory.path() / "player-projection.log"};
        refrain::log::shutdown();
        refrain::log::config cfg{};
        cfg.console_level = refrain::log::level::off;
        cfg.file_path = log_path.string();
        cfg.file_level = refrain::log::level::info;
        expect(static_cast<bool>(refrain::log::init(cfg)));

        server::server_run_options options{};
        options.world_path = world_path.string();
        options.ticks = 1;
        expect(server::run_server(options, handles, *port) == 1);
        refrain::log::shutdown();
        const auto text{read_text(log_path)};
        expect(provider.sim_player_adds == 1);
        expect(provider.sim_ticks == 0);
        expect(text.find("player_count") != std::string::npos) << text;
        expect(text.find("unsupported") != std::string::npos) << text;
    };

    "world port/contract refuses a sim provider table from an older "
    "layout"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        // Before the player calls the sim table ended after `remove_entity`, so
        // a provider built against it declares a shorter table.
        auto previous{recording_sim_vtable};
        previous.struct_size = static_cast<std::uint32_t>(
            REFRAIN_SERVICES_SIM_VTABLE_SIZE - 10 * sizeof(void *));
        handles.sim = &previous;
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        const auto result{port->open(world_path.string())};
        expect(!result.has_value());
        if (!result) {
            expect(result.error().code ==
                   refrain::error_code::version_mismatch);
            expect(result.error().message.find("refrain:sim") !=
                   std::string::npos);
        }
        expect(provider.storage_opens == 0);
    };

    boost::ut::tag("slow") /
        "world port/run_server boots the first-party providers through the "
        "contract port"_test = [] {
        auto spec{refrain::mod::load_gamepack_spec(
            std::string{REFRAIN_SOURCE_DIR} + "/gamepack/gamepack.toml",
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
        refrain::mod::host host{};
        const std::span<const std::byte> image{refrain::builtin::image_data(),
                                               refrain::builtin::image_size()};
        expect(static_cast<bool>(host.load(*plan, image)));
        const auto handles{real_contract_handles(host)};
        expect(handles.has_value());
        if (!handles) {
            return;
        }
        // The active providers declare in-process objects, so the selection
        // rule would pick the direct port for them under any ids — an
        // identifier changes nothing here. The test builds the contract port
        // explicitly to exercise the fully ABI-backed boot path.
        expect(server::supports_direct_world_port(*handles));
        expect(server::select_world_port(*handles) ==
               server::world_port_choice::direct);

        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        expect(static_cast<bool>(
            world::create_world(world_path.string(), 42, "world")));
        {
            auto store{world::world_store::open(world_path.string())};
            expect(store.has_value());
            if (!store) {
                return;
            }
            auto chunk{flat_chunk()};
            expect(static_cast<bool>(store->write_chunk({0, 0}, chunk)));
            expect(static_cast<bool>(store->commit()));
        }
        auto port{server::make_contract_world_port(*handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        const auto command_file{directory.path() / "commands.txt"};
        {
            std::ofstream stream{command_file,
                                 std::ios::binary | std::ios::trunc};
            stream << "gamemode survival\n"
                      "food 12\n"
                      "xp 16\n"
                      "time set 1000\n"
                      "weather thunder 6000\n"
                      "spawn minecraft:pig 1 64 1\n"
                      "entities\n";
        }
        const auto log_path{directory.path() / "contract-gameplay.log"};
        refrain::log::shutdown();
        refrain::log::config cfg{};
        cfg.console_level = refrain::log::level::off;
        cfg.file_path = log_path.string();
        cfg.file_level = refrain::log::level::info;
        expect(static_cast<bool>(refrain::log::init(cfg)));
        // The runtime opens the port itself, so the test does not pre-open it.
        server::server_run_options options{};
        options.world_path = world_path.string();
        options.command_file = command_file.string();
        options.ticks = 3;
        expect(server::run_server(options, *handles, *port) == 0);
        refrain::log::shutdown();
        const auto log_text{read_text(log_path)};
        expect(log_text.find("survival mining is unavailable") ==
               std::string::npos)
            << log_text;
        expect(
            log_text.find("world time and weather updates are unavailable") ==
            std::string::npos)
            << log_text;
        expect(log_text.find("survival state updates are unavailable") ==
               std::string::npos)
            << log_text;
        expect(
            log_text.find("teleport confirmation validation is unavailable") ==
            std::string::npos)
            << log_text;
        expect(log_text.find("attack validation is unavailable") ==
               std::string::npos)
            << log_text;
        expect(port->ticks() == 3);
        // The console player was registered through the provider's own table
        // and the projection the runtime reads is the provider's answer.
        const auto count{port->player_count()};
        expect(count.has_value());
        if (count) {
            expect(*count == 1U);
        }
        const auto console{port->player_at(0)};
        expect(console.has_value());
        if (console) {
            expect(console->name == "@console");
            expect(console->connection == sim::synthetic_connection);
            expect(console->game_mode == sim::game_mode_survival);
            expect(console->food_level == 12);
            expect(console->experience_level == 2);
            expect(console->total_experience == 16);
        }
        const auto clock{port->read_clock()};
        expect(clock.has_value());
        if (clock) {
            expect(clock->clock.total_ticks >= 1000);
            expect(clock->clock.total_ticks <= 1010);
            expect(clock->weather.raining);
            expect(clock->weather.thundering);
        }
        const auto entity_count{port->entity_count()};
        expect(entity_count.has_value());
        if (entity_count) {
            expect(*entity_count == 1U);
        }
        const auto entity{port->entity_at(0)};
        expect(entity.has_value());
        if (entity) {
            expect(entity->type == "minecraft:pig");
            expect(entity->x == 1.0);
            expect(entity->z == 1.0);
        }
        // The first-party world and sim providers share one live world: a
        // block edit made through the sim provider is visible through the
        // world provider immediately.
        const sim::block_pos stone_pos{0, 2, 0};
        expect(port->block_at(stone_pos) != sim::air_block);
        expect(port->set_block(stone_pos, sim::air_block).has_value());
        expect(port->block_at(stone_pos) == sim::air_block);
        const auto rebuilt{port->rebuild_palette(1)};
        expect(rebuilt.has_value());
        if (rebuilt) {
            expect(rebuilt->chunks >= 1U);
        }
        expect(port->block_at(stone_pos) == sim::air_block);
        port->close();
        expect(!port->store_valid());
    };

    "world port/contract bridge mutates time and weather through the "
    "provider"_test = [] {
        auto spec{refrain::mod::load_gamepack_spec(
            std::string{REFRAIN_SOURCE_DIR} + "/gamepack/gamepack.toml",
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
        refrain::mod::host host{};
        const std::span<const std::byte> image{refrain::builtin::image_data(),
                                               refrain::builtin::image_size()};
        expect(static_cast<bool>(host.load(*plan, image)));
        const auto handles{real_contract_handles(host)};
        expect(handles.has_value());
        if (!handles) {
            return;
        }
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        expect(static_cast<bool>(
            world::create_world(world_path.string(), 42, "world")));
        {
            auto store{world::world_store::open(world_path.string())};
            expect(store.has_value());
            if (!store) {
                return;
            }
            auto chunk{flat_chunk()};
            expect(static_cast<bool>(store->write_chunk({0, 0}, chunk)));
            expect(static_cast<bool>(store->commit()));
        }
        auto port{server::make_contract_world_port(*handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(world_path.string()).has_value());
        auto environment{std::make_shared<server::command_environment>()};
        environment->world = port.get();
        environment->permission = command::level::owner;
        static_cast<void>(server::make_command_bridge(environment));
        std::vector<std::string> replies{};
        command::player_source source{
            "@console", 0, command::level::owner,
            [&replies](const command::message &message) {
                // Record what a player would read: the English rendering with
                // the arguments substituted, not the raw template.
                replies.emplace_back(
                    refrain::net::render_english(server::net_message(message))
                        .value_or(message.fallback));
            },
            [] -> std::vector<std::string> { return {}; }};
        const auto run = [&](std::string_view line) {
            replies.clear();
            return environment->dispatcher.execute(line, source);
        };

        expect(run("time set 1200").has_value());
        auto clock{port->read_clock()};
        expect(clock.has_value());
        if (clock) {
            expect(clock->clock.total_ticks == 1200);
        }
        expect(run("time add 300").has_value());
        clock = port->read_clock();
        expect(clock.has_value());
        if (clock) {
            expect(clock->clock.total_ticks == 1500);
        }
        expect(run("time pause").has_value());
        clock = port->read_clock();
        expect(clock.has_value());
        if (clock) {
            expect(clock->clock.paused);
        }
        expect(run("time resume").has_value());
        clock = port->read_clock();
        expect(clock.has_value());
        if (clock) {
            expect(!clock->clock.paused);
        }
        expect(run("time query").has_value());
        expect(!replies.empty());
        if (!replies.empty()) {
            expect(replies.front().find("1500 ticks") != std::string::npos)
                << replies.front();
        }

        expect(run("weather thunder 500").has_value());
        clock = port->read_clock();
        expect(clock.has_value());
        if (clock) {
            expect(clock->weather.raining);
            expect(clock->weather.thundering);
            expect(clock->weather.rain_time == 500);
            expect(clock->weather.thunder_time == 500);
        }
        expect(run("weather clear 300").has_value());
        clock = port->read_clock();
        expect(clock.has_value());
        if (clock) {
            expect(!clock->weather.raining);
            expect(!clock->weather.thundering);
            expect(clock->weather.clear_weather_time == 300);
        }
        port->close();
    };

    "world port/contract forwards residency tickets and chunk payloads"_test =
        [] {
            test_support::scratch_directory directory{};
            const auto world_path{directory.path() / "world"};
            auto opened{open_flat_world(world_path, 31)};
            expect(opened.has_value());
            if (!opened) {
                return;
            }
            recording_provider provider{.world = &*opened};
            auto port{
                server::make_world_port(recording_contract_handles(provider))};
            expect(port != nullptr);
            if (!port) {
                return;
            }
            expect(port->open(world_path.string()).has_value());

            expect(port->loaded_chunks() == 1U);
            expect(port->column_loaded({0, 0}));
            expect(provider.world_loaded_checks == 1);
            expect(!port->column_loaded({4, 4}));
            expect(provider.world_loaded_checks == 2);

            const auto stored{port->chunk_stored({0, 0})};
            expect(stored.has_value());
            if (stored) {
                expect(*stored);
            }
            const auto missing_stored{port->chunk_stored({4, 4})};
            expect(missing_stored.has_value());
            if (missing_stored) {
                expect(!*missing_stored);
            }
            expect(provider.world_stored_checks == 2);

            // Addressed tickets reach the provider world and answer through
            // the connection-free ticket count.
            expect(port->ticket_count({0, 0}) == 0U);
            expect(
                port->add_ticket({0, 0}, sim::ticket_kind::player).has_value());
            expect(provider.world_tickets_added == 1);
            expect(port->ticket_count({0, 0}) == 1U);
            expect(opened->ticket_count({0, 0}) == 1U);
            expect(port->remove_ticket({0, 0}).has_value());
            expect(provider.world_tickets_removed == 1);
            expect(port->ticket_count({0, 0}) == 0U);
            const auto released{port->remove_ticket({0, 0})};
            expect(!released.has_value());
            if (!released) {
                expect(released.error() ==
                       refrain::services::world::world_error::chunk_not_loaded);
                expect(refrain::error_segment(released.error().code) ==
                       refrain::services::world::world_error_domain.segment);
                expect(released.error().message.find("remove_ticket") !=
                       std::string::npos);
            }

            // A held ticket can pin a resident column or one the store does
            // not hold yet; while pinned it leaves the unticketed list.
            expect(
                port->hold_ticket({0, 0}, sim::ticket_kind::spawn).has_value());
            expect(provider.world_tickets_added == 2);
            expect(port->ticket_count({0, 0}) == 1U);
            expect(
                port->hold_ticket({3, 3}, sim::ticket_kind::spawn).has_value());
            expect(provider.world_tickets_added == 3);
            expect(port->ticket_count({3, 3}) == 1U);
            expect(!port->column_loaded({3, 3}));
            expect(port->resident_chunks().size() == 1U);
            expect(provider.world_resident_counts == 1);
            expect(port->unticketed_chunks().empty());
            expect(provider.world_unticketed_counts == 1);
            expect(port->controls_residency());
            expect(port->remove_ticket({3, 3}).has_value());
            expect(port->ticket_count({3, 3}) == 0U);
            expect(port->remove_ticket({0, 0}).has_value());
            expect(port->ticket_count({0, 0}) == 0U);

            const auto unticketed{port->unticketed_chunks()};
            expect(unticketed.size() == 1U);
            if (!unticketed.empty()) {
                expect(unticketed[0].pos == sim::chunk_pos{0, 0});
                expect(unticketed[0].dirty);
            }

            // Unloading drops the resident column while keeping its record in
            // the store; inserting a generated column adopts it back.
            const auto unloaded{port->unload_chunks(
                std::array<sim::chunk_pos, 1>{{sim::chunk_pos{0, 0}}}, true)};
            expect(unloaded.has_value());
            expect(provider.world_unloads == 1);
            expect(port->loaded_chunks() == 0U);
            expect(!port->column_loaded({0, 0}));
            expect(port->resident_chunks().empty());
            const auto still_stored{port->chunk_stored({0, 0})};
            expect(still_stored.has_value());
            if (still_stored) {
                expect(*still_stored);
            }

            auto adopted{port->chunk_insert({0, 0}, flat_chunk())};
            expect(adopted.has_value());
            expect(provider.world_inserts == 1);
            if (adopted) {
                expect(*adopted != nullptr);
                expect((*adopted)->sections.size() == 1U);
            }
            expect(port->loaded_chunks() == 1U);
            expect(port->column_loaded({0, 0}));
            expect(port->block_at({0, 2, 0}) != sim::air_block);
            expect(port->block_key(port->block_at({0, 2, 0})) ==
                   "minecraft:stone");
            const auto adopted_residency{port->unticketed_chunks()};
            expect(adopted_residency.size() == 1U);
            if (!adopted_residency.empty()) {
                expect(adopted_residency[0].pos == sim::chunk_pos{0, 0});
                expect(adopted_residency[0].dirty);
            }
            const auto duplicate{port->chunk_insert({0, 0}, flat_chunk())};
            expect(!duplicate.has_value());
            if (!duplicate) {
                expect(duplicate.error() ==
                       refrain::services::world::world_error::already_exists);
                expect(refrain::error_segment(duplicate.error().code) ==
                       refrain::services::world::world_error_domain.segment);
                expect(duplicate.error().message.find("chunk_insert") !=
                       std::string::npos);
            }
            expect(provider.world_inserts == 2);

            const auto loaded{port->chunk_load({0, 0})};
            expect(loaded.has_value());
            if (loaded) {
                expect(*loaded != nullptr);
            }
            expect(provider.world_payloads >= 1);

            const auto before_count{port->block_state_count()};
            expect(provider.world_state_counts == 1);
            expect(before_count > 0U);
            const auto interns_before{provider.world_interns};
            const auto keys_before{provider.world_block_keys};
            const auto interned{port->intern_block("test:unique_block")};
            expect(interned.has_value());
            if (interned) {
                expect(*interned >= before_count);
                expect(port->block_key(*interned) == "test:unique_block");
            }
            expect(provider.world_interns == interns_before + 1);
            expect(provider.world_block_keys == keys_before + 1);
            expect(port->block_state_count() == before_count + 1U);
            expect(provider.world_state_counts == 2);

            port->close();
            expect(provider.world_closes == 1);
        };

    boost::ut::tag("slow") /
        "world port/contract forwards gameplay maintenance and spawn "
        "persistence"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path, 77)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(world_path.string()).has_value());

        // Gameplay settings round-trip through the provider's store.
        const auto initial{port->read_gameplay()};
        expect(initial.has_value());
        expect(provider.world_gameplay_reads == 1);
        const world::gameplay_settings changed{
            .game_mode = 1,
            .hardcore = true,
            .difficulty = 3,
            .difficulty_locked = true,
        };
        expect(port->write_gameplay(changed).has_value());
        expect(provider.world_gameplay_writes == 1);
        const auto read_back{port->read_gameplay()};
        expect(read_back.has_value());
        if (read_back) {
            expect(read_back->game_mode == changed.game_mode);
            expect(read_back->hardcore == changed.hardcore);
            expect(read_back->difficulty == changed.difficulty);
            expect(read_back->difficulty_locked == changed.difficulty_locked);
        }
        expect(provider.world_gameplay_reads == 2);

        // The pending spawn-resolution marker and spawn position persist
        // through the store and are observable through the level record.
        const auto initial_pending{port->spawn_resolution_pending()};
        expect(initial_pending.has_value());
        if (initial_pending) {
            expect(!*initial_pending);
        }
        expect(port->set_spawn_resolution_pending(true).has_value());
        expect(provider.world_spawn_pending_writes == 1);
        const auto pending{port->spawn_resolution_pending()};
        expect(pending.has_value());
        if (pending) {
            expect(*pending);
        }
        expect(port->write_resolved_spawn(2, 70, 3).has_value());
        expect(provider.world_spawn_writes == 1);
        const auto resolved_pending{port->spawn_resolution_pending()};
        expect(resolved_pending.has_value());
        if (resolved_pending) {
            expect(!*resolved_pending);
        }
        auto level{port->level()};
        expect(level.has_value());
        if (level) {
            expect(level->level.spawn_x == 2);
            expect(level->level.spawn_y == 70);
            expect(level->level.spawn_z == 3);
        }
        expect(port->write_spawn(4, 72, 5).has_value());
        expect(provider.world_spawn_writes == 2);
        level = port->level();
        expect(level.has_value());
        if (level) {
            expect(level->level.spawn_x == 4);
            expect(level->level.spawn_y == 72);
            expect(level->level.spawn_z == 5);
        }

        // Stored-column queries and the surface search match the direct
        // world and report a missing column as absent rather than unsafe.
        const sim::block_pos free_pos{0, 16, 0};
        const sim::block_pos buried_pos{0, 2, 0};
        const sim::block_pos missing_pos{64, 70, 64};
        const auto direct_free{opened->stored_spawn_free(free_pos)};
        const auto port_free{port->stored_spawn_free(free_pos)};
        expect(direct_free.has_value() && port_free.has_value());
        if (direct_free && port_free) {
            expect(*direct_free == *port_free);
        }
        const auto directed_buried{opened->stored_spawn_free(buried_pos)};
        const auto port_buried{port->stored_spawn_free(buried_pos)};
        expect(directed_buried.has_value() && port_buried.has_value());
        if (directed_buried && port_buried) {
            expect(*directed_buried == *port_buried);
        }
        const auto directed_missing{opened->stored_spawn_free(missing_pos)};
        const auto port_missing{port->stored_spawn_free(missing_pos)};
        expect(directed_missing.has_value() && port_missing.has_value());
        if (directed_missing && port_missing) {
            expect(!directed_missing->has_value());
            expect(!port_missing->has_value());
        }
        expect(provider.world_spawn_checks == 3);

        const auto direct_surface{
            opened->locate_surface_spawn(sim::chunk_pos{0, 0}, 0)};
        const auto port_surface{
            port->locate_surface_spawn(sim::chunk_pos{0, 0}, 0)};
        expect(direct_surface.has_value() && port_surface.has_value());
        if (direct_surface && port_surface) {
            expect(direct_surface->has_value() == port_surface->has_value());
            if (direct_surface->has_value() && port_surface->has_value()) {
                expect((**direct_surface).x == (**port_surface).x);
                expect((**direct_surface).y == (**port_surface).y);
                expect((**direct_surface).z == (**port_surface).z);
            }
        }
        const auto missing_surface{
            port->locate_surface_spawn(sim::chunk_pos{5, 5}, 0)};
        expect(missing_surface.has_value());
        if (missing_surface) {
            expect(!missing_surface->has_value());
        }
        expect(provider.world_spawn_locations == 2);

        // Maintenance operations reach the provider and round-trip the
        // report values.
        const auto compacted{port->compact_stores()};
        expect(compacted.has_value());
        expect(provider.world_compacts == 1);
        const auto regions{port->compact_regions(4096, 30)};
        expect(regions.has_value());
        expect(provider.world_region_compacts == 1);
        expect(provider.world_region_min_bytes == 4096);
        expect(provider.world_region_min_percent == 30U);
        const auto palette{port->rebuild_palette(2)};
        expect(palette.has_value());
        expect(provider.world_palette_rebuilds == 1);
        expect(provider.world_palette_threads == 2U);

        // Reseeding reaches both providers; the item table and block
        // registry operations reach the world provider.
        port->seed(98765);
        expect(provider.world_seeds == 1);
        expect(provider.sim_seeds == 1);

        sim::item_table items{};
        items.insert("test:widget", sim::item_definition{.max_stack_size = 16,
                                                         .max_damage = 12});
        port->set_item_table(std::move(items));
        expect(provider.world_item_tables == 1);
        expect(provider.sim_item_tables == 1);
        expect(opened->items().find("test:widget") != nullptr);
        expect(port->items() != nullptr);
        if (port->items() != nullptr) {
            expect(port->items()->find("test:widget") != nullptr);
        }
        sim::block_light_table light{};
        light.insert("minecraft:air",
                     sim::block_light_property{.emission = 0, .dampening = 0});
        light.insert("minecraft:stone",
                     sim::block_light_property{.emission = 0, .dampening = 15});
        expect(port->set_block_light_table(std::move(light)).has_value());
        expect(provider.sim_light_tables == 1);
        expect(provider.world_light_tables == 1);
        expect(opened->block_light().find("minecraft:stone") != nullptr);
        port->close();
    };

    "world port/contract forwards player state inventory and damage"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path, 55)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(world_path.string()).has_value());

        sim::item_table items{};
        items.insert("test:tool", sim::item_definition{.max_stack_size = 1,
                                                       .max_damage = 10});
        port->set_item_table(std::move(items));
        expect(provider.world_item_tables == 1);

        auto added{port->add_player(sim::player_table::registration{
            .connection = 5,
            .name = "Alice",
            .world = "overworld",
            .x = 1.5,
            .y = 64.0,
            .z = 2.5,
            .game_mode = 1,
            .inventory_slots = 4,
        })};
        expect(added.has_value());
        expect(provider.sim_player_adds == 1);
        auto *record{opened->players().find_by_connection(5)};
        expect(record != nullptr);
        if (!record) {
            port->close();
            return;
        }

        expect(port->set_player_on_ground(5, true).has_value());
        expect(record->on_ground);
        expect(port->set_player_health(5, 13.5F).has_value());
        expect(record->health == 13.5F);
        expect(port->set_player_game_mode(5, 2).has_value());
        expect(record->game_mode == 2U);
        expect(port->set_player_input(5, 5).has_value());
        expect(static_cast<std::uint8_t>(record->input) == 5U);
        expect(port->set_player_flying(5, true).has_value());
        expect(record->flying);
        expect(port->set_player_selected_slot(5, 2).has_value());
        expect(record->selected_slot == 2U);
        expect(provider.sim_state_writes == 6);

        const auto damaged{port->damage_player(5, 0, 3.0F, 0)};
        expect(damaged.has_value());
        if (damaged) {
            expect(*damaged);
        }
        expect(record->health == 10.5F);
        expect(provider.sim_state_writes == 7);
        const auto killed{port->damage_player(5, 0, 100.0F, 0)};
        expect(killed.has_value());
        if (killed) {
            expect(*killed);
        }
        expect(record->dead);
        expect(provider.sim_state_writes == 8);
        const auto dead_hit{port->damage_player(5, 0, 1.0F, 0)};
        expect(dead_hit.has_value());
        if (dead_hit) {
            expect(!*dead_hit);
        }
        expect(
            port->respawn_player(5, 3.5, 66.0, 4.5, 90.0F, 5.0F).has_value());
        expect(!record->dead);
        expect(record->health == 20.0F);
        expect(record->x == 3.5);
        expect(record->y == 66.0);
        expect(record->z == 4.5);
        expect(record->yaw == 90.0F);
        expect(record->pitch == 5.0F);
        expect(provider.sim_state_writes == 10);

        // Spawn point, difficulty and hardcore land on the simulation.
        expect(port->set_spawn_point(sim::world::spawn_point{.x = 10.5,
                                                             .y = 70.0,
                                                             .z = 11.5,
                                                             .yaw = 45.0F,
                                                             .pitch = -10.0F})
                   .has_value());
        expect(opened->spawn_point_value().x == 10.5);
        expect(opened->spawn_point_value().y == 70.0);
        expect(opened->spawn_point_value().z == 11.5);
        expect(opened->spawn_point_value().yaw == 45.0F);
        expect(opened->spawn_point_value().pitch == -10.0F);
        expect(port->set_difficulty(3).has_value());
        expect(opened->difficulty() == 3U);
        expect(port->set_hardcore(true).has_value());
        expect(opened->hardcore());
        expect(provider.sim_state_writes == 13);

        // Plain item operations and full-slot reads cross the contract.
        expect(port->add_item(5, "test:tool", 1).has_value());
        expect(provider.sim_items_added == 1);
        expect(record->inventory[0].item == "test:tool");
        expect(record->inventory[0].count == 1U);
        const auto removed{port->remove_item(5, "test:tool", 1)};
        expect(removed.has_value());
        if (removed) {
            expect(*removed);
        }
        expect(provider.sim_items_removed == 1);
        const auto missing_item{port->remove_item(5, "test:tool", 1)};
        expect(missing_item.has_value());
        if (missing_item) {
            expect(!*missing_item);
        }
        expect(provider.sim_items_removed == 2);

        // A full stack with a custom name, damage and enchantment round-trips
        // through the borrowed projection, then takes damage and breaks.
        sim::item_stack tool{.item = "test:tool", .count = 1};
        sim::set_stack_damage(tool, 5);
        sim::set_stack_custom_name(tool, "Excalibur");
        expect(
            sim::set_stack_enchantments(
                tool, std::vector<sim::item_enchantment>{sim::item_enchantment{
                          .enchantment = "test:sharpness", .level = 5}})
                .has_value());
        expect(port->set_player_inventory_slot(5, 0, tool).has_value());
        expect(provider.sim_inventory_slots_written == 1);
        const auto inventory{port->player_inventory(5)};
        expect(inventory.has_value());
        if (inventory) {
            expect(inventory->size() == 4U);
            if (!inventory->empty()) {
                const auto &stack{(*inventory)[0]};
                expect(stack.item == "test:tool");
                expect(stack.count == 1U);
                expect(sim::stack_damage(stack) == 5U);
                const auto *custom{sim::stack_custom_name(stack)};
                expect(custom != nullptr);
                if (custom != nullptr) {
                    expect(*custom == "Excalibur");
                }
                const auto *enchantments{sim::stack_enchantments(stack)};
                expect(enchantments != nullptr);
                if (enchantments != nullptr) {
                    expect(enchantments->size() == 1U);
                    if (!enchantments->empty()) {
                        expect((*enchantments)[0].enchantment ==
                               "test:sharpness");
                        expect((*enchantments)[0].level == 5U);
                    }
                }
            }
        }
        expect(provider.sim_inventory_slots_read == 4);
        const auto missing_inventory{port->player_inventory(9)};
        expect(!missing_inventory.has_value());
        if (!missing_inventory) {
            expect(missing_inventory.error() ==
                   refrain::services::sim::sim_error::not_found);
            expect(refrain::error_segment(missing_inventory.error().code) ==
                   refrain::services::sim::sim_error_domain.segment);
        }
        const auto out_of_range{port->set_player_inventory_slot(5, 9, tool)};
        expect(!out_of_range.has_value());
        if (!out_of_range) {
            expect(out_of_range.error() ==
                   refrain::services::sim::sim_error::out_of_bounds);
            expect(refrain::error_segment(out_of_range.error().code) ==
                   refrain::services::sim::sim_error_domain.segment);
            expect(out_of_range.error().message.find(
                       "set_player_inventory_at") != std::string::npos);
        }

        const auto scratched{port->damage_item(5, 0, 2)};
        expect(scratched.has_value());
        if (scratched) {
            expect(*scratched == sim::damage_result::damaged);
        }
        expect(sim::stack_damage(record->inventory[0]) == 7U);
        const auto broken{port->damage_item(5, 0, 3)};
        expect(broken.has_value());
        if (broken) {
            expect(*broken == sim::damage_result::broken);
        }
        expect(record->inventory[0].count == 0U);
        expect(provider.sim_items_damaged == 2);
        port->close();
    };

    "world port/contract reports missing world and sim slots by operation"_test =
        [] {
            test_support::scratch_directory directory{};
            const auto world_path{directory.path() / "world"};
            auto opened{open_flat_world(world_path, 9)};
            expect(opened.has_value());
            if (!opened) {
                return;
            }
            recording_provider provider{.world = &*opened};
            auto handles{recording_contract_handles(provider)};
            auto without_world{recording_world_vtable};
            without_world.loaded_chunks = nullptr;
            without_world.column_loaded = nullptr;
            without_world.chunk_stored = nullptr;
            without_world.add_ticket = nullptr;
            without_world.ticket_count = nullptr;
            without_world.hold_ticket = nullptr;
            without_world.remove_ticket = nullptr;
            without_world.unload_chunks = nullptr;
            without_world.resident_count = nullptr;
            without_world.resident_at = nullptr;
            without_world.unticketed_count = nullptr;
            without_world.unticketed_at = nullptr;
            without_world.chunk_payload = nullptr;
            without_world.chunk_insert = nullptr;
            without_world.block_key = nullptr;
            without_world.intern_block = nullptr;
            without_world.block_state_count = nullptr;
            without_world.snapshot_pending = nullptr;
            without_world.mark_clean = nullptr;
            without_world.compact_stores = nullptr;
            without_world.compact_regions = nullptr;
            without_world.rebuild_palette = nullptr;
            without_world.read_gameplay = nullptr;
            without_world.write_gameplay = nullptr;
            without_world.seed = nullptr;
            without_world.set_item_table = nullptr;
            without_world.spawn_resolution_pending = nullptr;
            without_world.set_spawn_resolution_pending = nullptr;
            without_world.stored_spawn_free = nullptr;
            without_world.locate_surface_spawn = nullptr;
            without_world.write_spawn = nullptr;
            without_world.write_resolved_spawn = nullptr;
            without_world.chunk_revision = nullptr;
            without_world.snapshot_capture = nullptr;
            without_world.snapshot_encode = nullptr;
            without_world.snapshot_release = nullptr;
            without_world.store_clock_state = nullptr;
            without_world.set_block_light_table = nullptr;
            without_world.clock_state = nullptr;
            without_world.set_clock_ticks = nullptr;
            without_world.add_clock_ticks = nullptr;
            without_world.set_clock_paused = nullptr;
            without_world.set_weather = nullptr;
            handles.world = &without_world;
            auto without_sim{recording_sim_vtable};
            without_sim.seed = nullptr;
            without_sim.set_spawn_point = nullptr;
            without_sim.set_difficulty = nullptr;
            without_sim.set_hardcore = nullptr;
            without_sim.set_player_on_ground = nullptr;
            without_sim.set_player_health = nullptr;
            without_sim.set_player_game_mode = nullptr;
            without_sim.set_player_input = nullptr;
            without_sim.set_player_flying = nullptr;
            without_sim.set_player_selected_slot = nullptr;
            without_sim.damage_player = nullptr;
            without_sim.respawn_player = nullptr;
            without_sim.player_inventory_count = nullptr;
            without_sim.player_inventory_at = nullptr;
            without_sim.set_player_inventory_at = nullptr;
            without_sim.add_item = nullptr;
            without_sim.remove_item = nullptr;
            without_sim.damage_item = nullptr;
            without_sim.set_item_table = nullptr;
            without_sim.set_block_light_table = nullptr;
            without_sim.submit_player_move = nullptr;
            without_sim.player_by_entity = nullptr;
            without_sim.set_player_food = nullptr;
            without_sim.add_player_experience = nullptr;
            without_sim.entity_count = nullptr;
            without_sim.entity_at = nullptr;
            without_sim.take_block_edits = nullptr;
            without_sim.take_light_changes = nullptr;
            without_sim.set_event_listener = nullptr;
            handles.sim = &without_sim;
            auto port{server::make_world_port(handles)};
            expect(port != nullptr);
            if (!port) {
                return;
            }
            expect(port->open(world_path.string()).has_value());

            expect(port->loaded_chunks() == 0U);
            expect(port->column_loaded({0, 0}));
            const auto stored{port->chunk_stored({0, 0})};
            expect(!stored.has_value());
            if (!stored) {
                expect(stored.error().code == refrain::error_code::unsupported);
                expect(stored.error().message.find("chunk_stored") !=
                       std::string::npos);
            }
            expect(port->ticket_count({0, 0}) == 0U);
            const auto added{
                port->add_ticket({0, 0}, sim::ticket_kind::player)};
            expect(!added.has_value());
            if (!added) {
                expect(added.error().message.find("add_ticket") !=
                       std::string::npos);
            }
            const auto held{port->hold_ticket({0, 0}, sim::ticket_kind::spawn)};
            expect(!held.has_value());
            const auto released{port->remove_ticket({0, 0})};
            expect(!released.has_value());
            const auto unloaded{port->unload_chunks(
                std::array<sim::chunk_pos, 1>{{sim::chunk_pos{0, 0}}}, true)};
            expect(!unloaded.has_value());
            expect(port->resident_chunks().empty());
            expect(port->unticketed_chunks().empty());
            expect(!port->controls_residency());
            expect(port->events() == nullptr);
            expect(port->take_block_edits().empty());
            expect(port->take_light_changes().empty());
            const auto clock_state{port->read_clock()};
            expect(!clock_state.has_value());
            if (!clock_state) {
                expect(clock_state.error().message.find("read_clock") !=
                       std::string::npos);
            }
            const auto set_clock{port->set_clock_ticks(100)};
            expect(!set_clock.has_value());
            if (!set_clock) {
                expect(set_clock.error().message.find("set_clock_ticks") !=
                       std::string::npos);
            }
            expect(!port->add_clock_ticks(20).has_value());
            expect(!port->set_clock_paused(true).has_value());
            expect(!port->set_weather(true, false, 0, 100, 0).has_value());
            const auto entities{port->entity_count()};
            expect(!entities.has_value());
            if (!entities) {
                expect(entities.error().message.find("entity_count") !=
                       std::string::npos);
            }
            const auto entity{port->entity_at(0)};
            expect(!entity.has_value());
            if (!entity) {
                expect(entity.error().message.find("entity_at") !=
                       std::string::npos);
            }

            const auto loaded{port->chunk_load({0, 0})};
            expect(!loaded.has_value());
            if (!loaded) {
                expect(loaded.error().message.find("chunk payload and "
                                                   "block-key registry") !=
                       std::string::npos);
            }
            const auto inserted{port->chunk_insert({0, 0}, flat_chunk())};
            expect(!inserted.has_value());
            if (!inserted) {
                expect(inserted.error().message.find("chunk_insert") !=
                       std::string::npos);
            }
            expect(port->block_key(1).empty());
            const auto interned{port->intern_block("test:block")};
            expect(!interned.has_value());
            if (!interned) {
                expect(interned.error().message.find("intern_block") !=
                       std::string::npos);
            }
            expect(port->block_state_count() == 0U);
            const auto snapshots{port->snapshot_pending()};
            expect(!snapshots.has_value());
            if (!snapshots) {
                expect(snapshots.error().message.find("snapshot_pending") !=
                       std::string::npos);
            }
            port->mark_clean({});

            const auto compacts{port->compact_stores()};
            expect(!compacts.has_value());
            if (!compacts) {
                expect(compacts.error().message.find("compact_stores") !=
                       std::string::npos);
            }
            const auto regions{port->compact_regions(1024, 10)};
            expect(!regions.has_value());
            const auto palette{port->rebuild_palette(1)};
            expect(!palette.has_value());
            const auto gameplay{port->read_gameplay()};
            expect(!gameplay.has_value());
            const auto written{
                port->write_gameplay(world::gameplay_settings{})};
            expect(!written.has_value());
            port->seed(1234);
            expect(provider.world_seeds == 0);
            expect(provider.sim_seeds == 0);
            port->set_item_table(sim::item_table{});
            expect(provider.world_item_tables == 0);
            expect(provider.sim_item_tables == 0);
            expect(port->items() == nullptr);
            const auto light{
                port->set_block_light_table(sim::block_light_table{})};
            expect(!light.has_value());
            if (!light) {
                expect(light.error().message.find("set_block_light_table") !=
                       std::string::npos);
            }

            const auto pending{port->spawn_resolution_pending()};
            expect(!pending.has_value());
            if (!pending) {
                expect(pending.error().message.find(
                           "spawn_resolution_pending") != std::string::npos);
            }
            const auto marked{port->set_spawn_resolution_pending(true)};
            expect(!marked.has_value());
            const auto spawn_free{port->stored_spawn_free({0, 16, 0})};
            expect(!spawn_free.has_value());
            const auto surface{
                port->locate_surface_spawn(sim::chunk_pos{0, 0}, 0)};
            expect(!surface.has_value());
            const auto spawn_written{port->write_spawn(1, 2, 3)};
            expect(!spawn_written.has_value());
            const auto resolved{port->write_resolved_spawn(1, 2, 3)};
            expect(!resolved.has_value());

            expect(
                !port->set_spawn_point(sim::world::spawn_point{}).has_value());
            expect(!port->set_difficulty(1).has_value());
            expect(!port->set_hardcore(false).has_value());
            port->seed(42);
            expect(provider.world_seeds == 0);
            expect(provider.sim_seeds == 0);

            expect(port->add_player(sim::player_table::registration{
                                        .connection = 5,
                                        .name = "Alice",
                                        .world = "overworld",
                                        .inventory_slots = 4})
                       .has_value());
            const auto on_ground{port->set_player_on_ground(5, true)};
            expect(!on_ground.has_value());
            if (!on_ground) {
                expect(on_ground.error().message.find("set_player_on_ground") !=
                       std::string::npos);
            }
            const auto health{port->set_player_health(5, 5.0F)};
            expect(!health.has_value());
            const auto mode{port->set_player_game_mode(5, 1)};
            expect(!mode.has_value());
            const auto input{port->set_player_input(5, 1)};
            expect(!input.has_value());
            const auto flying{port->set_player_flying(5, true)};
            expect(!flying.has_value());
            const auto slot{port->set_player_selected_slot(5, 1)};
            expect(!slot.has_value());
            const auto lookup{port->player_by_entity(1)};
            expect(!lookup.has_value());
            if (!lookup) {
                expect(lookup.error().message.find("player_by_entity") !=
                       std::string::npos);
            }
            const auto food{port->set_player_food(5, 10)};
            expect(!food.has_value());
            if (!food) {
                expect(food.error().message.find("set_player_food") !=
                       std::string::npos);
            }
            const auto experience{port->add_player_experience(5, 5)};
            expect(!experience.has_value());
            if (!experience) {
                expect(experience.error().message.find(
                           "add_player_experience") != std::string::npos);
            }
            const auto damage{port->damage_player(5, 0, 1.0F, 0)};
            expect(!damage.has_value());
            const auto respawn{
                port->respawn_player(5, 0.5, 65.0, 0.5, 0.0F, 0.0F)};
            expect(!respawn.has_value());
            const auto inventory{port->player_inventory(5)};
            expect(!inventory.has_value());
            if (!inventory) {
                expect(inventory.error().message.find("player_inventory") !=
                       std::string::npos);
            }
            const auto inventory_slot{port->player_inventory_at(5, 0)};
            expect(!inventory_slot.has_value());
            if (!inventory_slot) {
                expect(inventory_slot.error().message.find(
                           "player_inventory_at") != std::string::npos);
            }
            const auto set_slot{port->set_player_inventory_slot(
                5, 0, sim::item_stack{.item = "test:tool", .count = 1})};
            expect(!set_slot.has_value());
            const auto added_item{port->add_item(5, "test:tool", 1)};
            expect(!added_item.has_value());
            if (!added_item) {
                expect(added_item.error().message.find("add_item") !=
                       std::string::npos);
            }
            const auto removed_item{port->remove_item(5, "test:tool", 1)};
            expect(!removed_item.has_value());
            const auto damaged_item{port->damage_item(5, 0, 1)};
            expect(!damaged_item.has_value());
            expect(provider.sim_state_writes == 0);
            expect(provider.sim_items_added == 0);
            expect(provider.sim_items_removed == 0);
            expect(provider.sim_items_damaged == 0);
            const auto moved{
                port->submit_player_move(5, 0.5, 64.0, 0.5, 0.0F, 0.0F, true)};
            expect(!moved.has_value());
            if (!moved) {
                expect(moved.error().message.find("submit_player_move") !=
                       std::string::npos);
            }
            expect(provider.sim_move_submits == 0);
            const auto flushed{port->flush()};
            expect(!flushed.has_value());
            if (!flushed) {
                expect(flushed.error().message.find("snapshot_pending") !=
                       std::string::npos);
            }
            port->close();
        };

    "world port/contract encodes chunk packets from the provider registry and "
    "payload"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path, 64)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(world_path.string()).has_value());
        auto direct_port{server::make_borrowed_world_port(*opened)};
        expect(direct_port != nullptr);
        if (!direct_port) {
            port->close();
            return;
        }

        const auto table_bytes{stone_tables_bytes()};
        auto tables{data::vanilla_tables::open(table_bytes, false)};
        expect(tables.has_value());
        if (!tables) {
            port->close();
            return;
        }
        server::chunk_packet_source direct_source{
            .world = direct_port.get(),
            .tables = &*tables,
        };
        server::chunk_packet_source contract_source{
            .world = port.get(),
            .tables = &*tables,
        };
        const auto prepared_direct{
            server::prepare_chunk_encode_tables(direct_source)};
        const auto prepared_contract{
            server::prepare_chunk_encode_tables(contract_source)};
        expect(prepared_direct == opened->registry().size());
        expect(prepared_contract == port->block_state_count());
        expect(prepared_contract == prepared_direct);
        expect(prepared_contract > 0U);

        const auto stone{port->intern_block("minecraft:stone")};
        expect(stone.has_value());
        if (!stone) {
            port->close();
            return;
        }
        const sim::block_change change{
            .pos = {0, 2, 0},
            .old_state = sim::air_block,
            .new_state = *stone,
        };
        const auto direct_update{
            server::encode_block_update(direct_source, change)};
        const auto contract_update{
            server::encode_block_update(contract_source, change)};
        expect(direct_update.has_value() && contract_update.has_value());
        if (direct_update && contract_update) {
            expect(*direct_update == *contract_update);
        }
        const auto direct_packet{
            server::encode_full_chunk(direct_source, {0, 0})};
        const auto contract_packet{
            server::encode_full_chunk(contract_source, {0, 0})};
        expect(direct_packet.has_value() && contract_packet.has_value());
        if (direct_packet && contract_packet) {
            expect(*direct_packet == *contract_packet);
        }

        // A newly interned state grows the dense table through the contract
        // without changing the encoding of already-known states.
        const auto seagrass{port->intern_block("minecraft:seagrass")};
        expect(seagrass.has_value());
        expect(server::prepare_chunk_encode_tables(contract_source) ==
               port->block_state_count());
        const auto after_growth{
            server::encode_block_update(contract_source, change)};
        expect(after_growth.has_value() && contract_update.has_value());
        if (after_growth && contract_update) {
            expect(*after_growth == *contract_update);
        }
        port->close();
    };

    boost::ut::tag("slow") /
        "world port/run_server installs the light and item tables through the "
        "contract"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        const auto tables_path{directory.path() / "tables.rvtb"};
        auto opened{open_flat_world(world_path, 17)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        const auto tables{light_tables_bytes()};
        {
            std::ofstream out{tables_path, std::ios::binary};
            out.write(reinterpret_cast<const char *>(tables.data()),
                      static_cast<std::streamsize>(tables.size()));
            expect(static_cast<bool>(out));
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        server::server_run_options options{};
        options.world_path = world_path.string();
        options.tables_path = tables_path.string();
        options.ticks = 1;
        expect(server::run_server(options, handles, *port) == 0);
        expect(provider.sim_light_tables == 1);
        expect(provider.world_light_tables == 1);
        expect(provider.world_item_tables == 1);
        expect(provider.sim_item_tables == 1);
        const auto *torch{opened->block_light().find("minecraft:torch")};
        expect(torch != nullptr);
        if (torch != nullptr) {
            expect(torch->emission == 14);
            expect(torch->dampening == 0);
        }
        port->close();
    };

    "world port/contract validates movement reports and registers driven "
    "players identically"_test = [] {
        test_support::scratch_directory directory{};
        const auto direct_path{directory.path() / "direct"};
        const auto contract_path{directory.path() / "contract"};
        auto direct_world{open_flat_world(direct_path, 222)};
        auto contract_world{open_flat_world(contract_path, 222)};
        expect(direct_world.has_value() && contract_world.has_value());
        if (!direct_world || !contract_world) {
            return;
        }
        auto direct_port{server::make_borrowed_world_port(*direct_world)};
        recording_provider provider{.world = &*contract_world};
        auto contract_port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(direct_port != nullptr && contract_port != nullptr);
        if (!direct_port || !contract_port) {
            return;
        }
        expect(contract_port->open(contract_path.string()).has_value());
        const auto join = [](server::world_port &port) {
            expect(port.add_player(sim::player_table::registration{
                                       .connection = 7,
                                       .client_driven = true,
                                       .name = "Alice",
                                       .world = "overworld",
                                       .x = 0.5,
                                       .y = 64.0,
                                       .z = 0.5,
                                       .inventory_slots = 36,
                                   })
                       .has_value());
        };
        join(*direct_port);
        join(*contract_port);
        const auto direct_ok{direct_port->submit_player_move(
            7, 1.5, 64.0, 0.5, 45.0F, 10.0F, true)};
        const auto contract_ok{contract_port->submit_player_move(
            7, 1.5, 64.0, 0.5, 45.0F, 10.0F, true)};
        expect(direct_ok.has_value() && contract_ok.has_value());
        if (direct_ok && contract_ok) {
            expect(!direct_ok->corrected && !contract_ok->corrected);
            expect(direct_ok->x == contract_ok->x);
            expect(direct_ok->y == contract_ok->y);
            expect(direct_ok->z == contract_ok->z);
            expect(direct_ok->yaw == contract_ok->yaw);
            expect(direct_ok->pitch == contract_ok->pitch);
            expect(direct_ok->view_distance == contract_ok->view_distance);
        }
        direct_port->tick();
        contract_port->tick();
        expect(data::to_hex(direct_port->state_hash()) ==
               data::to_hex(contract_port->state_hash()));
        const auto direct_bad{direct_port->submit_player_move(
            7, 200.0, 64.0, 0.5, 0.0F, 0.0F, true)};
        const auto contract_bad{contract_port->submit_player_move(
            7, 200.0, 64.0, 0.5, 0.0F, 0.0F, true)};
        expect(direct_bad.has_value() && contract_bad.has_value());
        if (direct_bad && contract_bad) {
            expect(direct_bad->corrected && contract_bad->corrected);
            expect(direct_bad->x == contract_bad->x);
            expect(direct_bad->y == contract_bad->y);
            expect(direct_bad->z == contract_bad->z);
        }
        direct_port->tick();
        contract_port->tick();
        expect(data::to_hex(direct_port->state_hash()) ==
               data::to_hex(contract_port->state_hash()));
        contract_port->close();
    };

    "world port/contract routes legacy snapshot payloads when capture is "
    "absent"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path, 9)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        auto legacy{recording_world_vtable};
        legacy.snapshot_capture = nullptr;
        legacy.snapshot_encode = nullptr;
        legacy.snapshot_release = nullptr;
        handles.world = &legacy;
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(world_path.string()).has_value());
        const auto dirt{port->intern_block("minecraft:dirt")};
        expect(dirt.has_value());
        if (dirt) {
            expect(port->set_block({0, 2, 0}, *dirt).has_value());
        }
        const auto pending{port->snapshot_pending()};
        expect(pending.has_value() && !pending->empty());
        expect(provider.world_snapshot_requests >= 1);
        expect(provider.world_snapshot_captures == 0);
        if (pending) {
            auto written{port->write_pending(*pending)};
            expect(written.has_value());
            if (written) {
                port->mark_clean(*written);
            }
        }
        expect(port->flush().has_value());
        expect(provider.world_clock_states == 1);
        expect(provider.world_snapshot_encodes == 0);
        port->close();
    };

    "world port/contract discards pending snapshot captures on request and "
    "when the writer queue is full"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path, 19)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(world_path.string()).has_value());
        const auto dirt{port->intern_block("minecraft:dirt")};
        expect(dirt.has_value());
        if (dirt) {
            expect(port->set_block({0, 2, 0}, *dirt).has_value());
        }
        const auto pending{port->snapshot_pending()};
        expect(pending.has_value() && !pending->empty());
        if (pending) {
            port->discard_pending(*pending);
            expect(provider.world_snapshot_releases ==
                   static_cast<int>(pending->size()));
            expect(provider.captured_snapshots.empty());
        }
        const auto releases_before{provider.world_snapshot_releases};
        const auto captures_before{provider.world_snapshot_captures};

        provider.block_storage_writes = true;
        server::server_run_options options{};
        options.autosave_interval_ticks = 1;
        options.compact_interval_ticks = 0;
        options.store_compact_interval_ticks = 0;
        options.content_gc_interval_ticks = 0;
        server::maintenance_service maintenance{};
        expect(maintenance.start(*port, options).has_value());
        std::unique_lock gate{provider.storage_gate_mutex};
        for (int tick{1}; tick <= 20 && !provider.storage_write_waiting;
             ++tick) {
            gate.unlock();
            maintenance.post_tick(tick);
            gate.lock();
        }
        provider.storage_gate_cv.wait_for(
            gate, std::chrono::seconds{2},
            [&provider] { return provider.storage_write_waiting; });
        expect(provider.storage_write_waiting);
        for (int tick{21};
             tick <= 60 && provider.world_snapshot_releases == releases_before;
             ++tick) {
            gate.unlock();
            maintenance.post_tick(tick);
            gate.lock();
        }
        expect(provider.world_snapshot_releases >= releases_before + 1);
        expect(provider.world_snapshot_captures >= captures_before + 4);
        provider.release_storage_writes = true;
        gate.unlock();
        provider.storage_gate_cv.notify_all();
        maintenance.drain();
        maintenance.stop();
        expect(provider.captured_snapshots.empty());
        port->close();
    };

    "world port/contract command give fails closed without item rules and "
    "uses a separate sim provider when present"_test = [] {
        test_support::scratch_directory directory{};
        const auto first_path{directory.path() / "world1"};
        auto opened{open_flat_world(first_path, 13)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        auto without_world_rules{recording_world_vtable};
        without_world_rules.set_item_table = nullptr;
        auto without_sim_rules{recording_sim_vtable};
        without_sim_rules.set_item_table = nullptr;
        handles.world = &without_world_rules;
        handles.sim = &without_sim_rules;
        auto port{server::make_world_port(handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        expect(port->open(first_path.string()).has_value());
        expect(port->add_player(sim::player_table::registration{
                                    .connection = 5,
                                    .name = "Alice",
                                    .world = "overworld",
                                    .x = 1.5,
                                    .y = 64.0,
                                    .z = 2.5,
                                    .inventory_slots = 36,
                                })
                   .has_value());
        auto environment{std::make_shared<server::command_environment>()};
        environment->world = port.get();
        auto bridge{server::make_command_bridge(environment)};
        (void)bridge;
        environment->remember_key(11, 5, "11111111-1111-1111-1111-111111111111",
                                  "minecraft:overworld");
        std::vector<std::string> replies{};
        command::player_source source{
            "Alice",
            11,
            command::level::admin,
            [&replies](const command::message &message) {
                replies.emplace_back(
                    refrain::net::render_english(server::net_message(message))
                        .value_or(message.fallback));
            },
            []() { return std::vector<std::string>{"Alice"}; },
        };
        const auto refused{environment->dispatcher.execute(
            "give Alice minecraft:stone 1", source)};
        expect(!refused.has_value());
        if (!refused) {
            expect(refused.error().message.find("item registry") !=
                   std::string::npos)
                << refused.error().message;
        }
        expect(provider.sim_items_added == 0);
        port->close();

        const auto second_path{directory.path() / "world2"};
        const auto sim_path{directory.path() / "world-sim"};
        auto opened2{open_flat_world(second_path, 13)};
        auto opened_sim{open_flat_world(sim_path, 13)};
        expect(opened2.has_value() && opened_sim.has_value());
        if (!opened2 || !opened_sim) {
            return;
        }
        recording_provider world_provider2{.world = &*opened2};
        recording_provider sim_provider2{.world = &*opened_sim};
        recording_provider storage_provider2{};
        auto handles2{recording_contract_handles(world_provider2)};
        handles2.sim_self = &sim_provider2;
        handles2.storage_self = &storage_provider2;
        auto port2{server::make_world_port(handles2)};
        expect(port2 != nullptr);
        if (!port2) {
            return;
        }
        expect(port2->open(second_path.string()).has_value());
        expect(port2
                   ->add_player(sim::player_table::registration{
                       .connection = 6,
                       .name = "Bob",
                       .world = "overworld",
                       .x = 1.5,
                       .y = 64.0,
                       .z = 2.5,
                       .inventory_slots = 36,
                   })
                   .has_value());
        sim::item_table items{};
        items.insert("minecraft:stone",
                     sim::item_definition{.max_stack_size = 64});
        port2->set_item_table(std::move(items));
        expect(world_provider2.world_item_tables == 1);
        expect(sim_provider2.world_item_tables == 0);
        expect(world_provider2.sim_item_tables == 0);
        expect(sim_provider2.sim_item_tables == 1);
        expect(opened2->items().find("minecraft:stone") != nullptr);
        expect(opened_sim->items().find("minecraft:stone") != nullptr);
        expect(port2->items() != nullptr);
        if (port2->items() != nullptr) {
            expect(port2->items()->find("minecraft:stone") != nullptr);
        }
        sim::block_light_table light{};
        light.insert("minecraft:stone",
                     sim::block_light_property{.emission = 0, .dampening = 15});
        expect(port2->set_block_light_table(std::move(light)).has_value());
        expect(world_provider2.world_light_tables == 1);
        expect(sim_provider2.world_light_tables == 0);
        expect(world_provider2.sim_light_tables == 0);
        expect(sim_provider2.sim_light_tables == 1);
        expect(opened2->block_light().find("minecraft:stone") != nullptr);
        expect(opened_sim->block_light().find("minecraft:stone") != nullptr);
        auto environment2{std::make_shared<server::command_environment>()};
        environment2->world = port2.get();
        auto bridge2{server::make_command_bridge(environment2)};
        (void)bridge2;
        environment2->remember_key(21, 6,
                                   "22222222-2222-2222-2222-222222222222",
                                   "minecraft:overworld");
        command::player_source source2{
            "Bob",
            21,
            command::level::admin,
            [](const command::message &) {},
            []() { return std::vector<std::string>{"Bob"}; },
        };
        const auto given{environment2->dispatcher.execute(
            "give Bob minecraft:stone 2", source2)};
        expect(given.has_value());
        if (given) {
            expect(given->value == 2);
        }
        expect(sim_provider2.sim_items_added == 1);
        expect(world_provider2.sim_items_added == 0);
        expect(opened_sim->players().find_by_connection(6) != nullptr);
        expect(opened2->players().find_by_connection(6) == nullptr);
        port2->close();
    };

    "world port/set_block publishes the same block_changed event on both "
    "ports"_test = [] {
        test_support::scratch_directory directory{};
        const auto direct_path{directory.path() / "direct"};
        const auto contract_path{directory.path() / "contract"};
        auto direct_world{open_flat_world(direct_path, 303)};
        auto contract_world{open_flat_world(contract_path, 303)};
        expect(direct_world.has_value() && contract_world.has_value());
        if (!direct_world || !contract_world) {
            return;
        }
        auto direct_port{server::make_borrowed_world_port(*direct_world)};
        recording_provider provider{.world = &*contract_world};
        auto contract_port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(direct_port != nullptr && contract_port != nullptr);
        if (!direct_port || !contract_port) {
            return;
        }
        expect(contract_port->open(contract_path.string()).has_value());

        std::vector<refrain::services::sim::block_changed> direct_events{};
        std::vector<refrain::services::sim::block_changed> contract_events{};
        const auto watch =
            [](server::world_port &port,
               std::vector<refrain::services::sim::block_changed> &events) {
                expect(port.events() != nullptr);
                if (port.events() == nullptr) {
                    return;
                }
                (void)port.events()
                    ->subscribe<refrain::services::sim::block_changed>(
                        [&events](const refrain::services::sim::block_changed
                                      &event) { events.push_back(event); });
            };
        watch(*direct_port, direct_events);
        watch(*contract_port, contract_events);

        const sim::block_pos pos{1, 2, 1};
        const auto before{direct_port->block_at(pos)};
        expect(before != sim::air_block);
        expect(contract_port->block_at(pos) == before);
        expect(direct_port->set_block(pos, sim::air_block).has_value());
        expect(contract_port->set_block(pos, sim::air_block).has_value());
        expect(direct_port->block_at(pos) == sim::air_block);
        expect(contract_port->block_at(pos) == sim::air_block);
        expect(direct_events.size() == 1U);
        expect(contract_events.size() == direct_events.size());
        if (direct_events.size() == 1U && contract_events.size() == 1U) {
            const auto &left{direct_events.front()};
            const auto &right{contract_events.front()};
            expect(left.x == right.x);
            expect(left.y == right.y);
            expect(left.z == right.z);
            expect(left.old_state == right.old_state);
            expect(left.new_state == right.new_state);
            expect(left.x == pos.x);
            expect(left.y == pos.y);
            expect(left.z == pos.z);
            expect(left.old_state == before);
            expect(left.new_state == sim::air_block);
        }
        expect(direct_port->set_block(pos, sim::air_block).has_value());
        expect(contract_port->set_block(pos, sim::air_block).has_value());
        expect(direct_events.size() == 1U);
        expect(contract_events.size() == 1U);
        contract_port->close();
    };

    "world port/set_block reports the applied previous state on an unloaded "
    "stored column on both ports"_test = [] {
        test_support::scratch_directory directory{};
        const auto direct_path{directory.path() / "direct"};
        const auto contract_path{directory.path() / "contract"};
        auto direct_world{open_flat_world(direct_path, 606, false, 2)};
        auto contract_world{open_flat_world(contract_path, 606, false, 2)};
        expect(direct_world.has_value() && contract_world.has_value());
        if (!direct_world || !contract_world) {
            return;
        }
        auto direct_port{server::make_borrowed_world_port(*direct_world)};
        recording_provider provider{.world = &*contract_world};
        auto contract_port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(direct_port != nullptr && contract_port != nullptr);
        if (!direct_port || !contract_port) {
            return;
        }
        expect(contract_port->open(contract_path.string()).has_value());
        expect(direct_port->loaded_chunks() == 0U);
        expect(contract_port->loaded_chunks() == 0U);

        std::vector<refrain::services::sim::block_changed> direct_events{};
        std::vector<refrain::services::sim::block_changed> contract_events{};
        const auto watch =
            [](server::world_port &port,
               std::vector<refrain::services::sim::block_changed> &events) {
                expect(port.events() != nullptr);
                if (port.events() == nullptr) {
                    return;
                }
                (void)port.events()
                    ->subscribe<refrain::services::sim::block_changed>(
                        [&events](const refrain::services::sim::block_changed
                                      &event) { events.push_back(event); });
            };
        watch(*direct_port, direct_events);
        watch(*contract_port, contract_events);

        const auto direct_stone{direct_port->intern_block("minecraft:stone")};
        const auto contract_stone{
            contract_port->intern_block("minecraft:stone")};
        expect(direct_stone.has_value());
        expect(contract_stone.has_value());
        if (!direct_stone || !contract_stone) {
            contract_port->close();
            return;
        }
        expect(*direct_stone == *contract_stone);
        expect(*direct_stone != sim::air_block);

        // A real change on a persisted but unloaded column loads the column
        // and reports the actual stored block as the previous state.
        const sim::block_pos change_pos{17, 2, 1};
        expect(direct_port->block_at(change_pos) == sim::air_block);
        expect(contract_port->block_at(change_pos) == sim::air_block);
        expect(direct_port->set_block(change_pos, sim::air_block).has_value());
        expect(
            contract_port->set_block(change_pos, sim::air_block).has_value());
        expect(direct_port->loaded_chunks() == 1U);
        expect(contract_port->loaded_chunks() == 1U);
        expect(direct_port->block_at(change_pos) == sim::air_block);
        expect(contract_port->block_at(change_pos) == sim::air_block);
        expect(direct_events.size() == 1U);
        expect(contract_events.size() == direct_events.size());
        if (direct_events.size() == 1U && contract_events.size() == 1U) {
            const auto &left{direct_events.front()};
            const auto &right{contract_events.front()};
            expect(left.x == change_pos.x && right.x == change_pos.x);
            expect(left.y == change_pos.y && right.y == change_pos.y);
            expect(left.z == change_pos.z && right.z == change_pos.z);
            expect(left.old_state == *direct_stone);
            expect(right.old_state == *contract_stone);
            expect(left.old_state != sim::air_block);
            expect(left.new_state == sim::air_block);
            expect(right.new_state == sim::air_block);
        }

        // Writing the stored state back to another persisted but unloaded
        // column is a no-op and must not publish an event on either port.
        const sim::block_pos noop_pos{0, 2, 0};
        expect(direct_port->block_at(noop_pos) == sim::air_block);
        expect(contract_port->block_at(noop_pos) == sim::air_block);
        expect(direct_port->set_block(noop_pos, *direct_stone).has_value());
        expect(contract_port->set_block(noop_pos, *contract_stone).has_value());
        expect(direct_port->loaded_chunks() == 2U);
        expect(contract_port->loaded_chunks() == 2U);
        expect(direct_port->block_at(noop_pos) == *direct_stone);
        expect(contract_port->block_at(noop_pos) == *contract_stone);
        expect(direct_events.size() == 1U);
        expect(contract_events.size() == 1U);
        contract_port->close();
    };

    "world port/contract clears the sim event listener on close and "
    "destruction"_test = [] {
        test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        auto opened{open_flat_world(world_path, 505)};
        expect(opened.has_value());
        if (!opened) {
            return;
        }
        recording_provider provider{.world = &*opened};
        auto handles{recording_contract_handles(provider)};
        {
            auto port{server::make_world_port(handles)};
            expect(port != nullptr);
            if (!port) {
                return;
            }
            expect(port->open(world_path.string()).has_value());
            expect(provider.sim_event_listeners == 1);
            expect(provider.sim_event_listener != nullptr);
            expect(provider.sim_event_listener_userdata == port.get());
            port->close();
            expect(provider.sim_event_listeners == 2);
            expect(provider.sim_event_listener == nullptr);
            expect(provider.sim_event_listener_userdata == nullptr);
            expect(port->events() == nullptr);
            refrain_services_sim_tick_event tick{};
            tick.tick = 1;
            notify_sim_event(provider,
                             REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_TYPE, tick);
        }
        {
            auto port{server::make_world_port(handles)};
            expect(port != nullptr);
            if (!port) {
                return;
            }
            expect(port->open(world_path.string()).has_value());
            expect(provider.sim_event_listeners == 3);
            expect(provider.sim_event_listener != nullptr);
            expect(provider.sim_event_listener_userdata == port.get());
            port.reset();
            expect(provider.sim_event_listeners == 4);
            expect(provider.sim_event_listener == nullptr);
            expect(provider.sim_event_listener_userdata == nullptr);
            refrain_services_sim_tick_event tick{};
            tick.tick = 2;
            notify_sim_event(provider,
                             REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_TYPE, tick);
        }
    };

    "world port/contract gameplay projections entities streams and clock "
    "match the direct port"_test = [] {
        test_support::scratch_directory directory{};
        const auto direct_path{directory.path() / "direct"};
        const auto contract_path{directory.path() / "contract"};
        auto direct_world{open_flat_world(direct_path, 404)};
        auto contract_world{open_flat_world(contract_path, 404)};
        expect(direct_world.has_value() && contract_world.has_value());
        if (!direct_world || !contract_world) {
            return;
        }
        auto direct_port{server::make_borrowed_world_port(*direct_world)};
        recording_provider provider{.world = &*contract_world};
        auto contract_port{
            server::make_world_port(recording_contract_handles(provider))};
        expect(direct_port != nullptr && contract_port != nullptr);
        if (!direct_port || !contract_port) {
            return;
        }
        expect(contract_port->open(contract_path.string()).has_value());

        const auto join = [](server::world_port &port, std::uint64_t connection,
                             std::string name) {
            return port.add_player(sim::player_table::registration{
                .connection = connection,
                .name = std::move(name),
                .world = "overworld",
                .x = 1.5,
                .y = 64.0,
                .z = 2.5,
                .game_mode = 0,
                .inventory_slots = 4,
            });
        };
        expect(join(*direct_port, 7, "Alice").has_value());
        expect(join(*contract_port, 7, "Alice").has_value());
        expect(join(*direct_port, 8, "Bob").has_value());
        expect(join(*contract_port, 8, "Bob").has_value());

        auto *direct_record{direct_world->players().find_by_connection(7)};
        auto *contract_record{contract_world->players().find_by_connection(7)};
        expect(direct_record != nullptr && contract_record != nullptr);
        if (direct_record == nullptr || contract_record == nullptr) {
            contract_port->close();
            return;
        }
        for (auto *record : {direct_record, contract_record}) {
            record->food_level = 12;
            record->saturation = 3.5F;
            record->experience_progress = 0.25F;
            record->experience_level = 4;
            record->total_experience = 55;
            record->last_attacker = 42;
            record->last_damage = sim::damage_source::fall;
            record->selected_slot = 3;
            record->inventory[1] =
                sim::item_stack{.item = "test:tool", .count = 2};
        }
        const auto same_projection =
            [](const server::player_projection &left,
               const server::player_projection &right) {
                return left.connection == right.connection &&
                       left.entity_id == right.entity_id &&
                       left.name == right.name && left.world == right.world &&
                       left.x == right.x && left.y == right.y &&
                       left.z == right.z && left.yaw == right.yaw &&
                       left.pitch == right.pitch &&
                       left.on_ground == right.on_ground &&
                       left.game_mode == right.game_mode &&
                       left.health == right.health &&
                       left.view_distance == right.view_distance &&
                       left.client_driven == right.client_driven &&
                       left.dead == right.dead &&
                       left.food_level == right.food_level &&
                       left.saturation == right.saturation &&
                       left.experience_progress == right.experience_progress &&
                       left.experience_level == right.experience_level &&
                       left.total_experience == right.total_experience &&
                       left.last_attacker == right.last_attacker &&
                       left.last_damage == right.last_damage &&
                       left.selected_slot == right.selected_slot;
            };

        const auto direct_projected{direct_port->player(7)};
        const auto contract_projected{contract_port->player(7)};
        expect(direct_projected.has_value() && contract_projected.has_value());
        if (direct_projected && contract_projected) {
            expect(same_projection(*direct_projected, *contract_projected));
            expect(direct_projected->food_level == 12);
            expect(direct_projected->saturation == 3.5F);
            expect(direct_projected->experience_level == 4);
            expect(direct_projected->total_experience == 55);
            expect(direct_projected->last_attacker == 42U);
            expect(direct_projected->last_damage ==
                   static_cast<std::uint32_t>(sim::damage_source::fall));
            expect(direct_projected->selected_slot == 3U);
        }
        const auto direct_by_entity{direct_port->player_by_entity(
            direct_projected ? direct_projected->entity_id : 0)};
        const auto contract_by_entity{contract_port->player_by_entity(
            contract_projected ? contract_projected->entity_id : 0)};
        expect(direct_by_entity.has_value() && contract_by_entity.has_value());
        if (direct_by_entity && contract_by_entity) {
            expect(same_projection(*direct_by_entity, *contract_by_entity));
            expect(direct_by_entity->connection == 7U);
        }
        const auto direct_missing_player{direct_port->player_by_entity(9999)};
        const auto contract_missing_player{
            contract_port->player_by_entity(9999)};
        expect(!direct_missing_player.has_value() &&
               !contract_missing_player.has_value());
        if (!direct_missing_player && !contract_missing_player) {
            expect(direct_missing_player.error().code ==
                   refrain::error_code::not_found);
            expect(contract_missing_player.error() ==
                   refrain::services::sim::sim_error::not_found);
            expect(
                refrain::error_segment(contract_missing_player.error().code) ==
                refrain::services::sim::sim_error_domain.segment);
        }

        const auto direct_slot{direct_port->player_inventory_at(7, 1)};
        const auto contract_slot{contract_port->player_inventory_at(7, 1)};
        expect(direct_slot.has_value() && contract_slot.has_value());
        if (direct_slot && contract_slot) {
            expect(direct_slot->item == contract_slot->item);
            expect(direct_slot->count == contract_slot->count);
            expect(direct_slot->item == "test:tool");
            expect(direct_slot->count == 2U);
        }
        const auto direct_slot_missing{direct_port->player_inventory_at(7, 99)};
        const auto contract_slot_missing{
            contract_port->player_inventory_at(7, 99)};
        expect(!direct_slot_missing.has_value() &&
               !contract_slot_missing.has_value());
        if (!direct_slot_missing && !contract_slot_missing) {
            expect(direct_slot_missing.error().code ==
                   refrain::error_code::invalid_argument);
            expect(contract_slot_missing.error() ==
                   refrain::services::sim::sim_error::out_of_bounds);
            expect(refrain::error_segment(contract_slot_missing.error().code) ==
                   refrain::services::sim::sim_error_domain.segment);
        }
        expect(provider.sim_inventory_slots_read > 0);

        expect(direct_port->set_player_food(7, 3).has_value());
        expect(contract_port->set_player_food(7, 3).has_value());
        expect(provider.sim_food_sets == 1);
        expect(direct_record->food_level == 3);
        expect(contract_record->food_level == 3);
        expect(direct_record->saturation == 3.0F);
        expect(contract_record->saturation == 3.0F);
        const auto invalid_food{contract_port->set_player_food(7, 21)};
        expect(!invalid_food.has_value());
        if (!invalid_food) {
            expect(invalid_food.error() ==
                   refrain::services::sim::sim_error::invalid_argument);
            expect(refrain::error_segment(invalid_food.error().code) ==
                   refrain::services::sim::sim_error_domain.segment);
        }
        const auto missing_food{contract_port->set_player_food(99, 3)};
        expect(!missing_food.has_value());
        if (!missing_food) {
            expect(missing_food.error() ==
                   refrain::services::sim::sim_error::not_found);
            expect(refrain::error_segment(missing_food.error().code) ==
                   refrain::services::sim::sim_error_domain.segment);
        }
        expect(provider.sim_food_sets == 1);

        const auto direct_level{direct_port->add_player_experience(7, 16)};
        const auto contract_level{contract_port->add_player_experience(7, 16)};
        expect(direct_level.has_value() && contract_level.has_value());
        if (direct_level && contract_level) {
            expect(*direct_level == *contract_level);
        }
        expect(provider.sim_experience_adds == 1);
        expect(direct_record->experience_level ==
               contract_record->experience_level);
        expect(direct_record->total_experience ==
               contract_record->total_experience);
        const auto missing_experience{
            contract_port->add_player_experience(99, 5)};
        expect(!missing_experience.has_value());
        if (!missing_experience) {
            expect(missing_experience.error() ==
                   refrain::services::sim::sim_error::not_found);
            expect(refrain::error_segment(missing_experience.error().code) ==
                   refrain::services::sim::sim_error_domain.segment);
        }

        const auto direct_entity{
            direct_port->spawn_entity("minecraft:pig", 3.5, 64.0, 4.5)};
        const auto contract_entity{
            contract_port->spawn_entity("minecraft:pig", 3.5, 64.0, 4.5)};
        expect(direct_entity.has_value() && contract_entity.has_value());
        if (!direct_entity || !contract_entity) {
            contract_port->close();
            return;
        }
        if (direct_entity && contract_entity) {
            expect(*direct_entity == *contract_entity);
        }
        const auto direct_count{direct_port->entity_count()};
        const auto contract_count{contract_port->entity_count()};
        expect(direct_count.has_value() && contract_count.has_value());
        if (direct_count && contract_count) {
            expect(*direct_count == *contract_count);
            expect(*direct_count == 1U);
        }
        expect(provider.sim_entity_counts == 1);
        const auto direct_entity_view{direct_port->entity_at(0)};
        const auto contract_entity_view{contract_port->entity_at(0)};
        expect(direct_entity_view.has_value() &&
               contract_entity_view.has_value());
        if (direct_entity_view && contract_entity_view) {
            expect(direct_entity_view->id == contract_entity_view->id);
            expect(direct_entity_view->type == contract_entity_view->type);
            expect(direct_entity_view->x == contract_entity_view->x);
            expect(direct_entity_view->y == contract_entity_view->y);
            expect(direct_entity_view->z == contract_entity_view->z);
            expect(direct_entity_view->type == "minecraft:pig");
        }
        expect(provider.sim_entity_reads == 1);
        const auto direct_entity_missing{direct_port->entity_at(5)};
        const auto contract_entity_missing{contract_port->entity_at(5)};
        expect(!direct_entity_missing.has_value() &&
               !contract_entity_missing.has_value());
        if (!direct_entity_missing && !contract_entity_missing) {
            expect(direct_entity_missing.error().code ==
                   refrain::error_code::not_found);
            expect(contract_entity_missing.error() ==
                   refrain::services::sim::sim_error::not_found);
            expect(
                refrain::error_segment(contract_entity_missing.error().code) ==
                refrain::services::sim::sim_error_domain.segment);
        }

        std::vector<std::string> direct_events{};
        std::vector<std::string> contract_events{};
        const auto watch = [](server::world_port &port,
                              std::vector<std::string> &events) {
            expect(port.events() != nullptr);
            if (port.events() == nullptr) {
                return;
            }
            (void)port.events()
                ->subscribe<refrain::services::sim::block_changed>(
                    [&events](
                        const refrain::services::sim::block_changed &event) {
                        events.push_back(fmt::format(
                            "block {} {} {} {} {}", event.x, event.y, event.z,
                            event.old_state, event.new_state));
                    });
            (void)port.events()
                ->subscribe<refrain::services::sim::entity_spawned>(
                    [&events](
                        const refrain::services::sim::entity_spawned &event) {
                        events.push_back(
                            fmt::format("spawn {} {} {} {} {}", event.id,
                                        event.type, event.x, event.y, event.z));
                    });
            (void)port.events()
                ->subscribe<refrain::services::sim::entity_removed>(
                    [&events](
                        const refrain::services::sim::entity_removed &event) {
                        events.push_back(fmt::format("remove {}", event.id));
                    });
            (void)port.events()->subscribe<refrain::services::sim::tick_event>(
                [&events](const refrain::services::sim::tick_event &event) {
                    events.push_back(fmt::format("tick {}", event.tick));
                });
        };
        watch(*direct_port, direct_events);
        watch(*contract_port, contract_events);
        expect(provider.sim_event_listeners == 1);
        const auto direct_extra{
            direct_port->spawn_entity("minecraft:cow", 5.5, 64.0, 5.5)};
        const auto contract_extra{
            contract_port->spawn_entity("minecraft:cow", 5.5, 64.0, 5.5)};
        expect(direct_extra.has_value() && contract_extra.has_value());
        if (!direct_extra || !contract_extra) {
            contract_port->close();
            return;
        }
        expect(*direct_extra == *contract_extra);

        const sim::block_pos edit_pos{1, 2, 1};
        const sim::block_change edit{
            .pos = edit_pos,
            .old_state = direct_port->block_at(edit_pos),
            .new_state = sim::air_block,
        };
        expect(edit.old_state != sim::air_block);
        const std::array<sim::block_change, 1> edits{edit};
        const auto direct_applied{direct_port->set_blocks(edits)};
        const auto contract_applied{contract_port->set_blocks(edits)};
        expect(direct_applied.has_value() && contract_applied.has_value());
        if (direct_applied && contract_applied) {
            expect(*direct_applied == *contract_applied);
            expect(*direct_applied == 1U);
        }
        const auto direct_drained{direct_port->take_block_edits()};
        const auto contract_drained{contract_port->take_block_edits()};
        expect(direct_drained.size() == 1U);
        expect(contract_drained.size() == direct_drained.size());
        if (contract_drained.size() == 1U && direct_drained.size() == 1U) {
            expect(contract_drained.front().pos.x ==
                   direct_drained.front().pos.x);
            expect(contract_drained.front().pos.y ==
                   direct_drained.front().pos.y);
            expect(contract_drained.front().pos.z ==
                   direct_drained.front().pos.z);
            expect(contract_drained.front().old_state ==
                   direct_drained.front().old_state);
            expect(contract_drained.front().new_state ==
                   direct_drained.front().new_state);
        }
        expect(provider.sim_block_edit_drains == 1);
        expect(direct_port->take_block_edits().empty());
        expect(contract_port->take_block_edits().empty());
        const auto direct_light{direct_port->take_light_changes()};
        const auto contract_light{contract_port->take_light_changes()};
        expect(contract_light.size() == direct_light.size());
        if (contract_light.size() == direct_light.size()) {
            for (std::size_t index{0}; index < direct_light.size(); ++index) {
                expect(contract_light[index].pos.x ==
                       direct_light[index].pos.x);
                expect(contract_light[index].pos.z ==
                       direct_light[index].pos.z);
                expect(contract_light[index].section_y ==
                       direct_light[index].section_y);
            }
        }
        expect(provider.sim_light_drains == 1);

        const auto contract_removed{
            contract_port->remove_entity(*contract_entity)};
        expect(contract_removed);
        expect(direct_port->remove_entity(*direct_entity));
        direct_port->tick();
        contract_port->tick();
        expect(direct_events == contract_events);
        expect(provider.sim_ticks == 1);

        const auto same_clock = [](const server::clock_projection &left,
                                   const server::clock_projection &right) {
            return left.clock.game_time == right.clock.game_time &&
                   left.clock.total_ticks == right.clock.total_ticks &&
                   left.clock.partial_tick == right.clock.partial_tick &&
                   left.clock.rate == right.clock.rate &&
                   left.clock.paused == right.clock.paused &&
                   left.weather.raining == right.weather.raining &&
                   left.weather.thundering == right.weather.thundering &&
                   left.weather.rain_time == right.weather.rain_time &&
                   left.weather.thunder_time == right.weather.thunder_time &&
                   left.weather.clear_weather_time ==
                       right.weather.clear_weather_time &&
                   left.weather.rain_level == right.weather.rain_level &&
                   left.weather.thunder_level == right.weather.thunder_level;
        };
        const auto direct_clock{direct_port->read_clock()};
        const auto contract_clock{contract_port->read_clock()};
        expect(direct_clock.has_value() && contract_clock.has_value());
        if (direct_clock && contract_clock) {
            expect(same_clock(*direct_clock, *contract_clock));
        }
        expect(provider.world_clock_reads == 1);
        expect(direct_port->set_clock_ticks(1234).has_value());
        expect(contract_port->set_clock_ticks(1234).has_value());
        expect(direct_port->add_clock_ticks(567).has_value());
        expect(contract_port->add_clock_ticks(567).has_value());
        expect(direct_port->set_clock_paused(true).has_value());
        expect(contract_port->set_clock_paused(true).has_value());
        expect(direct_port->set_weather(true, true, 0, 400, 200).has_value());
        expect(contract_port->set_weather(true, true, 0, 400, 200).has_value());
        expect(provider.world_clock_mutations == 4);
        const auto direct_changed{direct_port->read_clock()};
        const auto contract_changed{contract_port->read_clock()};
        expect(direct_changed.has_value() && contract_changed.has_value());
        if (direct_changed && contract_changed) {
            expect(same_clock(*direct_changed, *contract_changed));
            expect(contract_changed->clock.total_ticks == 1801);
            expect(contract_changed->clock.paused);
            expect(contract_changed->weather.raining);
            expect(contract_changed->weather.thundering);
        }
        const auto direct_extra_removed{
            direct_port->remove_entity(*direct_extra)};
        expect(direct_extra_removed) << "extra entity removal";
        expect(contract_port->remove_entity(*contract_extra));
        contract_port->close();
    };

    "world_port/applied block changes survive a throwing listener"_test = [] {
        refrain::log::shutdown();
        test_support::scratch_directory directory{};
        const auto log_path{directory.path() / "world-port.log"};
        refrain::log::config cfg{};
        cfg.console_level = refrain::log::level::off;
        cfg.file_path = log_path.string();
        cfg.file_level = refrain::log::level::error;
        expect(static_cast<bool>(refrain::log::init(cfg)));

        auto opened{open_flat_world(directory.path() / "world")};
        expect(opened.has_value());
        if (!opened) {
            refrain::log::shutdown();
            return;
        }
        auto port{server::make_borrowed_world_port(*opened)};
        expect(port != nullptr);
        if (!port) {
            refrain::log::shutdown();
            return;
        }
        (void)port->events()->subscribe<refrain::services::sim::block_changed>(
            [](const refrain::services::sim::block_changed &) {
                throw std::runtime_error{"listener failure"};
            });
        const sim::block_pos stone_pos{0, 2, 0};
        const std::array<sim::block_change, 1> changes{{
            {.pos = stone_pos,
             .old_state = port->block_at(stone_pos),
             .new_state = sim::air_block},
        }};
        const auto applied{port->set_blocks(changes)};
        expect(applied.has_value());
        if (applied) {
            expect(*applied == 1U);
        }
        expect(port->block_at(stone_pos) == sim::air_block);
        refrain::log::shutdown();

        const auto text{read_text(log_path)};
        expect(text.find("listener 1 threw while handling event type") !=
               std::string::npos)
            << text;
        expect(count_occurrences(text, "contained an unexpected exception") ==
               0U)
            << text;
    };
};

} // namespace
