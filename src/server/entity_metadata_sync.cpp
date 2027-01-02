// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/entity_metadata_sync.hpp>

#include "entity_packet.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace refrain::server {
namespace {

[[nodiscard]] auto encode_spawn(const projected_entity &entity)
    -> std::vector<std::byte> {
    return encode_add_entity_body(
        static_cast<std::int32_t>(entity.entity_id), entity.uuid,
        entity.type_id, entity.x, entity.y, entity.z, angle_byte(entity.pitch),
        angle_byte(entity.yaw), angle_byte(entity.yaw));
}

[[nodiscard]] auto encode_failure(std::uint64_t connection,
                                  std::string_view what) -> status {
    return std::unexpected{
        make_error(error_code::unknown,
                   "failed to encode entity " + std::string{what} +
                       " for connection " + std::to_string(connection))};
}

} // namespace

entity_metadata_sync::entity_metadata_sync(play_gateway &gateway,
                                           const entity_type_table &types,
                                           std::int32_t tracking_chunks,
                                           entity_broadcaster::budgets limits)
    : gateway_(&gateway), types_(&types), tracking_chunks_(tracking_chunks),
      limits_(limits.clamped()), index_(tracking_chunks) {}

auto entity_metadata_sync::flush_viewer(std::uint64_t connection) -> status {
    if (pending_removals_.empty() && pending_packets_.empty()) {
        return status_ok();
    }
    if (!pending_removals_.empty()) {
        const auto reserved{pending_removals_.size() * sizeof(std::uint32_t)};
        const auto body{encode_remove_entities_body(pending_removals_)};
        if (body.empty()) {
            return encode_failure(connection, "removal");
        }
        gateway_->send_raw(connection, body);
        if (body.size() > reserved) {
            bytes_planned_ += body.size() - reserved;
        }
    }
    for (const auto &packet : pending_packets_) {
        gateway_->send_raw(connection, packet);
    }
    pending_removals_.clear();
    pending_packets_.clear();
    return status_ok();
}

auto entity_metadata_sync::sync_viewer(
    const viewer_snapshot &viewer, std::span<const projected_entity> projected,
    std::string_view world) -> status {
    pending_removals_.clear();
    pending_packets_.clear();
    auto &state{viewers_[viewer.connection]};
    const visibility_query query{
        .world = viewer.world,
        .x = viewer.x,
        .z = viewer.z,
        .view_distance = viewer.view_distance,
    };

    if (state.stage == pass_stage::scanning) {
        bool stopped{false};
        while (pair_work_ < limits_.max_visibility_pairs_per_tick &&
               spawn_work_ < limits_.max_spawns_per_tick &&
               bytes_planned_ < limits_.max_info_bytes_per_tick) {
            std::size_t start_position{0};
            if (state.scan_after.has_value()) {
                const auto next{std::upper_bound(
                    projected.begin(), projected.end(), *state.scan_after,
                    [](std::uint32_t id, const projected_entity &entity) {
                        return id < entity.entity_id;
                    })};
                start_position =
                    static_cast<std::size_t>(next - projected.begin());
            }
            const auto remaining{limits_.max_visibility_pairs_per_tick -
                                 pair_work_};
            const auto complete{index_.candidates_bounded(
                query, start_position, remaining, candidates_)};
            if (candidates_.empty()) {
                state.stage = pass_stage::removing;
                state.remove_after.reset();
                break;
            }
            for (const auto position : candidates_) {
                if (spawn_work_ >= limits_.max_spawns_per_tick ||
                    bytes_planned_ >= limits_.max_info_bytes_per_tick) {
                    stopped = true;
                    break;
                }
                const auto &entity{projected[position]};
                ++pair_work_;
                if (!player_visible(query, world, entity.x, entity.z,
                                    tracking_chunks_)) {
                    state.scan_after = entity.entity_id;
                    continue;
                }
                const auto found{state.sent.find(entity.entity_id)};
                if (found == state.sent.end()) {
                    const auto spawn{encode_spawn(entity)};
                    const auto metadata{encode_set_entity_data_body(
                        entity.entity_id, entity.metadata)};
                    if (spawn.empty() || metadata.empty()) {
                        return encode_failure(viewer.connection, "spawn");
                    }
                    const auto bytes{spawn.size() + metadata.size()};
                    if (bytes_planned_ > 0 &&
                        bytes_planned_ + bytes >
                            limits_.max_info_bytes_per_tick) {
                        stopped = true;
                        break;
                    }
                    bytes_planned_ += bytes;
                    pending_packets_.push_back(spawn);
                    pending_packets_.push_back(metadata);
                    state.sent.emplace(
                        entity.entity_id,
                        sent_entity{.entity = entity, .pass = state.pass});
                    ++spawn_work_;
                    state.scan_after = entity.entity_id;
                    continue;
                }
                const auto changed{changed_metadata(
                    found->second.entity.metadata, entity.metadata)};
                if (!changed.values.empty()) {
                    const auto body{
                        encode_set_entity_data_body(entity.entity_id, changed)};
                    if (body.empty()) {
                        return encode_failure(viewer.connection, "metadata");
                    }
                    if (bytes_planned_ > 0 &&
                        bytes_planned_ + body.size() >
                            limits_.max_info_bytes_per_tick) {
                        stopped = true;
                        break;
                    }
                    bytes_planned_ += body.size();
                    pending_packets_.push_back(body);
                }
                found->second.entity = entity;
                found->second.pass = state.pass;
                state.scan_after = entity.entity_id;
            }
            if (stopped) {
                break;
            }
            if (complete) {
                state.stage = pass_stage::removing;
                state.remove_after.reset();
                break;
            }
        }
        if (state.stage == pass_stage::scanning) {
            return flush_viewer(viewer.connection);
        }
    }

    while (pair_work_ < limits_.max_visibility_pairs_per_tick &&
           bytes_planned_ < limits_.max_info_bytes_per_tick) {
        auto it{state.remove_after.has_value()
                    ? state.sent.upper_bound(*state.remove_after)
                    : state.sent.begin()};
        if (it == state.sent.end()) {
            ++state.pass;
            state.stage = pass_stage::scanning;
            state.scan_after.reset();
            state.remove_after.reset();
            break;
        }
        const auto id{it->first};
        if (it->second.pass != state.pass) {
            constexpr auto removal_reservation{sizeof(std::uint32_t)};
            if (bytes_planned_ > 0 && bytes_planned_ + removal_reservation >
                                          limits_.max_info_bytes_per_tick) {
                break;
            }
            bytes_planned_ += removal_reservation;
            pending_removals_.push_back(id);
            state.sent.erase(it);
        }
        ++pair_work_;
        state.remove_after = id;
    }
    return flush_viewer(viewer.connection);
}

