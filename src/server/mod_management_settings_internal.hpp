// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/config.hpp>
#include <refrain/server/mod_management_settings.hpp>

#include <string_view>

namespace refrain::server::detail {

/// Read the settings with an explicit `mods_admin` runtime schema. The
/// public loader supplies the generated schema; a null schema returns an
/// error rather than skipping validation.
[[nodiscard]] auto
load_mod_management_settings_with_schema(std::string_view config_dir,
                                         core::config::schema_ptr admin_schema)
    -> result<mod_management_settings>;

} // namespace refrain::server::detail
