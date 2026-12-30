// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/error.hpp>
#include <refrain/core/text.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace refrain::core {

/// Largest version a declaration may name. Protocol numbers and save data
/// versions are 32-bit quantities, so a declaration reaching past that range
/// states something no wire format or save format can carry: it is rejected as
/// the malformed declaration it is. Holding every stored bound inside that
/// range also keeps the span arithmetic below free of overflow, which on signed
/// values would be undefined rather than merely wrong.
inline constexpr std::int64_t max_declared_version{
    std::numeric_limits<std::int32_t>::max()};

/// One above `value`, saturating at the representable maximum so adjacency
/// tests stay defined for a span a caller assembled by hand at the range end.
[[nodiscard]] constexpr auto saturating_next(std::int64_t value) noexcept
    -> std::int64_t {
    return value == std::numeric_limits<std::int64_t>::max() ? value
                                                             : value + 1;
}

/// One below `value`, saturating at the representable minimum.
[[nodiscard]] constexpr auto saturating_previous(std::int64_t value) noexcept
    -> std::int64_t {
    return value == std::numeric_limits<std::int64_t>::min() ? value
                                                             : value - 1;
}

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

    /// Admits exactly the versions of `span`, merged into the spans already
    /// held. Adjacent and overlapping spans collapse into one, and inverted
    /// bounds are normalised so a caller that derived a span from two
    /// independently computed limits cannot silently add an entry that admits
    /// nothing. The result stays sorted by lower bound, so a window built
    /// version by version renders as the same compact text as one declared as a
    /// range: the advertised form states the admitted set, not the order it was
    /// assembled in.
    void add(version_span span) {
        if (span.second < span.first) {
            std::swap(span.first, span.second);
        }
        std::vector<version_span> held{};
        held.reserve(spans.size() + 1U);
        auto first{span.first};
        auto last{span.second};
        for (const auto &other : spans) {
            // Touching or overlapping spans join the new one; anything else
            // stays as it was. The neighbour tests step outward through the
            // saturating helpers so a span reaching the end of the type merges
            // instead of overflowing its own bound.
            if (other.second >= core::saturating_previous(first) &&
                other.first <= core::saturating_next(last)) {
                first = std::min(first, other.first);
                last = std::max(last, other.second);
            } else {
                held.push_back(other);
            }
        }
        held.push_back(version_span{first, last});
        std::ranges::sort(held, {}, &version_span::first);
        spans = std::move(held);
    }

    /// True when every version this window admits is also admitted by `other`,
    /// so `other` is a safe bound for it. A containment test, not a subset test
    /// on the span list: adjacent spans of `other` cover a span of this one
    /// even when no single span does.
    [[nodiscard]] auto contained_by(const version_window &other) const -> bool {
        for (const auto &span : spans) {
            auto covered{span.first};
            while (covered <= span.second) {
                auto widest{std::optional<std::int64_t>{}};
                for (const auto &bound : other.spans) {
                    if (covered >= bound.first && covered <= bound.second &&
                        (!widest || bound.second > *widest)) {
                        widest = bound.second;
                    }
                }
                if (!widest) {
                    return false;
                }
                if (*widest >= span.second) {
                    break;
                }
                // Step past the covered prefix. A hand-built window can hold a
                // bound reaching the end of the type, so the step saturates
                // rather than overflowing back below `covered` and spinning.
                covered = core::saturating_next(*widest);
            }
        }
        return true;
    }

    /// Replace this window with the versions it shares with `other`, which is
    /// how a composition bounds a declared window by what it can actually
    /// serve. An empty result means the windows share nothing, so the bounded
    /// window accepts nothing rather than everything.
    void intersect(const version_window &other) {
        auto shared{version_window{}};
        for (const auto &span : spans) {
            for (const auto &bound : other.spans) {
                const auto first{span.first > bound.first ? span.first
                                                          : bound.first};
                const auto second{span.second < bound.second ? span.second
                                                             : bound.second};
                if (first <= second) {
                    shared.add(version_span{first, second});
                }
            }
        }
        spans = std::move(shared.spans);
    }

    /// True when both windows admit exactly the same version set.
    [[nodiscard]] auto equivalent_to(const version_window &other) const
        -> bool {
        return contained_by(other) && other.contained_by(*this);
    }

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
        // A bound beyond the 32-bit range no wire format or save format can
        // carry is a malformed declaration, and rejecting it here keeps every
        // stored span small enough that the merge and containment arithmetic
        // cannot overflow.
        if (first < 0 || second > max_declared_version) {
            return std::unexpected{
                fail(declaration, "version outside the declared range")};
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
    // Declaration order carries no meaning, so the parsed window is merged and
    // sorted: an out-of-order or duplicated declaration admits exactly what it
    // states and re-renders as the same compact text.
    auto ordered{version_window{}};
    for (const auto &span : window.spans) {
        ordered.add(span);
    }
    return ordered;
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
