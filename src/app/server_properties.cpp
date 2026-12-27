// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/server_properties.hpp>

#include <refrain/core/text.hpp>

#include <fmt/format.h>

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>

namespace refrain::server {
namespace {

constexpr std::size_t max_lines = 4096;
constexpr std::size_t max_key_bytes = 128;
constexpr std::size_t max_value_bytes = 4096;
// Distances outside this range are rejected by the network configuration
// loader, so imported properties must fail at parse time instead of producing
// a configuration that cannot start the server.
constexpr std::int32_t min_distance{2};
constexpr std::int32_t max_distance{32};

/// Java-properties unescape for the characters that appear in real
/// server.properties files. Unknown escapes are preserved without the
/// backslash (matching `java.util.Properties` for a single unknown character is
/// more permissive than the reference; the difference is diagnostic only).
[[nodiscard]] auto unescape(std::string_view text) -> std::string {
    std::string out;
    out.reserve(text.size());
    for (std::size_t index{0}; index < text.size(); ++index) {
        if (text[index] != '\\' || index + 1 >= text.size()) {
            out.push_back(text[index]);
            continue;
        }
        const char next{text[++index]};
        switch (next) {
        case 'n':
            out.push_back('\n');
            break;
        case 'r':
            out.push_back('\r');
            break;
        case 't':
            out.push_back('\t');
            break;
        case 'f':
            out.push_back('\f');
            break;
        default:
            out.push_back(next);
            break;
        }
    }
    return out;
}

[[nodiscard]] auto parse_int(std::string_view text, std::int32_t &out) -> bool {
    std::int32_t value{0};
    const auto *begin{text.data()};
    const auto *end{text.data() + text.size()};
    const auto parsed{std::from_chars(begin, end, value)};
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        return false;
    }
    out = value;
    return true;
}

[[nodiscard]] auto parse_bool(std::string_view text, bool &out) -> bool {
    if (text == "true") {
        out = true;
        return true;
    }
    if (text == "false") {
        out = false;
        return true;
    }
    return false;
}

} // namespace

auto parse_server_properties(std::string_view text,
                             std::vector<std::string> *present_keys)
    -> result<server_properties> {
    server_properties properties{};
    std::size_t line_number{0};
    // A trailing newline yields a final empty line, exactly like the previous
    // cursor over `text`; empty lines are skipped below.
    for (const auto raw_line : std::views::split(text, '\n')) {
        const std::string_view raw{raw_line.begin(), raw_line.end()};
        ++line_number;
        if (line_number > max_lines) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           fmt::format("server.properties: more than {} lines",
                                       max_lines))};
        }
        const auto line{core::trim_ascii(raw, " \t\r")};
        if (line.empty() || line.front() == '#' || line.front() == '!') {
            continue;
        }
        const auto separator{line.find_first_of("=:")};
        if (separator == std::string_view::npos) {
            return std::unexpected{make_error(
                error_code::parse_error,
                fmt::format("server.properties line {}: expected key=value",
                            line_number))};
        }
        const auto key{core::trim_ascii(line.substr(0, separator), " \t\r")};
        const auto raw_value{
            core::trim_ascii(line.substr(separator + 1), " \t\r")};
        if (key.empty() || key.size() > max_key_bytes ||
            raw_value.size() > max_value_bytes) {
            return std::unexpected{make_error(
                error_code::parse_error,
                fmt::format("server.properties line {}: key/value is empty or "
                            "too long",
                            line_number))};
        }
        const auto value{unescape(raw_value)};
        if (present_keys != nullptr) {
            present_keys->emplace_back(key);
        }
        if (key == "level-name") {
            properties.level_name = value;
        } else if (key == "motd") {
            properties.motd = value;
        } else if (key == "max-players") {
            if (!parse_int(value, properties.max_players)) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "max-players '{}'",
                                           line_number, value))};
            }
        } else if (key == "view-distance") {
            if (!parse_int(value, properties.view_distance) ||
                properties.view_distance < min_distance ||
                properties.view_distance > max_distance) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "view-distance '{}'",
                                           line_number, value))};
            }
        } else if (key == "simulation-distance") {
            if (!parse_int(value, properties.simulation_distance) ||
                properties.simulation_distance < min_distance ||
                properties.simulation_distance > max_distance) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "simulation-distance '{}'",
                                           line_number, value))};
            }
        } else if (key == "online-mode") {
            if (!parse_bool(value, properties.online_mode)) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "online-mode '{}'",
                                           line_number, value))};
            }
        } else if (key == "allow-nether") {
            if (!parse_bool(value, properties.allow_nether)) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "allow-nether '{}'",
                                           line_number, value))};
            }
        } else if (key == "enable-status") {
            if (!parse_bool(value, properties.enable_status)) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "enable-status '{}'",
                                           line_number, value))};
            }
        } else if (key == "server-ip") {
            properties.server_ip = value;
        } else if (key == "server-port") {
            if (!parse_int(value, properties.server_port) ||
                properties.server_port < 0 || properties.server_port > 65535) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "server-port '{}'",
                                           line_number, value))};
            }
        } else if (key == "network-compression-threshold") {
            if (!parse_int(value, properties.network_compression_threshold) ||
                properties.network_compression_threshold < -1) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "network-compression-threshold '{}'",
                                           line_number, value))};
            }
        } else if (key == "enforce-secure-profile") {
            if (!parse_bool(value, properties.enforce_secure_profile)) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "enforce-secure-profile '{}'",
                                           line_number, value))};
            }
        } else if (key == "prevent-proxy-connections") {
            if (!parse_bool(value, properties.prevent_proxy_connections)) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "prevent-proxy-connections '{}'",
                                           line_number, value))};
            }
        } else if (key == "rate-limit") {
            if (!parse_int(value, properties.rate_limit) ||
                properties.rate_limit < 0) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "rate-limit '{}'",
                                           line_number, value))};
            }
        } else if (key == "player-idle-timeout") {
            if (!parse_int(value, properties.player_idle_timeout) ||
                properties.player_idle_timeout < 0) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               fmt::format("server.properties line {}: invalid "
                                           "player-idle-timeout '{}'",
                                           line_number, value))};
            }
        }
    }
    return properties;
}

} // namespace refrain::server
