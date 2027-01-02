// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/sim/world.hpp>

#include "entity_store.hpp"

namespace refrain::sim {

auto world::set_entity_presentation(entity_id id, entity_presentation value)
    -> bool {
    return entities_->set_entity_presentation(id, value);
}

} // namespace refrain::sim
