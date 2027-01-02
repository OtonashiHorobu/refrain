// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Synthetic light and item tables shared by runtime startup tests.
//

#pragma once

#include <refrain/data/vanilla.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::test_support {

/// Builds synthetic block, light and item tables. The entity type registry is
/// optional so a caller can test the runtime's rejection path.
[[nodiscard]] inline auto light_tables_bytes(bool include_entity_types = true)
    -> std::vector<std::byte> {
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
    if (include_entity_types) {
        spec.registries.push_back(data::registry_spec{
            .name = "minecraft:entity_type",
            .entries = {data::registry_entry_spec{.name = "minecraft:player",
                                                  .protocol_id = 159}},
        });
    }
    auto bytes{data::build_vanilla_tables(spec)};
    if (!bytes) {
        std::abort();
    }
    return std::move(*bytes);
}

} // namespace refrain::test_support
