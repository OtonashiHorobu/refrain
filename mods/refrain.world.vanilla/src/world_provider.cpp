// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// `refrain:world` provider for `refrain.world.vanilla`.
//
// The process hosts one world, so the contract is a singleton: the provider
// borrows the live aggregate the simulation provider opened for this
// composition, named in `world_config`. Block edits, chunk residency and the
// state hash then observe one live view, and the simulation provider alone
// creates and destroys that object. A world view never opens the level
// directory itself and never looks the aggregate up in a process-wide table:
// the contract reference handed to `open_world` is the only route to it. Chunk
// views are borrowed from `sections_` and valid only for the call that
// produced them.

#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/services/world_abi.h>

#include <refrain/core/error.hpp>
#include <refrain/host/abi_bridge.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/mod/static_mod.hpp>
#include <refrain/sim/light.hpp>
#include <refrain/sim/world.hpp>
#include <refrain/world/chunk_codec.hpp>
#include <refrain/world/store.hpp>

#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace abi = refrain::host::abi;

/// Status rows for the codes the `refrain:world` contract distinguishes;
/// every other error is an internal failure.
constexpr abi::status_entry world_statuses[]{
    {refrain::error_code::not_found,
     REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED},
    {refrain::error_code::invalid_argument,
     REFRAIN_SERVICES_WORLD_WORLD_ERROR_OUT_OF_BOUNDS},
    {refrain::error_code::unsupported,
     REFRAIN_SERVICES_WORLD_WORLD_ERROR_NOT_IMPLEMENTED},
    {refrain::error_code::already_exists,
     REFRAIN_SERVICES_WORLD_WORLD_ERROR_ALREADY_EXISTS},
};

auto world_failure(const refrain::error &error) -> refrain_status {
    return abi::to_status(error, world_statuses,
                          REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL);
}

constexpr auto chunk_of(std::int32_t value) noexcept -> std::int32_t {
    const auto wide{static_cast<std::int64_t>(value)};
    return static_cast<std::int32_t>((wide - (wide < 0 ? 15 : 0)) / 16);
}

struct world_provider {
    /// Borrowed live aggregate, named by `open_world`. Non-null only while a
    /// world is open through this provider; the simulation provider owns the
    /// object and outlives this borrow.
    refrain::sim::world *world{nullptr};
    std::vector<refrain_core_chunk_section_view> sections{};
    /// Backing storage for the borrowed `refrain_str` a level projection
    /// returns; the value is valid until the next projection call.
    std::string level_name{};
    /// Backing storage for borrowed outputs of the incremental calls.
    std::vector<std::byte> chunk_payload_bytes{};
    std::vector<std::vector<std::byte>> snapshot_bytes{};
    std::vector<refrain_services_world_snapshot_payload> snapshot_entries{};
    std::mutex snapshot_mutex{};
    std::map<std::uint64_t, refrain::sim::pending_snapshot>
        captured_snapshots{};
    std::uint64_t next_snapshot_token{1};
    std::vector<refrain_services_world_snapshot_capture_entry>
        captured_entries{};
    std::vector<std::uint8_t> encoded_snapshot_bytes{};
    std::vector<refrain::sim::chunk_pos> resident_cache{};
    std::vector<refrain::sim::resident_column> unticketed_cache{};

    /// The aggregate layout this provider accepts. 1 names the
    /// `refrain::sim::world` object the `refrain:world` contract describes.
    static constexpr std::uint32_t aggregate_layout_sim_world{1};

    [[nodiscard]] auto live() const noexcept -> refrain::sim::world * {
        return world;
    }

