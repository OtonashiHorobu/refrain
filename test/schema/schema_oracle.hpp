// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <schema/ast.hpp>

#include <string>

namespace refrain::test {

[[nodiscard]] auto emit_schema(const schema::source_unit &unit) -> std::string;

/// Compare the ordered syntax trees, ignoring only source coordinates.
[[nodiscard]] auto same_schema(const schema::source_unit &left,
                               const schema::source_unit &right) -> bool;

} // namespace refrain::test
