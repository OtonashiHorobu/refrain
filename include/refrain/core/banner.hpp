// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/config.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace refrain::core::banner {

/// Startup banner display policy. `automatic` prints only when stdout is an
/// interactive terminal; `always` also prints on redirected output; `never`
/// suppresses the banner.
enum class mode : unsigned char { automatic, always, never };

[[nodiscard]] constexpr auto parse_mode(std::string_view text) noexcept
    -> std::optional<mode> {
    if (text == "auto") {
        return mode::automatic;
    }
    if (text == "always") {
        return mode::always;
    }
    if (text == "never") {
        return mode::never;
    }
    return std::nullopt;
}

/// Outcome of reading the top-level `banner` key from a host configuration.
enum class config_status : unsigned char {
    missing,
    valid,
    wrong_type,
    invalid_value,
};

struct config_result {
    config_status status{config_status::missing};
    mode value{mode::automatic};
    std::string text{};
};

/// Reject a non-string `banner` rather than letting get_string() fall back to
/// "auto", so a misconfigured host fails startup with invalid_argument.
[[nodiscard]] inline auto parse_config(const config::document &document)
    -> config_result {
    constexpr std::array<std::string_view, 1> path{"banner"};
    const auto kind{document.kind_at(path)};
    if (kind == config::value_kind::missing) {
        return {};
    }
    if (kind != config::value_kind::string) {
        return {.status = config_status::wrong_type};
    }
    std::string text{document.get_string("banner", "auto")};
    const auto parsed{parse_mode(text)};
    if (!parsed) {
        return {.status = config_status::invalid_value,
                .text = std::move(text)};
    }
    return {.status = config_status::valid,
            .value = *parsed,
            .text = std::move(text)};
}

/// Display columns of one line. The wordmark uses space, ASCII and U+2580..2588
/// half-block characters, each one column wide in a single-width UTF-8 font.
[[nodiscard]] inline auto line_columns(std::string_view line) noexcept
    -> std::size_t {
    std::size_t columns{0};
    for (const char character : line) {
        const auto byte{static_cast<unsigned char>(character)};
        if ((byte & 0xC0U) != 0x80U) {
            ++columns;
        }
    }
    return columns;
}

/// Wide-tracked identity line below the wordmark.
inline constexpr std::string_view tracked_name{"R  E  F  R  A  I  N"};

// Original monochrome half-block rendering of the katakana wordmark, with
// thick verticals and thin diagonals drawn in two vertical pixels per cell.
// The lower-right wedge of the `re` glyph joins the bottom of its left
// vertical, matching the rounded foot of the original katakana レ.
inline constexpr std::array<std::string_view, 8> k_wordmark_utf8{
    "  ▄▄▄▄ ▄▄▄   ▄▄▄▄▄▄▄▄▄   ▄▄                ▄██   ▄▄▄",
    "  ██▀   ██    ▀▀▀▀▀▀██   ██              ▄██▀     ▀██▄",
    " ██▀    ██        ▄██▀   ██    ▄▄▄     ▄██▀ ▄▄      ▀▀",
    "▀▀      ██      ▄██▀     ██  ▄██▀    ▄██▀   ██          ▄▄",
    "        ██    ▄██▀       ██▄███     ▄██     ██        ▄██▀",
    "        ██  ▄██▀         █████      ▀▀      ██   ▄█▄▄██▀",
    "      ▄██▀  █▀           ████▀              ██    ▀███▀",
    " ▄▄▀▀▀▀                  ▀███▀             ▄██   ▄█▀▀",
};

// Plain ASCII rendering of the same wordmark for terminals without UTF-8.
inline constexpr std::array<std::string_view, 8> k_wordmark_ascii{
    "  #  #  ######  #           #   ##",
    "  #  #   ####   #          #     #",
    " #   #      #   #  ###    #  #    #",
    " #   #     #    # ##     #   #     #",
    "#    #    #     ####    #    #    #  #",
    "     #   #      ###          #   #####",
    "    #   #       ###          #    ###",
    "  ##             ##         ##   ##",
};

[[nodiscard]] inline auto body_width() noexcept -> std::size_t {
    std::size_t widest{line_columns(tracked_name)};
    for (const auto line : k_wordmark_utf8) {
        widest = std::max(widest, line_columns(line));
    }
    return widest;
}

struct render_options {
    /// Usable terminal width in columns; 0 means no usable width.
    std::size_t terminal_width{0};
    /// True when stdout can display the UTF-8 half-block wordmark.
    bool utf8{false};
};

/// Compact single-line identity used when the full banner cannot fit. The
/// complete version string is emitted by the CLI startup log instead.
inline constexpr std::string_view compact_name{"REFRAIN"};

/// Render the left-aligned full banner or the narrow fallback. Every returned
/// line fits in `options.terminal_width` when that width is non-zero; no line
/// is wrapped, no escape sequence is emitted, and the version string is not
/// repeated because the startup log already prints it.
[[nodiscard]] inline auto render(const render_options &options) -> std::string {
    const auto &art{options.utf8 ? k_wordmark_utf8 : k_wordmark_ascii};
    std::size_t widest{line_columns(tracked_name)};
    for (const auto line : art) {
        widest = std::max(widest, line_columns(line));
    }

    if (options.terminal_width == 0 || options.terminal_width < widest) {
        if (options.terminal_width != 0 &&
            options.terminal_width < line_columns(compact_name)) {
            return {};
        }
        std::string compact{compact_name};
        compact += '\n';
        return compact;
    }

    std::string result{};
    for (const auto line : art) {
        result += line;
        result += '\n';
    }
    result += tracked_name;
    result += '\n';
    return result;
}

} // namespace refrain::core::banner
