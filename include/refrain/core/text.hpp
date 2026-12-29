// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <ranges>
#include <string_view>

namespace refrain::core {

/// Trim leading and trailing bytes listed in `whitespace` from `text`.
///
/// The predicate is byte-oriented, so a parser that must reject CR or LF
/// inside a single-line token passes an explicit set such as " \t". An input
/// made entirely of listed bytes yields an empty view.
[[nodiscard]] inline constexpr auto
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

/// Invoke `consumer` for each comma-separated token in `list`, trimmed of
/// ASCII space and tab, in left-to-right order. Empty tokens are skipped;
/// generated contract capability strings use this format.
template <typename Consumer>
constexpr void for_each_csv_token(std::string_view list, Consumer &&consumer) {
    for (const auto part : std::views::split(list, ',')) {
        const auto token{
            trim_ascii(std::string_view{part.begin(), part.end()}, " \t")};
        if (!token.empty()) {
            consumer(token);
        }
    }
}

} // namespace refrain::core
