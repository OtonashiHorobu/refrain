// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/config.hpp>
#include <refrain/mod/install_policy.hpp>

#include <string_view>

namespace refrain::mod::detail {

/// Parse one policy file against an explicit runtime schema. The public
/// loader supplies the generated `mods` schema; a null schema returns an
/// error rather than skipping validation.
[[nodiscard]] auto
load_install_policy_with_schema(std::string_view path,
                                core::config::schema_ptr schema)
    -> result<install_policy_config>;

} // namespace refrain::mod::detail
