// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/error.hpp>
#include <refrain/core/text.hpp>

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/format.h>

namespace refrain::core {

/// An inclusive span of integer versions; a single version is `first ==
/// second`.
struct version_span {
    std::int64_t first{0};
    std::int64_t second{0};
};

/// A declared acceptance window: the integer versions a provider is willing to
/// accept. An empty window accepts nothing — it is never read as "accept
/// everything" — so a missing or unparsable declaration fails closed.
///
/// The same grammar carries the protocol acceptance window advertised by a
/// protocol provider and the data-version migration window, so each side states
/// its limits as contract data instead of as a literal version in control flow.
struct version_window {
    std::vector<version_span> spans{};

    [[nodiscard]] auto accepts(std::int64_t version) const noexcept -> bool {
        for (const auto &span : spans) {
            if (version >= span.first && version <= span.second) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] auto empty() const noexcept -> bool { return spans.empty(); }

    /// The smallest accepted version, absent when the window is empty.
    [[nodiscard]] auto lowest() const noexcept -> std::optional<std::int64_t> {
        std::optional<std::int64_t> lowest{};
        for (const auto &span : spans) {
            if (!lowest || span.first < *lowest) {
                lowest = span.first;
            }
        }
        return lowest;
    }

    /// The largest accepted version, absent when the window is empty.
    [[nodiscard]] auto highest() const noexcept -> std::optional<std::int64_t> {
        std::optional<std::int64_t> highest{};
        for (const auto &span : spans) {
            if (!highest || span.second > *highest) {
                highest = span.second;
            }
        }
        return highest;
    }
};

/// Parses a version window declaration. Grammar: entries separated by `,`,
/// each entry a decimal version (`777`) or an inclusive range (`5013-5023`);
/// surrounding spaces and tabs are ignored. Every rejection is an error, never
/// a silent skip: an unparsable declaration must not quietly widen or narrow
/// the accepted set without the operator noticing.
[[nodiscard]] inline auto parse_version_window(std::string_view declaration)
    -> result<version_window> {
    constexpr std::size_t max_text_length{4096};
    constexpr std::size_t max_entries{64};
    const auto fail = [](std::string_view text, std::string_view reason) {
        return make_error(
            error_code::parse_error,
            fmt::format("version window \"{}\": {}", text, reason));
    };
    if (declaration.size() > max_text_length) {
        return std::unexpected{fail(declaration, "too long")};
    }
    if (trim_ascii(declaration).empty()) {
        return std::unexpected{fail(declaration, "empty declaration")};
    }
    auto window{version_window{}};
    std::size_t start{0};
    while (true) {
        const auto comma{declaration.find(',', start)};
        const auto entry{trim_ascii(declaration.substr(
            start, comma == std::string_view::npos ? comma : comma - start))};
        if (entry.empty()) {
            return std::unexpected{fail(declaration, "empty entry")};
        }
        const auto dash{entry.find('-')};
        const auto low{dash == std::string_view::npos
                           ? entry
                           : trim_ascii(entry.substr(0, dash))};
        const auto high{dash == std::string_view::npos
                            ? low
                            : trim_ascii(entry.substr(dash + 1))};
        if (low.empty() || high.empty()) {
            return std::unexpected{fail(declaration, "empty bound")};
        }
        std::int64_t first{0};
        std::int64_t second{0};
        const auto low_end{
            std::from_chars(low.data(), low.data() + low.size(), first)};
        const auto high_end{
            std::from_chars(high.data(), high.data() + high.size(), second)};
        if (low_end.ec != std::errc{} ||
            low_end.ptr != low.data() + low.size() ||
            high_end.ec != std::errc{} ||
            high_end.ptr != high.data() + high.size()) {
            return std::unexpected{fail(declaration, "not a decimal version")};
        }
        if (first > second) {
            return std::unexpected{fail(declaration, "inverted range")};
        }
        window.spans.push_back(version_span{first, second});
        if (window.spans.size() > max_entries) {
            return std::unexpected{fail(declaration, "too many entries")};
        }
        if (comma == std::string_view::npos) {
            break;
        }
        start = comma + 1;
    }
    return window;
}

/// Renders a window back to its declaration grammar, so a window advertised in
/// status or logs is the same string an operator may declare.
[[nodiscard]] inline auto format_version_window(const version_window &window)
    -> std::string {
    std::string text{};
    for (const auto &span : window.spans) {
        if (!text.empty()) {
            text += ", ";
        }
        text += span.first == span.second
                    ? fmt::format("{}", span.first)
                    : fmt::format("{}-{}", span.first, span.second);
    }
    return text;
}

} // namespace refrain::core
