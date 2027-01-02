// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

// Public handoff surface for first-party mods; symbols stay in refrain::server.

#include <cstdint>
#include <string>

namespace refrain::server {

/// One runtime-provided entity type. `name` is a namespaced resource location;
/// `protocol_id` must not collide with a vanilla or another contributed id.
struct entity_type_contribution {
    std::string name{};
    std::uint32_t protocol_id{0};
};

} // namespace refrain::server