    static auto open_world(void *self,
                           const refrain_services_world_world_config *config)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || config == nullptr ||
            config->struct_size != REFRAIN_SERVICES_WORLD_WORLD_CONFIG_SIZE) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OPEN_FAILED;
        }
        if (provider->world != nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_ALREADY_OPEN;
        }
        // The aggregate is validated through the contract, not through a
        // provider id: the runtime named it in a reply from the simulation
        // provider this composition selected, and the layout stamp says which
        // object layout it points to.
        if (config->aggregate.struct_size !=
                REFRAIN_SERVICES_SIM_SIM_AGGREGATE_SIZE ||
            config->aggregate.aggregate == nullptr ||
            config->aggregate.layout != aggregate_layout_sim_world) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_STORAGE_UNAVAILABLE;
        }
        provider->world =
            static_cast<refrain::sim::world *>(config->aggregate.aggregate);
        return REFRAIN_STATUS_OK;
    }

    static auto close_world(void *self) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto flushed{provider->world->flush()};
        // The borrow ends here: the aggregate belongs to the simulation
        // provider, which closes it after this call.
        provider->world = nullptr;
        provider->sections.clear();
        provider->resident_cache.clear();
        provider->unticketed_cache.clear();
        provider->snapshot_bytes.clear();
        provider->snapshot_entries.clear();
        {
            const std::lock_guard lock{provider->snapshot_mutex};
            provider->captured_snapshots.clear();
            provider->captured_entries.clear();
            provider->encoded_snapshot_bytes.clear();
        }
        return flushed ? REFRAIN_STATUS_OK : world_failure(flushed.error());
    }

    static auto chunk_at(void *self, const refrain_core_chunk_pos *pos,
                         refrain_core_chunk_view *out) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        const refrain::sim::chunk_pos key{pos->x, pos->z};
        auto ensured{provider->world->ensure_chunk(key)};
        if (!ensured) {
            return world_failure(ensured.error());
        }
        const auto *chunk{*ensured};
        provider->sections.clear();
        provider->sections.reserve(chunk->sections.size());
        for (const auto &section : chunk->sections) {
            auto &view{provider->sections.emplace_back()};
            view.struct_size = REFRAIN_CORE_CHUNK_SECTION_VIEW_SIZE;
            view.section_y = section.y;
            view.block_count =
                section.uniform ? static_cast<std::uint16_t>(
                                      section.value == refrain::sim::air_block
                                          ? 0
                                          : refrain::world::section_volume)
                                : section.base.block_count;
            view.bits_per_entry = 0;
            view.flags = 0;
            view.block_entities =
                refrain_core_slice_block_pos{.data = nullptr, .len = 0};
        }
        out->struct_size = REFRAIN_CORE_CHUNK_VIEW_SIZE;
        out->pos = *pos;
        out->pos.struct_size = REFRAIN_CORE_CHUNK_POS_SIZE;
        out->status =
            static_cast<refrain_core_chunk_status>(chunk->storage.status);
        out->section_count =
            static_cast<std::uint32_t>(provider->sections.size());
        out->sections = refrain_core_slice_chunk_section_view{
            .data = provider->sections.data(),
            .len = provider->sections.size(),
        };
        return REFRAIN_STATUS_OK;
    }

    static auto block_at(void *self, const refrain_core_block_pos *pos)
        -> std::uint32_t {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr ||
            provider->world == nullptr) {
            return refrain::sim::air_block;
        }
        return provider->world->block_at(refrain::sim::block_pos{
            pos->x, static_cast<std::int16_t>(pos->y), pos->z});
    }

    static auto height_at(void *self, const refrain_core_block_pos *pos)
        -> std::int32_t {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr ||
            provider->world == nullptr) {
            return -1;
        }
        for (std::int32_t y{world_limit}; y >= -world_limit; --y) {
            const auto block{provider->world->block_at(refrain::sim::block_pos{
                pos->x, static_cast<std::int16_t>(y), pos->z})};
            if (provider->world->block_solid(block)) {
                return y;
            }
        }
        return -1;
    }

    static auto is_chunk_loaded(void *self, const refrain_core_chunk_pos *pos)
        -> std::uint8_t {
        auto *provider{static_cast<world_provider *>(self)};
        return provider != nullptr && pos != nullptr &&
                       provider->world != nullptr &&
                       provider->world->find_chunk(
                           refrain::sim::chunk_pos{pos->x, pos->z}) != nullptr
                   ? 1
                   : 0;
    }

    static auto apply_block_changes(void *self,
                                    refrain_core_slice_block_change changes,
                                    std::uint32_t *out_value)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out_value == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        std::vector<refrain::sim::block_change> batch{};
        batch.reserve(static_cast<std::size_t>(changes.len));
        for (std::uint64_t index{0}; index < changes.len; ++index) {
            const auto &change{changes.data[index]};
            batch.push_back(refrain::sim::block_change{
                .pos =
                    refrain::sim::block_pos{
                        change.pos.x, static_cast<std::int16_t>(change.pos.y),
                        change.pos.z},
                .old_state = change.old_state,
                .new_state = change.new_state});
        }
        auto applied{provider->world->set_blocks(batch)};
        if (!applied) {
            return world_failure(applied.error());
        }
        *out_value = static_cast<std::uint32_t>(*applied);
        return REFRAIN_STATUS_OK;
    }

    static auto world_tick(void *self) -> std::int64_t {
        auto *provider{static_cast<world_provider *>(self)};
        return provider != nullptr && provider->world != nullptr
                   ? provider->world->ticks()
                   : 0;
    }

    static auto level(void *self, refrain_services_world_level_projection *out)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto projected{provider->world->store().project_level()};
        if (!projected) {
            return world_failure(projected.error());
        }
        const auto &record{projected->level};
        // Keep the borrowed string in the provider so the pointer outlives the
        // call; the projection is a read and the buffer is reused next time.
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

    static auto zstd_level(void *self) -> std::int32_t {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            // The consumer reads the level only from an open world; an
            // unopened store reports the format default it would start with.
            return refrain::world::rwf::default_zstd_level;
        }
        return provider->world->store().zstd_level();
    }

    static auto set_zstd_level(void *self, std::int32_t level)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto configured{provider->world->store().set_zstd_level(level)};
        return configured ? REFRAIN_STATUS_OK
                          : world_failure(configured.error());
    }

    static auto
    set_zstd_policy(void *self,
                    const refrain_services_world_zstd_policy *policy)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || policy == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        if (policy->struct_size != REFRAIN_SERVICES_WORLD_ZSTD_POLICY_SIZE) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
        }
        auto configured{
            provider->world->set_zstd_policy(refrain::sim::zstd_policy{
                .near_level = policy->near_level,
                .mid_level = policy->mid_level,
                .far_level = policy->far_level,
                .near_radius = policy->near_radius,
                .mid_radius = policy->mid_radius,
            })};
        return configured ? REFRAIN_STATUS_OK
                          : world_failure(configured.error());
    }

    static auto loaded_chunks(void *self) -> std::uint64_t {
        auto *provider{static_cast<world_provider *>(self)};
        return provider != nullptr && provider->world != nullptr
                   ? static_cast<std::uint64_t>(
                         provider->world->loaded_chunks())
                   : 0;
    }

    static auto column_loaded(void *self, const refrain_core_chunk_pos *pos)
        -> std::uint8_t {
        auto *provider{static_cast<world_provider *>(self)};
        return provider != nullptr && pos != nullptr &&
                       provider->world != nullptr &&
                       provider->world->find_chunk(
                           refrain::sim::chunk_pos{pos->x, pos->z}) != nullptr
                   ? 1
                   : 0;
    }

    static auto chunk_stored(void *self, const refrain_core_chunk_pos *pos)
        -> std::uint8_t {
        auto *provider{static_cast<world_provider *>(self)};
        return provider != nullptr && pos != nullptr &&
                       provider->world != nullptr &&
                       provider->world->store().contains(
                           refrain::world::chunk_pos{pos->x, pos->z})
                   ? 1
                   : 0;
    }

    static auto add_ticket(void *self, const refrain_core_chunk_pos *pos,
                           refrain_services_world_ticket_kind kind)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto added{provider->world->add_ticket(
            refrain::sim::chunk_pos{pos->x, pos->z},
            static_cast<refrain::sim::ticket_kind>(kind))};
        return added ? REFRAIN_STATUS_OK : world_failure(added.error());
    }

    static auto ticket_count(void *self, const refrain_core_chunk_pos *pos)
        -> std::uint32_t {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr ||
            provider->world == nullptr) {
            return 0;
        }
        return provider->world->ticket_count(
            refrain::sim::chunk_pos{pos->x, pos->z});
    }

    static auto hold_ticket(void *self, const refrain_core_chunk_pos *pos,
                            refrain_services_world_ticket_kind kind)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto held{provider->world->hold_ticket(
            refrain::sim::chunk_pos{pos->x, pos->z},
            static_cast<refrain::sim::ticket_kind>(kind))};
        return held ? REFRAIN_STATUS_OK : world_failure(held.error());
    }

    static auto remove_ticket(void *self, const refrain_core_chunk_pos *pos)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto removed{provider->world->remove_ticket(
            refrain::sim::chunk_pos{pos->x, pos->z})};
        return removed ? REFRAIN_STATUS_OK : world_failure(removed.error());
    }

    static auto unload_chunks(void *self,
                              refrain_core_slice_chunk_pos positions,
                              std::uint8_t commit) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr ||
            (positions.data == nullptr && positions.len != 0)) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        std::vector<refrain::sim::chunk_pos> batch{};
        batch.reserve(static_cast<std::size_t>(positions.len));
        for (std::uint64_t index{0}; index < positions.len; ++index) {
            batch.push_back(refrain::sim::chunk_pos{positions.data[index].x,
                                                    positions.data[index].z});
        }
        auto unloaded{provider->world->unload_chunks(batch, commit != 0)};
        return unloaded ? REFRAIN_STATUS_OK : world_failure(unloaded.error());
    }

    static auto resident_count(void *self) -> std::uint64_t {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return 0;
        }
        provider->resident_cache = provider->world->chunk_positions();
        return static_cast<std::uint64_t>(provider->resident_cache.size());
    }

    static auto resident_at(void *self, std::uint64_t index,
                            refrain_core_chunk_pos *pos) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        if (index >= provider->resident_cache.size()) {
            provider->resident_cache = provider->world->chunk_positions();
        }
        if (index >= provider->resident_cache.size()) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OUT_OF_BOUNDS;
        }
        const auto &column{provider->resident_cache[index]};
        pos->x = column.x;
        pos->z = column.z;
        return REFRAIN_STATUS_OK;
    }

    static auto unticketed_count(void *self) -> std::uint64_t {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return 0;
        }
        provider->unticketed_cache = provider->world->unticketed_chunks();
        return static_cast<std::uint64_t>(provider->unticketed_cache.size());
    }

    static auto unticketed_at(void *self, std::uint64_t index,
                              refrain_services_world_resident_column *column)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || column == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        if (index >= provider->unticketed_cache.size()) {
            provider->unticketed_cache = provider->world->unticketed_chunks();
        }
        if (index >= provider->unticketed_cache.size()) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OUT_OF_BOUNDS;
        }
        const auto &entry{provider->unticketed_cache[index]};
        column->struct_size = REFRAIN_SERVICES_WORLD_RESIDENT_COLUMN_SIZE;
        column->pos.struct_size = REFRAIN_CORE_CHUNK_POS_SIZE;
        column->pos.x = entry.pos.x;
        column->pos.z = entry.pos.z;
        column->dirty = entry.dirty ? 1 : 0;
        return REFRAIN_STATUS_OK;
    }

    static auto chunk_payload(void *self, const refrain_core_chunk_pos *pos,
                              refrain_services_world_chunk_payload *out)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        const refrain::sim::chunk_pos key{pos->x, pos->z};
        auto loaded{provider->world->loaded_chunk_record_at(key)};
        if (!loaded) {
            return loaded.error().code == refrain::error_code::not_found
                       ? REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED
                       : world_failure(loaded.error());
        }
        if (!loaded->has_value()) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto encoded{refrain::world::encode_chunk(
            (*loaded)->chunk, nullptr, true,
            refrain::world::chunk_palette_mode::inline_keys)};
        if (!encoded) {
            return world_failure(encoded.error());
        }
        provider->chunk_payload_bytes = std::move(*encoded);
        out->pos.struct_size = REFRAIN_CORE_CHUNK_POS_SIZE;
        out->pos.x = key.x;
        out->pos.z = key.z;
        out->revision = (*loaded)->revision;
        out->dirty = (*loaded)->dirty ? 1 : 0;
        out->payload = abi::to_bytes(std::span<const std::uint8_t>{
            reinterpret_cast<const std::uint8_t *>(
                provider->chunk_payload_bytes.data()),
            provider->chunk_payload_bytes.size()});
        return REFRAIN_STATUS_OK;
    }

    static auto chunk_insert(void *self, const refrain_core_chunk_pos *pos,
                             refrain_bytes payload) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        const auto bytes{abi::to_span(payload)};
        auto decoded{refrain::world::decode_chunk(std::span<const std::byte>{
            reinterpret_cast<const std::byte *>(bytes.data()), bytes.size()})};
        if (!decoded) {
            return world_failure(decoded.error());
        }
        auto inserted{provider->world->insert_chunk(
            refrain::sim::chunk_pos{pos->x, pos->z}, std::move(*decoded))};
        if (!inserted) {
            return world_failure(inserted.error());
        }
        return REFRAIN_STATUS_OK;
    }

    static auto chunk_revision(void *self, const refrain_core_chunk_pos *pos,
                               std::uint64_t *out_value) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr || out_value == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto loaded{provider->world->ensure_chunk({pos->x, pos->z})};
        if (!loaded) {
            return world_failure(loaded.error());
        }
        *out_value = (*loaded)->revision;
        return REFRAIN_STATUS_OK;
    }

    static auto chunk_dirty(void *self, const refrain_core_chunk_pos *pos,
                            std::uint8_t *out_value) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr || out_value == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto loaded{provider->world->ensure_chunk({pos->x, pos->z})};
        if (!loaded) {
            return world_failure(loaded.error());
        }
        *out_value = (*loaded)->dirty ? 1 : 0;
        return REFRAIN_STATUS_OK;
    }

    static auto clock_state(void *self, refrain_services_world_clock_state *out)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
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

    static auto set_clock_ticks(void *self, std::int64_t ticks)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        provider->world->clock().set_total_ticks(ticks);
        return REFRAIN_STATUS_OK;
    }

    static auto add_clock_ticks(void *self, std::int64_t ticks)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        provider->world->clock().add_total_ticks(ticks);
        return REFRAIN_STATUS_OK;
    }

    static auto set_clock_paused(void *self, std::uint8_t paused)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        provider->world->clock().set_paused(paused != 0);
        return REFRAIN_STATUS_OK;
    }

    static auto set_weather(void *self, std::uint8_t raining,
                            std::uint8_t thundering, std::int32_t clear_time,
                            std::int32_t rain_duration,
                            std::int32_t thunder_duration) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        provider->world->clock().set_weather(raining != 0, thundering != 0,
                                             clear_time, rain_duration,
                                             thunder_duration);
        return REFRAIN_STATUS_OK;
    }

    static auto block_key(void *self, std::uint32_t state) -> refrain_str {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return abi::to_borrowed(std::string_view{});
        }
        return abi::to_borrowed(provider->world->registry().key(state));
    }

    static auto intern_block(void *self, refrain_str key,
                             std::uint32_t *out_value) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out_value == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        *out_value = provider->world->registry().intern(abi::to_string(key));
        return REFRAIN_STATUS_OK;
    }

    static auto block_state_count(void *self) -> std::uint32_t {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return 0;
        }
        return static_cast<std::uint32_t>(provider->world->registry().size());
    }

    static auto snapshot_pending(void *self,
                                 refrain_services_world_snapshot_batch *out)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto pending{provider->world->snapshot_pending()};
        provider->snapshot_bytes.clear();
        provider->snapshot_entries.clear();
        provider->snapshot_bytes.reserve(pending.size());
        provider->snapshot_entries.reserve(pending.size());
        for (const auto &entry : pending) {
            auto encoded{provider->world->encode_snapshot(entry)};
            if (!encoded) {
                return world_failure(encoded.error());
            }
            auto bytes{refrain::world::encode_chunk(
                encoded->chunk, nullptr, true,
                refrain::world::chunk_palette_mode::inline_keys)};
            if (!bytes) {
                return world_failure(bytes.error());
            }
            provider->snapshot_bytes.push_back(std::move(*bytes));
            auto &payload{provider->snapshot_entries.emplace_back()};
            payload.struct_size = REFRAIN_SERVICES_WORLD_SNAPSHOT_PAYLOAD_SIZE;
            payload.pos.struct_size = REFRAIN_CORE_CHUNK_POS_SIZE;
            payload.pos.x = encoded->pos.x;
            payload.pos.z = encoded->pos.z;
            payload.revision = encoded->revision;
            payload.zstd_level = encoded->level;
            payload.payload = abi::to_bytes(std::span<const std::uint8_t>{
                reinterpret_cast<const std::uint8_t *>(
                    provider->snapshot_bytes.back().data()),
                provider->snapshot_bytes.back().size()});
        }
        out->struct_size = REFRAIN_SERVICES_WORLD_SNAPSHOT_BATCH_SIZE;
        out->entries.data = provider->snapshot_entries.data();
        out->entries.len = provider->snapshot_entries.size();
        return REFRAIN_STATUS_OK;
    }

    static auto mark_clean(void *self,
                           refrain_services_world_slice_snapshot_ack entries)
        -> void {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr ||
            (entries.data == nullptr && entries.len != 0)) {
            return;
        }
        std::vector<refrain::sim::snapshot_entry> acks{};
        acks.reserve(static_cast<std::size_t>(entries.len));
        for (std::uint64_t index{0}; index < entries.len; ++index) {
            const auto &entry{entries.data[index]};
            acks.push_back(refrain::sim::snapshot_entry{
                .pos = refrain::sim::chunk_pos{entry.pos.x, entry.pos.z},
                .revision = entry.revision,
            });
        }
        provider->world->mark_clean(acks);
    }

    static auto compact_stores(void *self,
                               refrain_services_world_world_compact *out)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto compacted{provider->world->compact_stores()};
        if (!compacted) {
            return world_failure(compacted.error());
        }
        const auto fill = [](const refrain::world::object_store_stats &from,
                             refrain_services_world_object_store_stats &to) {
            to.struct_size = REFRAIN_SERVICES_WORLD_OBJECT_STORE_STATS_SIZE;
            to.objects = from.objects;
            to.segments = from.segments;
            to.live_bytes = from.live_bytes;
            to.garbage_bytes = from.garbage_bytes;
        };
        fill(compacted->objects, out->objects);
        fill(compacted->blobs, out->blobs);
        out->repaired = compacted->repaired ? 1 : 0;
        return REFRAIN_STATUS_OK;
    }

    static auto compact_regions(void *self, std::uint64_t min_bytes,
                                std::uint32_t min_percent,
                                std::uint64_t *out_value) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out_value == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto compacted{provider->world->compact_regions(
            min_bytes, static_cast<unsigned>(min_percent))};
        if (!compacted) {
            return world_failure(compacted.error());
        }
        *out_value = static_cast<std::uint64_t>(*compacted);
        return REFRAIN_STATUS_OK;
    }

    static auto
    rebuild_palette(void *self, std::uint32_t threads,
                    refrain_services_world_palette_maintenance_report *out)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto rebuilt{provider->world->rebuild_palette_in_place(
            threads, provider->world->store().zstd_level())};
        if (!rebuilt) {
            return world_failure(rebuilt.error());
        }
        out->struct_size =
            REFRAIN_SERVICES_WORLD_PALETTE_MAINTENANCE_REPORT_SIZE;
        out->entries_before = rebuilt->entries_before;
        out->entries_after = rebuilt->entries_after;
        out->chunks = rebuilt->chunks;
        out->regions = rebuilt->regions;
        out->bytes_before = rebuilt->bytes_before;
        out->bytes_after = rebuilt->bytes_after;
        out->recovered = rebuilt->recovered ? 1 : 0;
        return REFRAIN_STATUS_OK;
    }

    static auto read_gameplay(void *self,
                              refrain_services_world_gameplay_settings *out)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto settings{provider->world->store().read_gameplay()};
        if (!settings) {
            return world_failure(settings.error());
        }
        out->struct_size = REFRAIN_SERVICES_WORLD_GAMEPLAY_SETTINGS_SIZE;
        out->game_mode = settings->game_mode;
        out->hardcore = settings->hardcore ? 1 : 0;
        out->difficulty = settings->difficulty;
        out->difficulty_locked = settings->difficulty_locked ? 1 : 0;
        return REFRAIN_STATUS_OK;
    }

    static auto
    write_gameplay(void *self,
                   const refrain_services_world_gameplay_settings *settings)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || settings == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        if (settings->struct_size !=
            REFRAIN_SERVICES_WORLD_GAMEPLAY_SETTINGS_SIZE) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
        }
        auto written{provider->world->store().write_gameplay(
            refrain::world::gameplay_settings{
                .game_mode = settings->game_mode,
                .hardcore = settings->hardcore != 0,
                .difficulty = settings->difficulty,
                .difficulty_locked = settings->difficulty_locked != 0,
            })};
        return written ? REFRAIN_STATUS_OK : world_failure(written.error());
    }

    static auto seed(void *self, std::uint64_t value) -> void {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider != nullptr && provider->world != nullptr) {
            provider->world->seed(value);
        }
    }

    static auto set_item_table(void *self,
                               refrain_services_world_slice_item_rule entries)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        if (entries.data == nullptr && entries.len != 0) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
        }
        refrain::sim::item_table table{};
        for (std::uint64_t index{0}; index < entries.len; ++index) {
            const auto &rule{entries.data[index]};
            if (rule.struct_size != REFRAIN_SERVICES_WORLD_ITEM_RULE_SIZE) {
                return REFRAIN_SERVICES_WORLD_WORLD_ERROR_INTERNAL;
            }
            table.insert(abi::to_string(rule.name),
                         refrain::sim::item_definition{
                             .max_stack_size = rule.max_stack_size,
                             .max_damage = rule.max_damage,
                         });
        }
        provider->world->set_item_table(std::move(table));
        return REFRAIN_STATUS_OK;
    }

    static auto spawn_resolution_pending(void *self, std::uint8_t *out_value)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out_value == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto pending{provider->world->store().spawn_resolution_pending()};
        if (!pending) {
            return world_failure(pending.error());
        }
        *out_value = *pending ? 1 : 0;
        return REFRAIN_STATUS_OK;
    }

    static auto set_spawn_resolution_pending(void *self, std::uint8_t pending)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto marked{provider->world->store().set_spawn_resolution_pending(
            pending != 0)};
        return marked ? REFRAIN_STATUS_OK : world_failure(marked.error());
    }

    static auto stored_spawn_free(void *self, const refrain_core_block_pos *pos,
                                  refrain_services_world_spawn_check *out)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || pos == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        out->struct_size = REFRAIN_SERVICES_WORLD_SPAWN_CHECK_SIZE;
        out->stored = 0;
        out->free = 0;
        if (pos->y < std::numeric_limits<std::int16_t>::min() ||
            pos->y > std::numeric_limits<std::int16_t>::max()) {
            const refrain::world::chunk_pos column{chunk_of(pos->x),
                                                   chunk_of(pos->z)};
            out->stored = provider->world->store().contains(column) ? 1 : 0;
            return REFRAIN_STATUS_OK;
        }
        auto free{provider->world->stored_spawn_free(refrain::sim::block_pos{
            pos->x, static_cast<std::int16_t>(pos->y), pos->z})};
        if (!free) {
            return world_failure(free.error());
        }
        if (free->has_value()) {
            out->stored = 1;
            out->free = **free ? 1 : 0;
        }
        return REFRAIN_STATUS_OK;
    }

    static auto locate_surface_spawn(void *self,
                                     const refrain_core_chunk_pos *center,
                                     std::int32_t chunk_radius,
                                     refrain_services_world_surface_spawn *out)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || center == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto located{provider->world->locate_surface_spawn(
            refrain::sim::chunk_pos{center->x, center->z}, chunk_radius)};
        if (!located) {
            return world_failure(located.error());
        }
        out->struct_size = REFRAIN_SERVICES_WORLD_SURFACE_SPAWN_SIZE;
        out->found = 0;
        out->x = 0;
        out->y = 0;
        out->z = 0;
        if (located->has_value()) {
            out->found = 1;
            out->x = (**located).x;
            out->y = (**located).y;
            out->z = (**located).z;
        }
        return REFRAIN_STATUS_OK;
    }

    static auto write_spawn(void *self, std::int32_t x, std::int32_t y,
                            std::int32_t z) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto written{provider->world->store().write_spawn(x, y, z)};
        return written ? REFRAIN_STATUS_OK : world_failure(written.error());
    }

    static auto write_resolved_spawn(void *self, std::int32_t x, std::int32_t y,
                                     std::int32_t z) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto written{provider->world->store().write_resolved_spawn(x, y, z)};
        return written ? REFRAIN_STATUS_OK : world_failure(written.error());
    }

    static auto
    snapshot_capture(void *self,
                     refrain_services_world_snapshot_capture_batch *out)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto pending{provider->world->snapshot_pending()};
        const std::lock_guard lock{provider->snapshot_mutex};
        provider->captured_entries.clear();
        provider->captured_entries.reserve(pending.size());
        for (auto &entry : pending) {
            auto token{provider->next_snapshot_token++};
            if (token == 0) {
                token = provider->next_snapshot_token++;
            }
            const auto pos{entry.pos};
            const auto revision{entry.revision};
            const auto level{entry.level};
            provider->captured_snapshots.insert_or_assign(token,
                                                          std::move(entry));
            auto &descriptor{provider->captured_entries.emplace_back()};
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
        out->entries.data = provider->captured_entries.data();
        out->entries.len = provider->captured_entries.size();
        return REFRAIN_STATUS_OK;
    }

    static auto snapshot_encode(void *self, std::uint64_t token,
                                refrain_services_world_snapshot_encoded *out)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || out == nullptr ||
            provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        std::optional<refrain::sim::pending_snapshot> captured{};
        {
            const std::lock_guard lock{provider->snapshot_mutex};
            const auto found{provider->captured_snapshots.find(token)};
            if (found == provider->captured_snapshots.end()) {
                return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
            }
            captured = std::move(found->second);
            provider->captured_snapshots.erase(found);
        }
        auto encoded{provider->world->encode_snapshot(*captured)};
        if (!encoded) {
            return world_failure(encoded.error());
        }
        auto bytes{refrain::world::encode_chunk(
            encoded->chunk, nullptr, true,
            refrain::world::chunk_palette_mode::inline_keys)};
        if (!bytes) {
            return world_failure(bytes.error());
        }
        const std::lock_guard lock{provider->snapshot_mutex};
        provider->encoded_snapshot_bytes.assign(
            reinterpret_cast<const std::uint8_t *>(bytes->data()),
            reinterpret_cast<const std::uint8_t *>(bytes->data()) +
                bytes->size());
        out->struct_size = REFRAIN_SERVICES_WORLD_SNAPSHOT_ENCODED_SIZE;
        out->payload = abi::to_bytes(std::span<const std::uint8_t>{
            provider->encoded_snapshot_bytes.data(),
            provider->encoded_snapshot_bytes.size()});
        return REFRAIN_STATUS_OK;
    }

    static auto snapshot_release(void *self, std::uint64_t token) -> void {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr) {
            return;
        }
        const std::lock_guard lock{provider->snapshot_mutex};
        provider->captured_snapshots.erase(token);
    }

    static auto store_clock_state(void *self) -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        auto stored{provider->world->store_clock_state()};
        return stored ? REFRAIN_STATUS_OK : world_failure(stored.error());
    }

    static auto set_block_light_table(void *self, refrain_bytes payload)
        -> refrain_status {
        auto *provider{static_cast<world_provider *>(self)};
        if (provider == nullptr || provider->world == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_CHUNK_NOT_LOADED;
        }
        const auto bytes{abi::to_span(payload)};
        auto parsed{refrain::sim::block_light_table::deserialize(
            std::span<const std::byte>{
                reinterpret_cast<const std::byte *>(bytes.data()),
                bytes.size()})};
        if (!parsed) {
            return world_failure(parsed.error());
        }
        provider->world->set_block_light_table(std::move(*parsed));
        return REFRAIN_STATUS_OK;
    }

    /// What this provider declares: its world state is the runtime's own
    /// aggregate, so the direct path and the contract path observe one object.
    static auto capabilities(void *self,
                             refrain_services_world_world_capabilities *out)
        -> refrain_status {
        if (self == nullptr || out == nullptr) {
            return REFRAIN_SERVICES_WORLD_WORLD_ERROR_OPEN_FAILED;
        }
        refrain::contracts::init_struct(*out);
        out->in_process_world = 1;
        return REFRAIN_STATUS_OK;
    }

    static constexpr std::int32_t world_limit{refrain::world::max_section_y *
                                                  refrain::world::section_edge +
                                              refrain::world::section_edge - 1};
};

