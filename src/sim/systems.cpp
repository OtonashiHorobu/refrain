// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include "systems.hpp"

#include <refrain/sim/world.hpp>

#include <array>

namespace refrain::sim::detail {

namespace {

void run_player(world &level, entity_store &store) {
    run_player_system(level, store);
}

void run_point_physics(world &level, entity_store & /*store*/) {
    level.tick_entities();
}

constexpr std::array<system_stage, 2> stages{{
    {
        .name = "player/movement+survival",
        .phase = system_phase::player,
        .reads = mask_of<component::identity, component::transform,
                         component::rotation, component::movement,
                         component::survival, component::inventory,
                         component::game_mode_state, component::session_link,
                         component::player_entity>(),
        .writes = mask_of<component::transform, component::rotation,
                          component::movement, component::survival,
                          component::inventory, component::game_mode_state>(),
        .run = &run_player,
    },
    {
        .name = "entity/point-physics",
        .phase = system_phase::point_physics,
        .reads = mask_of<component::point_physics, component::transform,
                         component::movement>(),
        .writes = mask_of<component::transform, component::movement>(),
        .run = &run_point_physics,
    },
}};

} // namespace

auto system_stages() noexcept -> std::span<const system_stage> {
    return stages;
}

void entity_store::run_systems(world &owner) {
    for (const auto &stage : stages) {
        stage.run(owner, *this);
    }
}

} // namespace refrain::sim::detail
