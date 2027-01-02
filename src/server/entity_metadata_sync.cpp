// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/entity_metadata_sync.hpp>

#include "entity_packet.hpp"

#include <refrain/server/player_visibility.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace refrain::server {
namespace {

struct viewer_snapshot {
    std::uint64_t connection{0};
    std::string world{};
    double x{0.0};
    double z{0.0};
    std::int32_t view_distance{10};
};

[[nodiscard]] auto encode_spawn(const projected_entity &entity)
    -> std::vector<std::byte> {
    return encode_add_entity_body(
        static_cast<std::int32_t>(entity.entity_id), entity.uuid,
        entity.type_id, entity.x, entity.y, entity.z, angle_byte(entity.pitch),
        angle_byte(entity.yaw), angle_byte(entity.yaw));
}

} // namespace

entity_metadata_sync::entity_metadata_sync(play_gateway &gateway,
                                           const entity_type_table &types,
                                           std::int32_t tracking_chunks)
    : gateway_(&gateway), types_(&types), tracking_chunks_(tracking_chunks) {}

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
    std::set<std::uint64_t> active;
    for (const auto &viewer : viewers) {
        active.insert(viewer.connection);
    }
    for (auto it{viewers_.begin()}; it != viewers_.end();) {
        if (!active.contains(it->first)) {
            it = viewers_.erase(it);
        } else {
            ++it;
        }
    }

    for (const auto &viewer : viewers) {
        const visibility_query query{
            .world = viewer.world,
            .x = viewer.x,
            .z = viewer.z,
            .view_distance = viewer.view_distance,
        };
        std::map<std::uint32_t, const projected_entity *> visible;
        for (const auto &entity : projected) {
            if (player_visible(query, world, entity.x, entity.z,
                               tracking_chunks_)) {
                visible.emplace(entity.entity_id, &entity);
            }
        }
        auto &state{viewers_[viewer.connection]};

        std::vector<std::uint32_t> removed;
        for (const auto &[id, ignored] : state.sent) {
            static_cast<void>(ignored);
            if (!visible.contains(id)) {
                removed.push_back(id);
            }
        }
        if (!removed.empty()) {
            const auto body{encode_remove_entities_body(removed)};
            if (body.empty()) {
                return std::unexpected{make_error(
                    error_code::unknown,
                    "failed to encode entity removal for connection " +
                        std::to_string(viewer.connection))};
            }
            gateway_->send_raw(viewer.connection, body);
            for (const auto id : removed) {
                state.sent.erase(id);
            }
        }

        for (const auto &[id, entity] : visible) {
            const auto found{state.sent.find(id)};
            if (found == state.sent.end()) {
                const auto spawn{encode_spawn(*entity)};
                const auto metadata{
                    encode_set_entity_data_body(id, entity->metadata)};
                if (spawn.empty() || metadata.empty()) {
                    return std::unexpected{make_error(
                        error_code::unknown,
                        "failed to encode entity spawn for connection " +
                            std::to_string(viewer.connection))};
                }
                gateway_->send_raw(viewer.connection, spawn);
                gateway_->send_raw(viewer.connection, metadata);
                state.sent.emplace(id, *entity);
                continue;
            }
            const auto changed{
                changed_metadata(found->second.metadata, entity->metadata)};
            if (!changed.values.empty()) {
                const auto body{encode_set_entity_data_body(id, changed)};
                if (body.empty()) {
                    return std::unexpected{make_error(
                        error_code::unknown,
                        "failed to encode entity metadata for connection " +
                            std::to_string(viewer.connection))};
                }
                gateway_->send_raw(viewer.connection, body);
            }
            found->second = *entity;
        }
    }
    return status_ok();
}

void entity_metadata_sync::left(std::uint64_t connection) {
    viewers_.erase(connection);
}

void entity_metadata_sync::reset() noexcept { viewers_.clear(); }

} // namespace refrain::server