auto world_vtable() -> const refrain_services_world_vtable & {
    static const refrain_services_world_vtable table{
        .struct_size = REFRAIN_SERVICES_WORLD_VTABLE_SIZE,
        .abi_major = REFRAIN_SERVICES_WORLD_ABI_MAJOR,
        .abi_minor = REFRAIN_SERVICES_WORLD_ABI_MINOR,
        .abi_patch = REFRAIN_SERVICES_WORLD_ABI_PATCH,
        .capabilities = &world_provider::capabilities,
        .open_world = &world_provider::open_world,
        .close_world = &world_provider::close_world,
        .chunk_at = &world_provider::chunk_at,
        .block_at = &world_provider::block_at,
        .height_at = &world_provider::height_at,
        .is_chunk_loaded = &world_provider::is_chunk_loaded,
        .apply_block_changes = &world_provider::apply_block_changes,
        .world_tick = &world_provider::world_tick,
        .level = &world_provider::level,
        .zstd_level = &world_provider::zstd_level,
        .set_zstd_level = &world_provider::set_zstd_level,
        .set_zstd_policy = &world_provider::set_zstd_policy,
        .loaded_chunks = &world_provider::loaded_chunks,
        .column_loaded = &world_provider::column_loaded,
        .chunk_stored = &world_provider::chunk_stored,
        .add_ticket = &world_provider::add_ticket,
        .ticket_count = &world_provider::ticket_count,
        .hold_ticket = &world_provider::hold_ticket,
        .remove_ticket = &world_provider::remove_ticket,
        .unload_chunks = &world_provider::unload_chunks,
        .resident_count = &world_provider::resident_count,
        .resident_at = &world_provider::resident_at,
        .unticketed_count = &world_provider::unticketed_count,
        .unticketed_at = &world_provider::unticketed_at,
        .chunk_payload = &world_provider::chunk_payload,
        .chunk_insert = &world_provider::chunk_insert,
        .block_key = &world_provider::block_key,
        .intern_block = &world_provider::intern_block,
        .block_state_count = &world_provider::block_state_count,
        .snapshot_pending = &world_provider::snapshot_pending,
        .mark_clean = &world_provider::mark_clean,
        .compact_stores = &world_provider::compact_stores,
        .compact_regions = &world_provider::compact_regions,
        .rebuild_palette = &world_provider::rebuild_palette,
        .read_gameplay = &world_provider::read_gameplay,
        .write_gameplay = &world_provider::write_gameplay,
        .seed = &world_provider::seed,
        .set_item_table = &world_provider::set_item_table,
        .spawn_resolution_pending = &world_provider::spawn_resolution_pending,
        .set_spawn_resolution_pending =
            &world_provider::set_spawn_resolution_pending,
        .stored_spawn_free = &world_provider::stored_spawn_free,
        .locate_surface_spawn = &world_provider::locate_surface_spawn,
        .write_spawn = &world_provider::write_spawn,
        .write_resolved_spawn = &world_provider::write_resolved_spawn,
        .chunk_revision = &world_provider::chunk_revision,
        .snapshot_capture = &world_provider::snapshot_capture,
        .snapshot_encode = &world_provider::snapshot_encode,
        .snapshot_release = &world_provider::snapshot_release,
        .store_clock_state = &world_provider::store_clock_state,
        .set_block_light_table = &world_provider::set_block_light_table,
        .chunk_dirty = &world_provider::chunk_dirty,
        .clock_state = &world_provider::clock_state,
        .set_clock_ticks = &world_provider::set_clock_ticks,
        .add_clock_ticks = &world_provider::add_clock_ticks,
        .set_clock_paused = &world_provider::set_clock_paused,
        .set_weather = &world_provider::set_weather,
    };
    return table;
}

auto make_world_vanilla(refrain::mod::host &host) -> refrain::status {
    static std::unique_ptr<world_provider> provider{};
    provider = std::make_unique<world_provider>();
    const refrain::mod::provider_api api{
        .vtable = &world_vtable(),
        .self = provider.get(),
        .abi_major = REFRAIN_SERVICES_WORLD_ABI_MAJOR,
    };
    auto status{host.register_provider("refrain:world", api, "1.0.0")};
    if (!status) {
        provider.reset();
        return status;
    }
    return refrain::status_ok();
}

} // namespace

REFR_MOD_STATIC("refrain.world.vanilla", "1.0.0", 1, make_world_vanilla);
