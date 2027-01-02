// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/error.hpp>

#include <cstddef>
#include <cstdint>
#include <source_location>
#include <string_view>

namespace refrain::core {

/// Each contract supplies its own exact statuses and optional kernel aliases.
/// Keep lookup here so generated clients never need a host dependency.
struct status_entry {
    error_code code;
    std::uint32_t status;
};

template <std::size_t N>
[[nodiscard]] constexpr auto to_status(error_code code,
                                       const status_entry (&table)[N],
                                       std::uint32_t fallback) noexcept
    -> std::uint32_t {
    for (const auto &entry : table) {
        if (entry.code == code) {
            return entry.status;
        }
    }
    return fallback;
}

template <std::size_t N>
[[nodiscard]] constexpr auto to_status(const refrain::error &failure,
                                       const status_entry (&table)[N],
                                       std::uint32_t fallback) noexcept
    -> std::uint32_t {
    return to_status(failure.code, table, fallback);
}

/// RIDL emits a closed set of local statuses. Validate before packing so
/// foreign or over-wide values cannot alias another segment or success.
template <typename E, std::size_t N, std::size_t M> struct error_domain {
    struct entry {
        E value;
        std::string_view name;
    };
    std::uint16_t segment;
    entry entries[N];
    E fallback;
    status_entry aliases[M];

    [[nodiscard]] constexpr auto code(E value) const noexcept -> error_code {
        for (const auto &item : entries) {
            if (item.value == value) {
                return segmented_error(segment,
                                       static_cast<std::uint32_t>(value));
            }
        }
        return error_code::unknown;
    }

    [[nodiscard]] constexpr auto status(error_code source) const noexcept
        -> std::uint32_t {
        if (error_segment(source) == segment) {
            for (const auto &item : entries) {
                if (static_cast<std::uint32_t>(item.value) ==
                    local_error(source)) {
                    return local_error(source);
                }
            }
        }
        return to_status(source, aliases, static_cast<std::uint32_t>(fallback));
    }

    [[nodiscard]] constexpr auto status(const error &failure) const noexcept
        -> std::uint32_t {
        return status(failure.code);
    }

    /// Kernel alias declared for a local status, or unknown when the
    /// contract names none or maps several kernel codes to the same status.
    [[nodiscard]] constexpr auto alias_code(E value) const noexcept
        -> error_code {
        error_code found{error_code::unknown};
        bool seen{false};
        for (const auto &alias : aliases) {
            if (alias.status != static_cast<std::uint32_t>(value)) {
                continue;
            }
            if (seen) {
                return error_code::unknown;
            }
            found = alias.code;
            seen = true;
        }
        return found;
    }

    /// Copy a borrowed diagnostic before the next call invalidates it.
    [[nodiscard]] auto failure(
        E value, std::string_view detail = {},
        std::source_location location = std::source_location::current()) const
        -> error {
        for (const auto &item : entries) {
            if (item.value == value) {
                return make_error(
                    segmented_error(segment, static_cast<std::uint32_t>(value)),
                    detail.empty() ? item.name : detail, location);
            }
        }
        return make_error(error_code::unknown,
                          detail.empty() ? "unknown contract status" : detail,
                          location);
    }

    /// Rebuild a contract error from a raw ABI status. A local status or a
    /// segmented code of this domain selects the matching entry; anything
    /// else becomes an unknown error carrying the supplied diagnostic.
    [[nodiscard]] auto from_status(
        std::uint32_t source, std::string_view detail = {},
        std::source_location location = std::source_location::current()) const
        -> error {
        std::uint32_t local{source};
        if (error_segment(static_cast<error_code>(source)) == segment) {
            local = local_error(static_cast<error_code>(source));
        }
        for (const auto &item : entries) {
            if (static_cast<std::uint32_t>(item.value) == local) {
                return failure(item.value, detail, location);
            }
        }
        return make_error(error_code::unknown,
                          detail.empty() ? "unknown contract status" : detail,
                          location);
    }
};

} // namespace refrain::core
