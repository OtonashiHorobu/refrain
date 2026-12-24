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
inline constexpr std::array<std::string_view, 8> k_wordmark_utf8{
    "  ▄▄▄▄ ▄▄▄   ▄▄▄▄▄▄▄▄▄   ▄▄                ▄██   ▄▄▄",
    "  ██▀   ██    ▀▀▀▀▀▀██   ██              ▄██▀     ▀██▄",
    " ██▀    ██        ▄██▀   ██    ▄▄▄     ▄██▀ ▄▄      ▀▀",
    "▀▀      ██      ▄██▀     ██  ▄██▀    ▄██▀   ██          ▄▄",
    "        ██    ▄██▀       ██▄███     ▄██     ██        ▄██▀",
    "        ██  ▄██▀         ██▀██      ▀▀      ██   ▄█▄▄██▀",
    "      ▄██▀  █▀           ██  ▀              ██    ▀███▀",
    " ▄▄▀▀▀▀                  ▀██               ▄██   ▄█▀▀",
};

// Plain ASCII rendering of the same wordmark for terminals without UTF-8.
inline constexpr std::array<std::string_view, 8> k_wordmark_ascii{
    "  #  #  ######  #           #   ##",
    "  #  #   ####   #          #     #",
    " #   #      #   #  ###    #  #    #",
    " #   #     #    # ##     #   #     #",
    "#    #    #     ####    #    #    #  #",
    "     #   #      # #          #   #####",
    "    #   #       #            #    ###",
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
    /// Shared version string from version::string().
    std::string_view version{};
};

/// Compact single-line identity used when the full banner cannot fit.
[[nodiscard]] inline auto compact_line(std::string_view version)
    -> std::string {
    const auto first_space{version.find(' ')};
    if (first_space == std::string_view::npos) {
        return "REFRAIN";
    }
    const auto rest{version.substr(first_space + 1U)};
    const auto second_space{rest.find(' ')};
    const auto release{second_space == std::string_view::npos
                           ? rest
                           : rest.substr(0, second_space)};
    if (release.empty()) {
        return "REFRAIN";
    }
    std::string result{"REFRAIN "};
    result.append(release);
    return result;
}

/// Left-center one line in `width` columns, without trailing padding.
[[nodiscard]] inline auto center(std::string_view line, std::size_t width)
    -> std::string {
    const auto columns{line_columns(line)};
    std::string result{};
    if (width > columns) {
        result.append((width - columns) / 2U, ' ');
    }
    result.append(line);
    return result;
}

/// Render the full banner or the narrow fallback. Every returned line fits in
/// `options.terminal_width` when that width is non-zero; no line is wrapped and
/// no escape sequence is emitted.
[[nodiscard]] inline auto render(const render_options &options) -> std::string {
    const auto &art{options.utf8 ? k_wordmark_utf8 : k_wordmark_ascii};
    std::size_t widest{line_columns(tracked_name)};
    for (const auto line : art) {
        widest = std::max(widest, line_columns(line));
    }

    const auto version_columns{line_columns(options.version)};
    const auto required{std::max(widest, version_columns)};
    if (options.terminal_width == 0 || options.terminal_width < required) {
        const auto width{options.terminal_width};
        std::string compact{};
        if (!options.version.empty() && width != 0 &&
            version_columns <= width) {
            compact = center(options.version, width);
        } else {
            auto identity{compact_line(options.version)};
            if (width != 0 && line_columns(identity) > width) {
                constexpr std::string_view short_name{"REFRAIN"};
                if (width < line_columns(short_name)) {
                    return {};
                }
                identity = std::string{short_name};
            }
            compact = center(identity, width);
        }
        compact += '\n';
        return compact;
    }

    std::string result{};
    for (const auto line : art) {
        std::string padded{line};
        const auto columns{line_columns(padded)};
        if (columns < widest) {
            padded.append(widest - columns, ' ');
        }
        result += center(padded, options.terminal_width);
        result += '\n';
    }
    result += center(tracked_name, options.terminal_width);
    result += '\n';
    if (!options.version.empty()) {
        result += center(options.version, options.terminal_width);
        result += '\n';
    }
    return result;
}

} // namespace refrain::core::banner