auto entity_metadata_sync::tick(const session::play_session &players,
                                std::span<const sim::entity_state> states,
                                std::string_view world) -> status {
    std::vector<projected_entity> projected;
    projected.reserve(states.size());
    for (const auto &state : states) {
        if (state.pinned) {
            continue;
        }
        auto entity{project_entity_metadata(state, *types_)};
        if (!entity) {
            return std::unexpected{std::move(entity.error())};
        }
        if (entity->type == "minecraft:player") {
            continue;
        }
        projected.push_back(std::move(*entity));
    }
    std::sort(projected.begin(), projected.end(),
              [](const projected_entity &left, const projected_entity &right) {
                  return left.entity_id < right.entity_id;
              });
    for (std::size_t index{1}; index < projected.size(); ++index) {
        if (projected[index - 1].entity_id == projected[index].entity_id) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "entity " + std::to_string(projected[index].entity_id) +
                    " appears more than once in the entity snapshot")};
        }
    }

    std::vector<viewer_snapshot> viewers;
    players.for_each([&viewers](const session::player &player) {
        viewers.push_back(viewer_snapshot{
            .connection = player.connection,
            .world = player.world,
            .x = player.x,
            .z = player.z,
            .view_distance = player.view_distance,
        });
    });
    std::sort(viewers.begin(), viewers.end(),
              [](const viewer_snapshot &left, const viewer_snapshot &right) {
                  return left.connection < right.connection;
              });
    for (auto it{viewers_.begin()}; it != viewers_.end();) {
        const auto active_viewer{std::lower_bound(
            viewers.begin(), viewers.end(), it->first,
            [](const viewer_snapshot &viewer, std::uint64_t connection) {
                return viewer.connection < connection;
            })};
        const auto active{active_viewer != viewers.end() &&
                          active_viewer->connection == it->first};
        if (!active) {
            it = viewers_.erase(it);
        } else {
            ++it;
        }
    }

    entities_.clear();
    entities_.reserve(projected.size());
    for (const auto &entity : projected) {
        entities_.push_back(visibility_entity{
            .entity_id = entity.entity_id,
            .world = world,
            .x = entity.x,
            .z = entity.z,
            .view_distance = tracking_chunks_,
        });
    }
    index_.rebuild(entities_);

    pair_work_ = 0;
    spawn_work_ = 0;
    bytes_planned_ = 0;
    pending_removals_.clear();
    pending_packets_.clear();
    if (viewers.empty()) {
        return status_ok();
    }
    auto start_it{std::lower_bound(
        viewers.begin(), viewers.end(), next_viewer_,
        [](const viewer_snapshot &viewer, std::uint64_t connection) {
            return viewer.connection < connection;
        })};
    if (start_it == viewers.end()) {
        start_it = viewers.begin();
    }
    const auto start{static_cast<std::size_t>(start_it - viewers.begin())};
    auto last_processed{start};
    bool processed{false};
    for (std::size_t offset{0}; offset < viewers.size(); ++offset) {
        if (pair_work_ >= limits_.max_visibility_pairs_per_tick ||
            spawn_work_ >= limits_.max_spawns_per_tick ||
            bytes_planned_ >= limits_.max_info_bytes_per_tick) {
            break;
        }
        const auto index{(start + offset) % viewers.size()};
        auto result{sync_viewer(viewers[index], projected, world)};
        if (!result) {
            return std::unexpected{std::move(result.error())};
        }
        processed = true;
        last_processed = index;
    }
    if (processed) {
        next_viewer_ =
            viewers[(last_processed + 1) % viewers.size()].connection;
    }
    return status_ok();
}

void entity_metadata_sync::left(std::uint64_t connection) {
    viewers_.erase(connection);
}

void entity_metadata_sync::respawned(std::uint64_t connection) {
    viewers_.erase(connection);
}

void entity_metadata_sync::reset() noexcept {
    viewers_.clear();
    next_viewer_ = 0;
}

} // namespace refrain::server
