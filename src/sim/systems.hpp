// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include "entity_store.hpp"

#include <span>

namespace refrain::sim::detail {

/// Fixed-order system table. Each stage declares the component sets it reads
/// and writes; phase order is static, not a runtime scheduling decision.
[[nodiscard]] auto system_stages() noexcept -> std::span<const system_stage>;

/// Player movement and survival step over the component query layer.
void run_player_system(world &level, entity_store &store);

} // namespace refrain::sim::detail
