// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <string_view>

namespace refrain::core {

/// Trim leading and trailing bytes listed in `whitespace` from `text`.
///
/// The predicate is byte-oriented, so a parser that must reject CR or LF
/// inside a single-line token passes an explicit set such as " \t". An input
/// made entirely of listed bytes yields an empty view.
[[nodiscard]] inline auto
trim_ascii(std::string_view text,
           std::string_view whitespace = " \t\r\n") noexcept
    -> std::string_view {
    if (text.empty()) {
        return text;
    }
    const auto first{text.find_first_not_of(whitespace)};
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last{text.find_last_not_of(whitespace)};
    return text.substr(first, last - first + 1U);
}

} // namespace refrain::core
