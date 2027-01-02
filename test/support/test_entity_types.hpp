// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Synthetic entity-type registry fixture built from in-memory vanilla tables.
//

#pragma once

#include <refrain/data/vanilla.hpp>
#include <refrain/server/entity_type_table.hpp>

#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <optional>
#include <vector>

namespace refrain::test_support {

struct synthetic_entity_types {
    std::vector<std::byte> bytes{};
    std::optional<data::vanilla_tables> tables{};
    std::optional<server::entity_type_table> table{};

    explicit synthetic_entity_types(
        std::initializer_list<server::entity_type_contribution> extra = {},
        std::uint32_t player_protocol_id = 159, bool include_player = true) {
        data::vanilla_spec spec{};
        spec.data_version = 5023;
        data::block_spec air{};
        air.name = "minecraft:air";
        air.states.push_back(data::state_spec{
            .vanilla_id = 0, .values = {}, .is_default = true});
        spec.blocks = {std::move(air)};
        spec.biome_presets.push_back(data::biome_preset_spec{
            .name = "minecraft:overworld",
            .entries = {data::biome_parameter_spec{
                .biome = "minecraft:plains",
                .min = {0, 0, 0, 0, 0, 0},
                .max = {0, 0, 0, 0, 0, 0},
                .offset = 0,
            }},
        });
        data::registry_spec entity_types{};
        entity_types.name = "minecraft:entity_type";
        if (include_player) {
            entity_types.entries.push_back(data::registry_entry_spec{
                .name = "minecraft:player",
                .protocol_id = static_cast<std::int32_t>(player_protocol_id)});
        }
        entity_types.entries.push_back(data::registry_entry_spec{
            .name = "minecraft:pig", .protocol_id = 101});
        entity_types.entries.push_back(data::registry_entry_spec{
            .name = "minecraft:cow", .protocol_id = 100});
        entity_types.entries.push_back(data::registry_entry_spec{
            .name = "minecraft:item_frame", .protocol_id = 74});
        entity_types.entries.push_back(data::registry_entry_spec{
            .name = "minecraft:shulker", .protocol_id = 115});
        spec.registries.push_back(std::move(entity_types));
        auto built{data::build_vanilla_tables(spec)};
        if (!built) {
            return;
        }
        bytes = std::move(*built);
        auto opened{data::vanilla_tables::open(bytes)};
        if (!opened) {
            return;
        }
        tables = std::move(*opened);
        const std::vector<server::entity_type_contribution> contributions{
            extra.begin(), extra.end()};
        auto created{server::entity_type_table::build(*tables, contributions)};
        if (created) {
            table = std::move(*created);
        }
    }
};

/// Table containing the vanilla player and a few synthetic non-player types.
inline auto test_entity_types() -> const server::entity_type_table & {
    static const synthetic_entity_types fixture{};
    if (!fixture.table.has_value()) {
        std::abort();
    }
    return *fixture.table;
}

} // namespace refrain::test_support
