// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/data/nbt.hpp>
#include <refrain/net/wire.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <fmt/format.h>

namespace refrain::net {
namespace {

namespace nbt = data::nbt;

constexpr std::uint32_t nbt_depth_limit{2U * max_text_component_depth + 2U};

constexpr std::array<std::string_view, 16> named_color_names{
    "black",     "dark_blue",    "dark_green", "dark_aqua",
    "dark_red",  "dark_purple",  "gold",       "gray",
    "dark_gray", "blue",         "green",      "aqua",
    "red",       "light_purple", "yellow",     "white",
};

[[nodiscard]] auto invalid_argument(std::string message) -> status {
    return std::unexpected{
        make_error(error_code::invalid_argument, std::move(message))};
}

[[nodiscard]] auto parse_failure(std::string message) -> status {
    return std::unexpected{
        make_error(error_code::parse_error, std::move(message))};
}

[[nodiscard]] constexpr auto is_bmp_text(std::string_view text) noexcept
    -> bool {
    for (const char character : text) {
        const auto byte{static_cast<unsigned char>(character)};
        if (byte == 0U || byte >= 0xF0U) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] auto is_nbt_text(std::string_view text) noexcept -> bool {
    return text.size() <= 0xFFFFU && is_valid_utf8(text) && is_bmp_text(text);
}

[[nodiscard]] auto check_encode_text(std::string_view text,
                                     std::string_view field) -> status {
    if (!is_valid_utf8(text)) {
        return invalid_argument(
            fmt::format("text_component: {} is not valid UTF-8", field));
    }
    if (!is_bmp_text(text)) {
        return invalid_argument(fmt::format(
            "text_component: {} contains NUL or a supplementary character",
            field));
    }
    if (text.size() > 0xFFFFU) {
        return invalid_argument(
            fmt::format("text_component: {} exceeds 65535 bytes", field));
    }
    return status_ok();
}

// --- vanilla identifiers --------------------------------------------------

[[nodiscard]] auto identifier_namespace_valid(std::string_view text) noexcept
    -> bool {
    if (text.empty() || text == "..") {
        return false;
    }
    for (const char character : text) {
        const bool valid = (character >= 'a' && character <= 'z') ||
                           (character >= '0' && character <= '9') ||
                           character == '_' || character == '-' ||
                           character == '.';
        if (!valid) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] auto identifier_path_valid(std::string_view text) noexcept
    -> bool {
    for (const char character : text) {
        const bool valid = (character >= 'a' && character <= 'z') ||
                           (character >= '0' && character <= '9') ||
                           character == '_' || character == '-' ||
                           character == '.' || character == '/';
        if (!valid) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] auto check_identifier(const text_identifier &id,
                                    std::string_view field) -> status {
    if (!identifier_namespace_valid(id.namespace_part) ||
        !identifier_path_valid(id.path_part)) {
        return invalid_argument(
            fmt::format("text_component: {} is not a valid identifier", field));
    }
    return status_ok();
}

[[nodiscard]] auto parse_identifier(std::string_view text,
                                    std::string_view field)
    -> result<text_identifier> {
    auto parsed{text_identifier::parse(text)};
    if (!parsed) {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("text_component: {} is not a valid identifier",
                        field))};
    }
    return *parsed;
}

[[nodiscard]] auto color_name(named_text_color color)
    -> std::optional<std::string_view> {
    const auto index{static_cast<std::size_t>(color)};
    if (index >= named_color_names.size()) {
        return std::nullopt;
    }
    return named_color_names[index];
}

[[nodiscard]] auto parse_color(std::string_view text) -> result<text_color> {
    if (!text.empty() && text.front() == '#') {
        const auto digits{text.substr(1)};
        if (digits.empty() || digits.size() > 8U) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: invalid color value")};
        }
        std::uint32_t rgb{0};
        for (const char character : digits) {
            int nibble{-1};
            if (character >= '0' && character <= '9') {
                nibble = character - '0';
            } else if (character >= 'a' && character <= 'f') {
                nibble = character - 'a' + 10;
            } else if (character >= 'A' && character <= 'F') {
                nibble = character - 'A' + 10;
            }
            if (nibble < 0) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: invalid color value")};
            }
            rgb = (rgb << 4U) | static_cast<std::uint32_t>(nibble);
        }
        if (rgb > 0xFFFFFFU) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: color value is out of range")};
        }
        return text_color{.value = rgb};
    }
    for (std::size_t index{0}; index < named_color_names.size(); ++index) {
        if (named_color_names[index] == text) {
            return text_color{.value = static_cast<named_text_color>(index)};
        }
    }
    return std::unexpected{make_error(error_code::parse_error,
                                      "text_component: unknown color name")};
}

// --- Java URI syntax for untrusted click URLs -----------------------------

[[nodiscard]] constexpr auto ascii_alnum(char character) noexcept -> bool {
    return (character >= '0' && character <= '9') ||
           (character >= 'a' && character <= 'z') ||
           (character >= 'A' && character <= 'Z');
}

[[nodiscard]] constexpr auto is_hex_digit(char character) noexcept -> bool {
    return (character >= '0' && character <= '9') ||
           (character >= 'a' && character <= 'f') ||
           (character >= 'A' && character <= 'F');
}

[[nodiscard]] constexpr auto uri_unreserved(unsigned char character) noexcept
    -> bool {
    return ascii_alnum(static_cast<char>(character)) || character == '-' ||
           character == '.' || character == '_' || character == '~';
}

[[nodiscard]] constexpr auto uri_sub_delim(unsigned char character) noexcept
    -> bool {
    switch (character) {
    case '!':
    case '$':
    case '&':
    case '\'':
    case '(':
    case ')':
    case '*':
    case '+':
    case ',':
    case ';':
    case '=':
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr auto uri_pchar(unsigned char character) noexcept
    -> bool {
    return uri_unreserved(character) || uri_sub_delim(character) ||
           character == ':' || character == '@';
}

[[nodiscard]] constexpr auto uri_path_char(unsigned char character) noexcept
    -> bool {
    return uri_pchar(character) || character == '/';
}

[[nodiscard]] constexpr auto
uri_query_fragment_char(unsigned char character) noexcept -> bool {
    return uri_pchar(character) || character == '/' || character == '?' ||
           character == '[' || character == ']';
}

[[nodiscard]] constexpr auto
uri_authority_char(unsigned char character) noexcept -> bool {
    return uri_unreserved(character) || uri_sub_delim(character) ||
           character == ':' || character == '@';
}

/// Java's URI parser rejects ISO controls, space separators and the C1
/// control/space range; everything else in the BMP is allowed as a Unicode
/// URI character.
[[nodiscard]] constexpr auto
java_uri_forbidden(std::uint32_t code_point) noexcept -> bool {
    return code_point <= 0x20U || code_point == 0x7FU ||
           (code_point >= 0x80U && code_point <= 0xA0U) ||
           code_point == 0x1680U ||
           (code_point >= 0x2000U && code_point <= 0x200AU) ||
           code_point == 0x2028U || code_point == 0x2029U ||
           code_point == 0x202FU || code_point == 0x205FU ||
           code_point == 0x3000U;
}

template <typename Predicate>
[[nodiscard]] auto validate_uri_chars(std::string_view text,
                                      Predicate allowed) noexcept -> bool {
    for (std::size_t index{0}; index < text.size();) {
        const auto lead{static_cast<unsigned char>(text[index])};
        if (lead == '%') {
            if (index + 2U >= text.size() || !is_hex_digit(text[index + 1U]) ||
                !is_hex_digit(text[index + 2U])) {
                return false;
            }
            index += 3U;
            continue;
        }
        std::uint32_t code_point{lead};
        std::size_t length{1U};
        if (lead >= 0x80U) {
            if ((lead & 0xE0U) == 0xC0U && index + 1U < text.size()) {
                code_point =
                    (static_cast<std::uint32_t>(lead & 0x1FU) << 6U) |
                    (static_cast<unsigned char>(text[index + 1U]) & 0x3FU);
                length = 2U;
            } else if ((lead & 0xF0U) == 0xE0U && index + 2U < text.size()) {
                code_point =
                    (static_cast<std::uint32_t>(lead & 0x0FU) << 12U) |
                    ((static_cast<unsigned char>(text[index + 1U]) & 0x3FU)
                     << 6U) |
                    (static_cast<unsigned char>(text[index + 2U]) & 0x3FU);
                length = 3U;
            } else {
                return false;
            }
        }
        if (java_uri_forbidden(code_point)) {
            return false;
        }
        if (code_point < 0x80U &&
            !allowed(static_cast<unsigned char>(code_point))) {
            return false;
        }
        index += length;
    }
    return true;
}

[[nodiscard]] auto valid_ipv4_tail(std::string_view text) noexcept -> bool {
    std::size_t start{0};
    std::size_t parts{0};
    while (true) {
        const auto dot{text.find('.', start)};
        const auto part{text.substr(start, dot == std::string_view::npos
                                               ? std::string_view::npos
                                               : dot - start)};
        if (part.empty()) {
            return false;
        }
        unsigned value{0};
        for (const char character : part) {
            if (character < '0' || character > '9') {
                return false;
            }
            value = value * 10U + static_cast<unsigned>(character - '0');
            if (value > 255U) {
                return false;
            }
        }
        ++parts;
        if (dot == std::string_view::npos) {
            break;
        }
        if (parts >= 4U) {
            return false;
        }
        start = dot + 1U;
    }
    return parts == 4U;
}

[[nodiscard]] auto parse_ipv6_side(std::string_view side, bool allow_ipv4_tail,
                                   std::size_t &groups) noexcept -> bool {
    if (side.empty()) {
        return true;
    }
    std::size_t start{0};
    while (true) {
        const auto colon{side.find(':', start)};
        const bool last{colon == std::string_view::npos};
        const auto segment{
            side.substr(start, last ? std::string_view::npos : colon - start)};
        if (segment.empty()) {
            return false;
        }
        if (segment.find('.') != std::string_view::npos) {
            if (!last || !allow_ipv4_tail || !valid_ipv4_tail(segment)) {
                return false;
            }
            groups += 2U;
        } else {
            if (segment.size() > 4U) {
                return false;
            }
            for (const char character : segment) {
                if (!is_hex_digit(character)) {
                    return false;
                }
            }
            ++groups;
        }
        if (last) {
            break;
        }
        start = colon + 1U;
    }
    return true;
}

[[nodiscard]] auto validate_ipv6_literal(std::string_view inner) noexcept
    -> bool {
    const auto percent{inner.find('%')};
    auto address{inner};
    if (percent != std::string_view::npos) {
        address = inner.substr(0, percent);
        const auto zone{inner.substr(percent + 1U)};
        if (zone.empty()) {
            return false;
        }
        for (const char character : zone) {
            if (!(ascii_alnum(character) || character == '.' ||
                  character == '_')) {
                return false;
            }
        }
    }
    if (address.empty()) {
        return false;
    }
    const auto double_colon{address.find("::")};
    std::size_t groups{0};
    if (double_colon != std::string_view::npos) {
        if (address.find("::", double_colon + 2U) != std::string_view::npos) {
            return false;
        }
        const auto left{address.substr(0, double_colon)};
        const auto right{address.substr(double_colon + 2U)};
        if (!parse_ipv6_side(left, false, groups) ||
            !parse_ipv6_side(right, true, groups)) {
            return false;
        }
        return groups < 8U;
    }
    if (!parse_ipv6_side(address, true, groups)) {
        return false;
    }
    return groups == 8U;
}

[[nodiscard]] auto validate_authority(std::string_view authority) noexcept
    -> bool {
    if (authority.empty()) {
        return true;
    }
    std::string_view userinfo;
    std::string_view hostport;
    const auto at{authority.rfind('@')};
    if (at == std::string_view::npos) {
        hostport = authority;
    } else {
        userinfo = authority.substr(0, at);
        hostport = authority.substr(at + 1U);
    }
    if (!validate_uri_chars(userinfo, uri_authority_char)) {
        return false;
    }
    if (!hostport.empty() && hostport.front() == '[') {
        const auto close{hostport.find(']')};
        if (close == std::string_view::npos) {
            return false;
        }
        if (!validate_ipv6_literal(hostport.substr(1U, close - 1U))) {
            return false;
        }
        const auto rest{hostport.substr(close + 1U)};
        if (!rest.empty()) {
            if (rest.front() != ':') {
                return false;
            }
            for (std::size_t index{1U}; index < rest.size(); ++index) {
                if (rest[index] < '0' || rest[index] > '9') {
                    return false;
                }
            }
        }
        return true;
    }
    if (hostport.find('[') != std::string_view::npos ||
        hostport.find(']') != std::string_view::npos) {
        return false;
    }
    return validate_uri_chars(hostport, uri_authority_char);
}

[[nodiscard]] auto validate_path_suffix(std::string_view suffix,
                                        bool path_must_start_slash) noexcept
    -> bool {
    const auto hash{suffix.find('#')};
    if (hash != std::string_view::npos) {
        if (!validate_uri_chars(suffix.substr(hash + 1U),
                                uri_query_fragment_char)) {
            return false;
        }
    }
    const auto before_fragment{suffix.substr(0, hash)};
    const auto question{before_fragment.find('?')};
    if (question != std::string_view::npos) {
        if (!validate_uri_chars(before_fragment.substr(question + 1U),
                                uri_query_fragment_char)) {
            return false;
        }
    }
    const auto path_part{before_fragment.substr(0, question)};
    if (!path_part.empty()) {
        if (path_must_start_slash && path_part.front() != '/') {
            return false;
        }
        if (!validate_uri_chars(path_part, uri_path_char)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] auto is_valid_untrusted_url(std::string_view url) -> bool {
    if (url.empty()) {
        return false;
    }
    const auto colon{url.find(':')};
    if (colon == std::string_view::npos || colon == 0U ||
        colon + 1U >= url.size()) {
        return false;
    }
    if (!ascii_alnum(url.front()) ||
        !((url.front() >= 'a' && url.front() <= 'z') ||
          (url.front() >= 'A' && url.front() <= 'Z'))) {
        return false;
    }
    for (std::size_t index{1U}; index < colon; ++index) {
        const char character{url[index]};
        if (!(ascii_alnum(character) || character == '+' || character == '-' ||
              character == '.')) {
            return false;
        }
    }
    std::string scheme{url.substr(0, colon)};
    for (char &character : scheme) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    if (scheme != "http" && scheme != "https") {
        return false;
    }
    const auto rest{url.substr(colon + 1U)};
    if (rest.starts_with("//")) {
        const auto after{rest.substr(2U)};
        const auto delimiter{after.find_first_of("/?#")};
        const auto authority{after.substr(0, delimiter)};
        const auto tail{delimiter == std::string_view::npos
                            ? std::string_view{}
                            : after.substr(delimiter)};
        if (authority.empty() && tail.empty()) {
            return false;
        }
        if (!validate_authority(authority)) {
            return false;
        }
        return validate_path_suffix(tail, true);
    }
    return validate_path_suffix(rest, false);
}

[[nodiscard]] auto is_allowed_chat_string(std::string_view text) -> bool {
    std::size_t position{0};
    while (position < text.size()) {
        const auto lead{static_cast<unsigned char>(text[position])};
        std::uint32_t code_point{0};
        std::size_t length{1};
        if (lead < 0x80U) {
            code_point = lead;
            length = 1;
        } else if ((lead & 0xE0U) == 0xC0U) {
            code_point =
                ((lead & 0x1FU) << 6U) |
                (static_cast<unsigned char>(text[position + 1]) & 0x3FU);
            length = 2;
        } else {
            code_point =
                ((lead & 0x0FU) << 12U) |
                ((static_cast<unsigned char>(text[position + 1]) & 0x3FU)
                 << 6U) |
                (static_cast<unsigned char>(text[position + 2]) & 0x3FU);
            length = 3;
        }
        if (code_point == 167U || code_point < 32U || code_point == 127U) {
            return false;
        }
        position += length;
    }
    return true;
}

// --- shared NBT value helpers ---------------------------------------------

using fields_map = nbt::compound;

[[nodiscard]] auto find_field(const fields_map &fields, std::string_view name)
    -> const nbt::value * {
    const auto found{fields.find(name)};
    return found == fields.end() ? nullptr : &found->second;
}

[[nodiscard]] auto wrapper_value(const nbt::value &value)
    -> const nbt::value * {
    const auto *compound{value.as_compound()};
    if (compound == nullptr || compound->size() != 1U) {
        return nullptr;
    }
    const auto found{compound->find("")};
    return found == compound->end() ? nullptr : &found->second;
}

[[nodiscard]] auto unwrap_list_element(const nbt::value &value)
    -> const nbt::value & {
    if (value.type() == nbt::tag_type::compound) {
        if (const auto *inner{wrapper_value(value)}) {
            return *inner;
        }
    }
    return value;
}

[[nodiscard]] auto as_string(const nbt::value &value, std::string_view field)
    -> result<std::string> {
    const auto text{value.as_string()};
    if (!text) {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("text_component: {} must be a string", field))};
    }
    return std::string{*text};
}

[[nodiscard]] auto as_bool(const nbt::value &value, std::string_view field)
    -> result<bool> {
    if (const auto number = value.as_byte()) {
        return *number != 0;
    }
    if (const auto number = value.as_short()) {
        return *number != 0;
    }
    if (const auto number = value.as_int()) {
        return *number != 0;
    }
    if (const auto number = value.as_long()) {
        return *number != 0;
    }
    if (const auto number = value.as_float()) {
        return *number != 0.0F;
    }
    if (const auto number = value.as_double()) {
        return *number != 0.0;
    }
    return std::unexpected{
        make_error(error_code::parse_error,
                   fmt::format("text_component: {} must be a boolean", field))};
}

[[nodiscard]] auto java_int_from_double(double value) noexcept -> std::int32_t {
    if (std::isnan(value)) {
        return 0;
    }
    if (value >=
        static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
        return std::numeric_limits<std::int32_t>::max();
    }
    if (value <=
        static_cast<double>(std::numeric_limits<std::int32_t>::min())) {
        return std::numeric_limits<std::int32_t>::min();
    }
    return static_cast<std::int32_t>(value);
}

[[nodiscard]] auto as_int32(const nbt::value &value, std::string_view field)
    -> result<std::int32_t> {
    if (const auto number = value.as_byte()) {
        return static_cast<std::int32_t>(*number);
    }
    if (const auto number = value.as_short()) {
        return static_cast<std::int32_t>(*number);
    }
    if (const auto number = value.as_int()) {
        return *number;
    }
    if (const auto number = value.as_long()) {
        return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(*number));
    }
    if (const auto number = value.as_float()) {
        return java_int_from_double(static_cast<double>(*number));
    }
    if (const auto number = value.as_double()) {
        return java_int_from_double(*number);
    }
    return std::unexpected{
        make_error(error_code::parse_error,
                   fmt::format("text_component: {} must be a number", field))};
}

[[nodiscard]] auto as_float_number(const nbt::value &value,
                                   std::string_view field) -> result<float> {
    if (const auto number = value.as_byte()) {
        return static_cast<float>(*number);
    }
    if (const auto number = value.as_short()) {
        return static_cast<float>(*number);
    }
    if (const auto number = value.as_int()) {
        return static_cast<float>(*number);
    }
    if (const auto number = value.as_long()) {
        return static_cast<float>(*number);
    }
    if (const auto number = value.as_float()) {
        return *number;
    }
    if (const auto number = value.as_double()) {
        return static_cast<float>(*number);
    }
    return std::unexpected{
        make_error(error_code::parse_error,
                   fmt::format("text_component: {} must be a number", field))};
}

[[nodiscard]] auto floor_channel(float value) -> std::int32_t {
    const float scaled{value * 255.0F};
    if (scaled != scaled) {
        return 0;
    }
    if (scaled <=
        static_cast<float>(std::numeric_limits<std::int32_t>::min())) {
        return std::numeric_limits<std::int32_t>::min();
    }
    if (scaled >=
        static_cast<float>(std::numeric_limits<std::int32_t>::max())) {
        return std::numeric_limits<std::int32_t>::max();
    }
    return static_cast<std::int32_t>(std::floor(scaled));
}

[[nodiscard]] auto as_shadow_color(const nbt::value &value)
    -> result<std::int32_t> {
    const auto *list{value.as_list()};
    if (list == nullptr) {
        return as_int32(value, "shadow_color");
    }
    if (list->items.size() != 4U) {
        return std::unexpected{make_error(
            error_code::parse_error,
            "text_component: shadow_color must be an int or four floats")};
    }
    std::array<std::int32_t, 4> channels{};
    for (std::size_t index{0}; index < channels.size(); ++index) {
        auto component{as_float_number(unwrap_list_element(list->items[index]),
                                       "shadow_color")};
        if (!component) {
            return std::unexpected{std::move(component.error())};
        }
        channels[index] = floor_channel(*component);
    }
    const auto alpha{static_cast<std::uint32_t>(channels[3]) & 0xFFU};
    const auto red{static_cast<std::uint32_t>(channels[0]) & 0xFFU};
    const auto green{static_cast<std::uint32_t>(channels[1]) & 0xFFU};
    const auto blue{static_cast<std::uint32_t>(channels[2]) & 0xFFU};
    const auto packed{(alpha << 24U) | (red << 16U) | (green << 8U) | blue};
    return std::bit_cast<std::int32_t>(packed);
}

[[nodiscard]] auto uuid_to_int_array(const uuid &value)
    -> std::vector<std::int32_t> {
    std::vector<std::int32_t> words(4U);
    for (std::size_t word{0}; word < words.size(); ++word) {
        const auto offset{word * 4U};
        const auto packed{
            (static_cast<std::uint32_t>(value.bytes[offset]) << 24U) |
            (static_cast<std::uint32_t>(value.bytes[offset + 1U]) << 16U) |
            (static_cast<std::uint32_t>(value.bytes[offset + 2U]) << 8U) |
            static_cast<std::uint32_t>(value.bytes[offset + 3U])};
        words[word] = std::bit_cast<std::int32_t>(packed);
    }
    return words;
}

[[nodiscard]] auto uuid_from_int_array(std::span<const std::int32_t> words)
    -> std::optional<uuid> {
    if (words.size() != 4U) {
        return std::nullopt;
    }
    uuid value{};
    for (std::size_t word{0}; word < words.size(); ++word) {
        const auto packed{std::bit_cast<std::uint32_t>(words[word])};
        const auto offset{word * 4U};
        value.bytes[offset] =
            static_cast<std::uint8_t>((packed >> 24U) & 0xFFU);
        value.bytes[offset + 1U] =
            static_cast<std::uint8_t>((packed >> 16U) & 0xFFU);
        value.bytes[offset + 2U] =
            static_cast<std::uint8_t>((packed >> 8U) & 0xFFU);
        value.bytes[offset + 3U] = static_cast<std::uint8_t>(packed & 0xFFU);
    }
    return value;
}

[[nodiscard]] auto parse_java_hex_long(std::string_view text)
    -> std::optional<std::uint64_t> {
    if (text.empty()) {
        return std::nullopt;
    }
    bool negative{false};
    std::size_t index{0};
    if (text.front() == '+' || text.front() == '-') {
        negative = text.front() == '-';
        ++index;
    }
    if (index >= text.size()) {
        return std::nullopt;
    }
    constexpr auto max_positive{0x7FFFFFFFFFFFFFFFULL};
    constexpr auto max_negative{0x8000000000000000ULL};
    const auto limit{negative ? max_negative : max_positive};
    std::uint64_t value{0};
    for (; index < text.size(); ++index) {
        const char character{text[index]};
        if (!is_hex_digit(character)) {
            return std::nullopt;
        }
        const auto nibble{character >= '0' && character <= '9' ? character - '0'
                          : character >= 'a' && character <= 'f'
                              ? character - 'a' + 10
                              : character - 'A' + 10};
        const auto digit{static_cast<std::uint64_t>(nibble)};
        if (value > (limit - digit) / 16U) {
            return std::nullopt;
        }
        value = value * 16U + digit;
    }
    return negative ? ~value + 1U : value;
}

[[nodiscard]] auto parse_java_uuid(std::string_view text)
    -> std::optional<uuid> {
    if (text.size() > 36U) {
        return std::nullopt;
    }
    std::array<std::string_view, 5> groups{};
    std::size_t cursor{0};
    for (std::size_t part{0}; part < 4U; ++part) {
        const auto hyphen{text.find('-', cursor)};
        if (hyphen == std::string_view::npos) {
            return std::nullopt;
        }
        groups[part] = text.substr(cursor, hyphen - cursor);
        cursor = hyphen + 1U;
    }
    if (text.find('-', cursor) != std::string_view::npos) {
        return std::nullopt;
    }
    groups[4] = text.substr(cursor);
    std::array<std::uint64_t, 5> values{};
    for (std::size_t part{0}; part < groups.size(); ++part) {
        auto value{parse_java_hex_long(groups[part])};
        if (!value) {
            return std::nullopt;
        }
        values[part] = *value;
    }
    const auto high{(values[0] & 0xFFFFFFFFULL) << 32U |
                    (values[1] & 0xFFFFULL) << 16U | (values[2] & 0xFFFFULL)};
    const auto low{(values[3] & 0xFFFFULL) << 48U |
                   (values[4] & 0xFFFFFFFFFFFFULL)};
    uuid result{};
    for (std::size_t index{0}; index < 8U; ++index) {
        const auto shift{56U - index * 8U};
        result.bytes[index] =
            static_cast<std::uint8_t>((high >> shift) & 0xFFU);
        result.bytes[8U + index] =
            static_cast<std::uint8_t>((low >> shift) & 0xFFU);
    }
    return result;
}

/// Encode a network list with Java's ListTag wrapping: homogeneous element
/// lists use the element type directly, mixed lists use TAG_Compound and wrap
/// non-compound (or wrapper-shaped compound) values under an empty key.
[[nodiscard]] auto make_network_list(std::vector<nbt::value> items)
    -> nbt::value {
    if (items.empty()) {
        return nbt::make_list(nbt::tag_type::end);
    }
    const auto first_type{items.front().type()};
    bool homogeneous{true};
    for (const auto &item : items) {
        if (item.type() != first_type) {
            homogeneous = false;
            break;
        }
    }
    if (homogeneous && first_type != nbt::tag_type::compound) {
        return nbt::make_list(first_type, std::move(items));
    }
    std::vector<nbt::value> wrapped;
    wrapped.reserve(items.size());
    for (auto &item : items) {
        if (item.type() == nbt::tag_type::compound) {
            const auto *compound{item.as_compound()};
            const bool is_wrapper{compound != nullptr &&
                                  compound->size() == 1U &&
                                  compound->contains("")};
            if (!is_wrapper) {
                wrapped.push_back(std::move(item));
                continue;
            }
        }
        nbt::compound wrapper;
        wrapper.emplace("", std::move(item));
        wrapped.push_back(nbt::make_compound(std::move(wrapper)));
    }
    return nbt::make_list(nbt::tag_type::compound, std::move(wrapped));
}

[[nodiscard]] auto validate_decoded_strings(const nbt::value &value) -> status {
    switch (value.type()) {
    case nbt::tag_type::string: {
        const auto text{value.as_string()};
        if (!text || !is_nbt_text(*text)) {
            return parse_failure(
                "text_component: string is not valid BMP UTF-8");
        }
        return status_ok();
    }
    case nbt::tag_type::list: {
        const auto *list{value.as_list()};
        if (list == nullptr) {
            return status_ok();
        }
        for (const auto &item : list->items) {
            if (auto status{validate_decoded_strings(item)}; !status) {
                return status;
            }
        }
        return status_ok();
    }
    case nbt::tag_type::compound: {
        const auto *compound{value.as_compound()};
        if (compound == nullptr) {
            return status_ok();
        }
        for (const auto &[key, child] : *compound) {
            if (!is_nbt_text(key)) {
                return parse_failure(
                    "text_component: nbt field name is not valid BMP UTF-8");
            }
            if (auto status{validate_decoded_strings(child)}; !status) {
                return status;
            }
        }
        return status_ok();
    }
    default:
        return status_ok();
    }
}

[[nodiscard]] auto style_is_empty(const text_style &style) -> bool {
    return !style.color && !style.shadow_color && !style.bold &&
           !style.italic && !style.underlined && !style.strikethrough &&
           !style.obfuscated && !style.click_event && !style.hover_event &&
           !style.insertion && !style.font;
}

struct encode_state {
    std::size_t nodes{0};
};

struct decode_state {
    std::size_t nodes{0};
};

[[nodiscard]] auto build_click_event(const text_click_event &event)
    -> result<nbt::value> {
    nbt::compound fields;
    const text_identifier empty_identifier{};
    auto add_action = [&](std::string_view action) {
        fields.emplace("action", nbt::make_string(std::string{action}));
    };
    const auto check_only = [&](bool extra_url, bool extra_command,
                                bool extra_value, bool extra_id,
                                bool extra_dialog, bool extra_page) -> status {
        if ((!extra_url && !event.url.empty()) ||
            (!extra_command && !event.command.empty()) ||
            (!extra_value && !event.value.empty()) ||
            (!extra_id && event.id != empty_identifier) ||
            (!extra_dialog && event.dialog != empty_identifier) ||
            (!extra_page && event.page != 0U)) {
            return invalid_argument(
                "text_component: click event has fields that do not belong "
                "to the selected action");
        }
        return status_ok();
    };
    switch (event.action) {
    case text_click_action::open_url:
        if (auto status{check_only(true, false, false, false, false, false)};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (auto status{check_encode_text(event.url, "click url")}; !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (!is_valid_untrusted_url(event.url)) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "text_component: click url must be a valid http or https URI")};
        }
        add_action("open_url");
        fields.emplace("url", nbt::make_string(event.url));
        break;
    case text_click_action::open_file:
        return std::unexpected{make_error(
            error_code::unsupported,
            "text_component: open_file click events are not allowed")};
    case text_click_action::run_command:
    case text_click_action::suggest_command:
        if (auto status{check_only(false, true, false, false, false, false)};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (auto status{check_encode_text(event.command, "click command")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (!is_allowed_chat_string(event.command)) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "text_component: click command contains a disallowed "
                "character")};
        }
        add_action(event.action == text_click_action::run_command
                       ? "run_command"
                       : "suggest_command");
        fields.emplace("command", nbt::make_string(event.command));
        break;
    case text_click_action::show_dialog:
        if (auto status{check_only(false, false, false, false, true, false)};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (auto status{check_identifier(event.dialog, "click dialog")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        add_action("show_dialog");
        fields.emplace("dialog", nbt::make_string(event.dialog.to_string()));
        break;
    case text_click_action::change_page:
        if (auto status{check_only(false, false, false, false, false, true)};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (event.page == 0U ||
            event.page > static_cast<std::uint32_t>(
                             std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           "text_component: click page must be positive")};
        }
        add_action("change_page");
        fields.emplace("page",
                       nbt::make_int(static_cast<std::int32_t>(event.page)));
        break;
    case text_click_action::copy_to_clipboard:
        if (auto status{check_only(false, false, true, false, false, false)};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (auto status{check_encode_text(event.value, "click value")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        add_action("copy_to_clipboard");
        fields.emplace("value", nbt::make_string(event.value));
        break;
    case text_click_action::custom:
        if (auto status{check_only(false, false, false, true, false, false)};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (auto status{check_identifier(event.id, "click id")}; !status) {
            return std::unexpected{std::move(status.error())};
        }
        add_action("custom");
        fields.emplace("id", nbt::make_string(event.id.to_string()));
        break;
    default:
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "text_component: unknown click event action")};
    }
    return nbt::make_compound(std::move(fields));
}

[[nodiscard]] auto build_hover_event(const text_hover_event &event,
                                     std::uint32_t depth, encode_state &state)
    -> result<nbt::value>;

[[nodiscard]] auto build_style(fields_map &fields, const text_style &style,
                               std::uint32_t depth, encode_state &state)
    -> status {
    if (style.color) {
        std::string text;
        if (const auto *named{
                std::get_if<named_text_color>(&style.color->value)}) {
            const auto name{color_name(*named)};
            if (!name) {
                return invalid_argument(
                    "text_component: named color is out of range");
            }
            text = std::string{*name};
        } else {
            const auto rgb{std::get<std::uint32_t>(style.color->value)};
            if (rgb > 0xFFFFFFU) {
                return invalid_argument(
                    "text_component: RGB color exceeds 24 bits");
            }
            text = fmt::format("#{:06X}", rgb);
        }
        fields.emplace("color", nbt::make_string(std::move(text)));
    }
    if (style.shadow_color) {
        fields.emplace("shadow_color", nbt::make_int(*style.shadow_color));
    }
    auto add_bool = [&](std::string_view name,
                        const std::optional<bool> &flag) -> status {
        if (!flag) {
            return status_ok();
        }
        fields.emplace(std::string{name},
                       nbt::make_byte(static_cast<std::int8_t>(*flag ? 1 : 0)));
        return status_ok();
    };
    if (auto status{add_bool("bold", style.bold)}; !status) {
        return status;
    }
    if (auto status{add_bool("italic", style.italic)}; !status) {
        return status;
    }
    if (auto status{add_bool("underlined", style.underlined)}; !status) {
        return status;
    }
    if (auto status{add_bool("strikethrough", style.strikethrough)}; !status) {
        return status;
    }
    if (auto status{add_bool("obfuscated", style.obfuscated)}; !status) {
        return status;
    }
    if (style.click_event) {
        auto event{build_click_event(*style.click_event)};
        if (!event) {
            return std::unexpected{std::move(event.error())};
        }
        fields.emplace("click_event", std::move(*event));
    }
    if (style.hover_event) {
        auto event{build_hover_event(*style.hover_event, depth, state)};
        if (!event) {
            return std::unexpected{std::move(event.error())};
        }
        fields.emplace("hover_event", std::move(*event));
    }
    if (style.insertion) {
        if (auto status{check_encode_text(*style.insertion, "insertion")};
            !status) {
            return status;
        }
        fields.emplace("insertion", nbt::make_string(*style.insertion));
    }
    if (style.font) {
        if (auto status{check_identifier(*style.font, "font")}; !status) {
            return status;
        }
        fields.emplace("font", nbt::make_string(style.font->to_string()));
    }
    return status_ok();
}

[[nodiscard]] auto component_to_nbt(const text_component &value,
                                    std::uint32_t depth, encode_state &state)
    -> result<nbt::value>;

[[nodiscard]] auto argument_to_nbt(const text_argument &argument,
                                   std::uint32_t depth, encode_state &state)
    -> result<nbt::value> {
    return std::visit(
        [&](const auto &alternative) -> result<nbt::value> {
            using alternative_type = std::decay_t<decltype(alternative)>;
            if constexpr (std::is_same_v<alternative_type, std::string>) {
                if (auto status{
                        check_encode_text(alternative, "with argument")};
                    !status) {
                    return std::unexpected{std::move(status.error())};
                }
                return nbt::make_string(alternative);
            } else if constexpr (std::is_same_v<alternative_type, bool>) {
                return nbt::make_byte(
                    static_cast<std::int8_t>(alternative ? 1 : 0));
            } else if constexpr (std::is_same_v<alternative_type,
                                                std::int8_t>) {
                return nbt::make_byte(alternative);
            } else if constexpr (std::is_same_v<alternative_type,
                                                std::int16_t>) {
                return nbt::make_short(alternative);
            } else if constexpr (std::is_same_v<alternative_type,
                                                std::int32_t>) {
                return nbt::make_int(alternative);
            } else if constexpr (std::is_same_v<alternative_type,
                                                std::int64_t>) {
                return nbt::make_long(alternative);
            } else if constexpr (std::is_same_v<alternative_type, float>) {
                return nbt::make_float(alternative);
            } else if constexpr (std::is_same_v<alternative_type, double>) {
                return nbt::make_double(alternative);
            } else if constexpr (std::is_same_v<alternative_type,
                                                text_component_ref>) {
                if (!alternative.has_value()) {
                    return std::unexpected{make_error(
                        error_code::invalid_argument,
                        "text_component: with argument has an empty component "
                        "reference")};
                }
                return component_to_nbt(*alternative, depth + 1U, state);
            }
        },
        argument.value);
}

[[nodiscard]] auto build_hover_event(const text_hover_event &event,
                                     std::uint32_t depth, encode_state &state)
    -> result<nbt::value> {
    nbt::compound fields;
    auto add_action = [&](std::string_view action) {
        fields.emplace("action", nbt::make_string(std::string{action}));
    };
    const text_identifier empty_identifier{};
    switch (event.action) {
    case text_hover_action::show_text: {
        if (!event.text.has_value() || event.id != empty_identifier ||
            event.count != 1U || event.entity_uuid != uuid{} ||
            event.name.has_value()) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "text_component: show_text requires only a text component")};
        }
        auto child{component_to_nbt(*event.text, depth + 1U, state)};
        if (!child) {
            return std::unexpected{std::move(child.error())};
        }
        add_action("show_text");
        fields.emplace("value", std::move(*child));
        break;
    }
    case text_hover_action::show_item:
        if (event.text.has_value() || event.entity_uuid != uuid{} ||
            event.name.has_value() || event.count == 0U || event.count > 99U) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           "text_component: show_item fields are invalid")};
        }
        if (auto status{check_identifier(event.id, "hover item id")}; !status) {
            return std::unexpected{std::move(status.error())};
        }
        add_action("show_item");
        fields.emplace("id", nbt::make_string(event.id.to_string()));
        if (event.count != 1U) {
            fields.emplace(
                "count", nbt::make_int(static_cast<std::int32_t>(event.count)));
        }
        break;
    case text_hover_action::show_entity:
        if (event.text.has_value() || event.count != 1U) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           "text_component: show_entity fields are invalid")};
        }
        if (auto status{check_identifier(event.id, "hover entity id")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        add_action("show_entity");
        fields.emplace("id", nbt::make_string(event.id.to_string()));
        fields.emplace(
            "uuid", nbt::make_int_array(uuid_to_int_array(event.entity_uuid)));
        if (event.name) {
            if (!event.name->has_value()) {
                return std::unexpected{make_error(
                    error_code::invalid_argument,
                    "text_component: hover entity name is an empty component "
                    "reference")};
            }
            auto child{component_to_nbt(**event.name, depth + 1U, state)};
            if (!child) {
                return std::unexpected{std::move(child.error())};
            }
            fields.emplace("name", std::move(*child));
        }
        break;
    default:
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "text_component: unknown hover event action")};
    }
    return nbt::make_compound(std::move(fields));
}

[[nodiscard]] auto component_to_nbt(const text_component &value,
                                    std::uint32_t depth, encode_state &state)
    -> result<nbt::value> {
    if (depth > max_text_component_depth) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "text_component: nesting is too deep")};
    }
    ++state.nodes;
    if (state.nodes > max_text_component_nodes) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "text_component: too many component nodes")};
    }
    std::size_t variants{0};
    if (value.translatable) {
        ++variants;
    }
    if (value.keybind) {
        ++variants;
    }
    if (value.score) {
        ++variants;
    }
    if (value.selector) {
        ++variants;
    }
    if (value.nbt) {
        ++variants;
    }
    if (variants > 1U || (variants != 0U && !value.text.empty())) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            "text_component: component selects multiple content variants")};
    }
    const bool literal{variants == 0U};
    if (literal) {
        if (auto status{check_encode_text(value.text, "text")}; !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (value.extra.empty() && style_is_empty(value.style)) {
            return nbt::make_string(value.text);
        }
    }
    nbt::compound fields;
    if (literal) {
        fields.emplace("text", nbt::make_string(value.text));
    } else if (value.translatable) {
        const auto &content{*value.translatable};
        if (auto status{check_encode_text(content.key, "translate")}; !status) {
            return std::unexpected{std::move(status.error())};
        }
        fields.emplace("translate", nbt::make_string(content.key));
        if (content.fallback) {
            if (auto status{check_encode_text(*content.fallback, "fallback")};
                !status) {
                return std::unexpected{std::move(status.error())};
            }
            fields.emplace("fallback", nbt::make_string(*content.fallback));
        }
        if (content.with.size() > max_text_component_list_size) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "text_component: with list exceeds the element limit")};
        }
        if (!content.with.empty()) {
            std::vector<nbt::value> arguments;
            arguments.reserve(content.with.size());
            for (const auto &argument : content.with) {
                auto node{argument_to_nbt(argument, depth, state)};
                if (!node) {
                    return std::unexpected{std::move(node.error())};
                }
                arguments.push_back(std::move(*node));
            }
            fields.emplace("with", make_network_list(std::move(arguments)));
        }
    } else if (value.keybind) {
        if (auto status{check_encode_text(*value.keybind, "keybind")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        fields.emplace("keybind", nbt::make_string(*value.keybind));
    } else if (value.score) {
        if (auto status{check_encode_text(value.score->name, "score name")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (auto status{
                check_encode_text(value.score->objective, "score objective")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        nbt::compound inner;
        inner.emplace("name", nbt::make_string(value.score->name));
        inner.emplace("objective", nbt::make_string(value.score->objective));
        fields.emplace("score", nbt::make_compound(std::move(inner)));
    } else if (value.selector) {
        if (auto status{
                check_encode_text(value.selector->selector, "selector")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        fields.emplace("selector", nbt::make_string(value.selector->selector));
        if (value.selector->separator) {
            if (!value.selector->separator->has_value()) {
                return std::unexpected{make_error(
                    error_code::invalid_argument,
                    "text_component: selector separator is an empty component "
                    "reference")};
            }
            auto child{component_to_nbt(**value.selector->separator, depth + 1U,
                                        state)};
            if (!child) {
                return std::unexpected{std::move(child.error())};
            }
            fields.emplace("separator", std::move(*child));
        }
    } else if (value.nbt) {
        const auto &content{*value.nbt};
        if (auto status{check_encode_text(content.path, "nbt")}; !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (content.interpret && content.plain) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "text_component: interpret and plain cannot both be true")};
        }
        fields.emplace("nbt", nbt::make_string(content.path));
        if (content.interpret) {
            fields.emplace("interpret", nbt::make_byte(1));
        }
        if (content.plain) {
            fields.emplace("plain", nbt::make_byte(1));
        }
        const std::size_t sources{
            static_cast<std::size_t>(content.entity.has_value()) +
            static_cast<std::size_t>(content.block.has_value()) +
            static_cast<std::size_t>(content.storage.has_value())};
        if (sources != 1U) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "text_component: nbt content requires exactly one data "
                "source")};
        }
        if (content.entity) {
            if (auto status{check_encode_text(*content.entity, "nbt entity")};
                !status) {
                return std::unexpected{std::move(status.error())};
            }
            fields.emplace("entity", nbt::make_string(*content.entity));
        } else if (content.block) {
            if (auto status{check_encode_text(*content.block, "nbt block")};
                !status) {
                return std::unexpected{std::move(status.error())};
            }
            fields.emplace("block", nbt::make_string(*content.block));
        } else {
            if (auto status{check_identifier(*content.storage, "nbt storage")};
                !status) {
                return std::unexpected{std::move(status.error())};
            }
            fields.emplace("storage",
                           nbt::make_string(content.storage->to_string()));
        }
        if (content.separator) {
            if (!content.separator->has_value()) {
                return std::unexpected{make_error(
                    error_code::invalid_argument,
                    "text_component: nbt separator is an empty component "
                    "reference")};
            }
            auto child{
                component_to_nbt(**content.separator, depth + 1U, state)};
            if (!child) {
                return std::unexpected{std::move(child.error())};
            }
            fields.emplace("separator", std::move(*child));
        }
    }
    if (auto status{build_style(fields, value.style, depth, state)}; !status) {
        return std::unexpected{std::move(status.error())};
    }
    if (!value.extra.empty()) {
        if (value.extra.size() > max_text_component_list_size) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "text_component: extra list exceeds the element limit")};
        }
        std::vector<nbt::value> siblings;
        siblings.reserve(value.extra.size());
        for (const auto &child : value.extra) {
            auto node{component_to_nbt(child, depth + 1U, state)};
            if (!node) {
                return std::unexpected{std::move(node.error())};
            }
            siblings.push_back(std::move(*node));
        }
        fields.emplace("extra", make_network_list(std::move(siblings)));
    }
    return nbt::make_compound(std::move(fields));
}

[[nodiscard]] auto
check_fields_allowed(const fields_map &fields,
                     std::initializer_list<std::string_view> allowed,
                     std::string_view context) -> status {
    for (const auto &[name, value] : fields) {
        static_cast<void>(value);
        bool known{false};
        for (const auto option : allowed) {
            if (name == option) {
                known = true;
                break;
            }
        }
        if (!known) {
            return parse_failure(fmt::format(
                "text_component: unknown field '{}' in {}", name, context));
        }
    }
    return status_ok();
}

[[nodiscard]] auto decode_click_event(const nbt::value &value)
    -> result<text_click_event> {
    const auto *compound{value.as_compound()};
    if (compound == nullptr) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       "text_component: click_event must be a compound")};
    }
    const auto &fields{*compound};
    const auto *action_value{find_field(fields, "action")};
    if (action_value == nullptr) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       "text_component: click_event is missing action")};
    }
    auto action{as_string(*action_value, "click action")};
    if (!action) {
        return std::unexpected{std::move(action.error())};
    }
    text_click_event event{};
    if (*action == "open_url") {
        if (auto status{
                check_fields_allowed(fields, {"action", "url"}, "click_event")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        const auto *url_value{find_field(fields, "url")};
        if (url_value == nullptr) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: open_url click event is missing url")};
        }
        auto url{as_string(*url_value, "click url")};
        if (!url) {
            return std::unexpected{std::move(url.error())};
        }
        if (!is_valid_untrusted_url(*url)) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: click url must be a valid http or https URI")};
        }
        event.action = text_click_action::open_url;
        event.url = std::move(*url);
    } else if (*action == "open_file") {
        return std::unexpected{make_error(
            error_code::unsupported,
            "text_component: open_file click events are not allowed")};
    } else if (*action == "run_command" || *action == "suggest_command") {
        if (auto status{check_fields_allowed(fields, {"action", "command"},
                                             "click_event")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        const auto *command_value{find_field(fields, "command")};
        if (command_value == nullptr) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: command click event is missing command")};
        }
        auto command{as_string(*command_value, "click command")};
        if (!command) {
            return std::unexpected{std::move(command.error())};
        }
        if (!is_allowed_chat_string(*command)) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: click command contains a disallowed "
                "character")};
        }
        event.action = *action == "run_command"
                           ? text_click_action::run_command
                           : text_click_action::suggest_command;
        event.command = std::move(*command);
    } else if (*action == "show_dialog") {
        if (auto status{check_fields_allowed(fields, {"action", "dialog"},
                                             "click_event")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        const auto *dialog_value{find_field(fields, "dialog")};
        if (dialog_value == nullptr) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: show_dialog click event is missing dialog")};
        }
        if (dialog_value->type() == nbt::tag_type::compound) {
            return std::unexpected{make_error(
                error_code::unsupported,
                "text_component: inline dialog click events are not modelled")};
        }
        auto dialog_text{as_string(*dialog_value, "click dialog")};
        if (!dialog_text) {
            return std::unexpected{std::move(dialog_text.error())};
        }
        auto dialog{parse_identifier(*dialog_text, "click dialog")};
        if (!dialog) {
            return std::unexpected{std::move(dialog.error())};
        }
        event.action = text_click_action::show_dialog;
        event.dialog = std::move(*dialog);
    } else if (*action == "change_page") {
        if (auto status{check_fields_allowed(fields, {"action", "page"},
                                             "click_event")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        const auto *page_value{find_field(fields, "page")};
        if (page_value == nullptr) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: change_page click event is missing page")};
        }
        auto page{as_int32(*page_value, "click page")};
        if (!page) {
            return std::unexpected{std::move(page.error())};
        }
        if (*page <= 0) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: click page must be positive")};
        }
        event.action = text_click_action::change_page;
        event.page = static_cast<std::uint32_t>(*page);
    } else if (*action == "copy_to_clipboard") {
        if (auto status{check_fields_allowed(fields, {"action", "value"},
                                             "click_event")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        const auto *text_value{find_field(fields, "value")};
        if (text_value == nullptr) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: copy_to_clipboard click event is missing "
                "value")};
        }
        auto text{as_string(*text_value, "click value")};
        if (!text) {
            return std::unexpected{std::move(text.error())};
        }
        event.action = text_click_action::copy_to_clipboard;
        event.value = std::move(*text);
    } else if (*action == "custom") {
        if (auto status{check_fields_allowed(
                fields, {"action", "id", "payload"}, "click_event")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        const auto *id_value{find_field(fields, "id")};
        if (id_value == nullptr) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: custom click event is missing id")};
        }
        auto id_text{as_string(*id_value, "click id")};
        if (!id_text) {
            return std::unexpected{std::move(id_text.error())};
        }
        auto id{parse_identifier(*id_text, "click id")};
        if (!id) {
            return std::unexpected{std::move(id.error())};
        }
        if (find_field(fields, "payload") != nullptr) {
            return std::unexpected{make_error(
                error_code::unsupported,
                "text_component: custom click event payloads are not "
                "modelled")};
        }
        event.action = text_click_action::custom;
        event.id = std::move(*id);
    } else {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("text_component: unknown click event action '{}'",
                        *action))};
    }
    return event;
}

[[nodiscard]] auto nbt_to_component(const nbt::value &value,
                                    std::uint32_t depth, decode_state &state)
    -> result<text_component>;

[[nodiscard]] auto decode_hover_event(const nbt::value &value,
                                      std::uint32_t depth, decode_state &state)
    -> result<text_hover_event> {
    const auto *compound{value.as_compound()};
    if (compound == nullptr) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       "text_component: hover_event must be a compound")};
    }
    const auto &fields{*compound};
    const auto *action_value{find_field(fields, "action")};
    if (action_value == nullptr) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       "text_component: hover_event is missing action")};
    }
    auto action{as_string(*action_value, "hover action")};
    if (!action) {
        return std::unexpected{std::move(action.error())};
    }
    text_hover_event event{};
    if (*action == "show_text") {
        if (auto status{check_fields_allowed(fields, {"action", "value"},
                                             "hover_event")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        const auto *value_field{find_field(fields, "value")};
        if (value_field == nullptr) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: show_text hover event is missing value")};
        }
        auto child{nbt_to_component(*value_field, depth + 1U, state)};
        if (!child) {
            return std::unexpected{std::move(child.error())};
        }
        event.action = text_hover_action::show_text;
        event.text = text_component_ref{std::move(*child)};
    } else if (*action == "show_item") {
        if (auto status{check_fields_allowed(
                fields, {"action", "id", "count", "components"},
                "hover_event")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        const auto *id_value{find_field(fields, "id")};
        if (id_value == nullptr) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: show_item hover event is missing id")};
        }
        auto id_text{as_string(*id_value, "hover item id")};
        if (!id_text) {
            return std::unexpected{std::move(id_text.error())};
        }
        auto id{parse_identifier(*id_text, "hover item id")};
        if (!id) {
            return std::unexpected{std::move(id.error())};
        }
        std::uint32_t count{1U};
        if (const auto *count_value{find_field(fields, "count")}) {
            auto parsed{as_int32(*count_value, "hover item count")};
            if (!parsed) {
                return std::unexpected{std::move(parsed.error())};
            }
            if (*parsed < 1 || *parsed > 99) {
                return std::unexpected{make_error(
                    error_code::parse_error,
                    "text_component: hover item count must be in 1..99")};
            }
            count = static_cast<std::uint32_t>(*parsed);
        }
        if (const auto *components{find_field(fields, "components")}) {
            const auto *component_fields{components->as_compound()};
            if (component_fields == nullptr) {
                return std::unexpected{make_error(
                    error_code::parse_error,
                    "text_component: hover item components must be a "
                    "compound")};
            }
            if (!component_fields->empty()) {
                return std::unexpected{make_error(
                    error_code::unsupported,
                    "text_component: hover item component patches are not "
                    "modelled")};
            }
        }
        event.action = text_hover_action::show_item;
        event.id = std::move(*id);
        event.count = count;
    } else if (*action == "show_entity") {
        if (auto status{check_fields_allowed(
                fields, {"action", "id", "uuid", "name"}, "hover_event")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        const auto *id_value{find_field(fields, "id")};
        if (id_value == nullptr) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: show_entity hover event is missing id")};
        }
        auto id_text{as_string(*id_value, "hover entity id")};
        if (!id_text) {
            return std::unexpected{std::move(id_text.error())};
        }
        auto id{parse_identifier(*id_text, "hover entity id")};
        if (!id) {
            return std::unexpected{std::move(id.error())};
        }
        const auto *uuid_value{find_field(fields, "uuid")};
        if (uuid_value == nullptr) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: show_entity hover event is missing uuid")};
        }
        std::optional<uuid> parsed_uuid{};
        if (const auto words{uuid_value->as_int_array()}) {
            parsed_uuid = uuid_from_int_array(*words);
        } else if (const auto text{uuid_value->as_string()}) {
            parsed_uuid = parse_java_uuid(*text);
        }
        if (!parsed_uuid) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: hover entity uuid must be a four-int array "
                "or a uuid string")};
        }
        event.action = text_hover_action::show_entity;
        event.id = std::move(*id);
        event.entity_uuid = *parsed_uuid;
        if (const auto *name_value{find_field(fields, "name")}) {
            auto child{nbt_to_component(*name_value, depth + 1U, state)};
            if (!child) {
                return std::unexpected{std::move(child.error())};
            }
            event.name = text_component_ref{std::move(*child)};
        }
    } else {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("text_component: unknown hover event action '{}'",
                        *action))};
    }
    return event;
}

[[nodiscard]] auto parse_style(const fields_map &fields, text_style &style,
                               std::uint32_t depth, decode_state &state)
    -> status {
    if (const auto *value{find_field(fields, "color")}) {
        auto text{as_string(*value, "color")};
        if (!text) {
            return std::unexpected{std::move(text.error())};
        }
        auto color{parse_color(*text)};
        if (!color) {
            return std::unexpected{std::move(color.error())};
        }
        style.color = *color;
    }
    if (const auto *value{find_field(fields, "shadow_color")}) {
        auto shadow{as_shadow_color(*value)};
        if (!shadow) {
            return std::unexpected{std::move(shadow.error())};
        }
        style.shadow_color = *shadow;
    }
    auto read_bool = [&](std::string_view name,
                         std::optional<bool> &target) -> status {
        if (const auto *value{find_field(fields, name)}) {
            auto flag{as_bool(*value, name)};
            if (!flag) {
                return std::unexpected{std::move(flag.error())};
            }
            target = *flag;
        }
        return status_ok();
    };
    if (auto status{read_bool("bold", style.bold)}; !status) {
        return status;
    }
    if (auto status{read_bool("italic", style.italic)}; !status) {
        return status;
    }
    if (auto status{read_bool("underlined", style.underlined)}; !status) {
        return status;
    }
    if (auto status{read_bool("strikethrough", style.strikethrough)}; !status) {
        return status;
    }
    if (auto status{read_bool("obfuscated", style.obfuscated)}; !status) {
        return status;
    }
    if (const auto *value{find_field(fields, "click_event")}) {
        auto event{decode_click_event(*value)};
        if (!event) {
            return std::unexpected{std::move(event.error())};
        }
        style.click_event = std::move(*event);
    }
    if (const auto *value{find_field(fields, "hover_event")}) {
        auto event{decode_hover_event(*value, depth, state)};
        if (!event) {
            return std::unexpected{std::move(event.error())};
        }
        style.hover_event = std::move(*event);
    }
    if (const auto *value{find_field(fields, "insertion")}) {
        auto text{as_string(*value, "insertion")};
        if (!text) {
            return std::unexpected{std::move(text.error())};
        }
        style.insertion = std::move(*text);
    }
    if (const auto *value{find_field(fields, "font")}) {
        auto text{as_string(*value, "font")};
        if (!text) {
            return std::unexpected{std::move(text.error())};
        }
        auto font{parse_identifier(*text, "font")};
        if (!font) {
            return std::unexpected{std::move(font.error())};
        }
        style.font = std::move(*font);
    }
    return status_ok();
}

[[nodiscard]] auto decode_argument(const nbt::value &value, std::uint32_t depth,
                                   decode_state &state)
    -> result<text_argument> {
    switch (value.type()) {
    case nbt::tag_type::byte:
        return text_argument{*value.as_byte()};
    case nbt::tag_type::short_:
        return text_argument{*value.as_short()};
    case nbt::tag_type::int_:
        return text_argument{*value.as_int()};
    case nbt::tag_type::long_:
        return text_argument{*value.as_long()};
    case nbt::tag_type::float_:
        return text_argument{*value.as_float()};
    case nbt::tag_type::double_:
        return text_argument{*value.as_double()};
    case nbt::tag_type::string:
        return text_argument{std::string{*value.as_string()}};
    case nbt::tag_type::list:
    case nbt::tag_type::compound: {
        auto component{nbt_to_component(value, depth + 1U, state)};
        if (!component) {
            return std::unexpected{std::move(component.error())};
        }
        return text_argument{text_component_ref{std::move(*component)}};
    }
    default:
        return std::unexpected{make_error(
            error_code::parse_error,
            "text_component: with argument has an unsupported tag type")};
    }
}

[[nodiscard]] auto nbt_to_component(const nbt::value &value,
                                    std::uint32_t depth, decode_state &state)
    -> result<text_component> {
    if (depth > max_text_component_depth) {
        return std::unexpected{make_error(
            error_code::parse_error, "text_component: nesting is too deep")};
    }
    if (value.type() == nbt::tag_type::list) {
        const auto *list{value.as_list()};
        if (list == nullptr || list->items.empty()) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: component list must not be empty")};
        }
        auto first{nbt_to_component(unwrap_list_element(list->items.front()),
                                    depth, state)};
        if (!first) {
            return std::unexpected{std::move(first.error())};
        }
        if (first->extra.size() + list->items.size() - 1U >
            max_text_component_list_size) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: extra list exceeds the element limit")};
        }
        for (std::size_t index{1U}; index < list->items.size(); ++index) {
            auto sibling{nbt_to_component(
                unwrap_list_element(list->items[index]), depth + 1U, state)};
            if (!sibling) {
                return std::unexpected{std::move(sibling.error())};
            }
            first->extra.push_back(std::move(*sibling));
        }
        return first;
    }
    if (value.type() != nbt::tag_type::string &&
        value.type() != nbt::tag_type::compound) {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("text_component: tag type {} is not a component",
                        static_cast<std::uint8_t>(value.type())))};
    }
    ++state.nodes;
    if (state.nodes > max_text_component_nodes) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       "text_component: too many component nodes")};
    }
    if (value.type() == nbt::tag_type::string) {
        return text_component{.text = std::string{*value.as_string()}};
    }
    const auto *compound_value{value.as_compound()};
    if (compound_value == nullptr) {
        return std::unexpected{make_error(error_code::parse_error,
                                          "text_component: invalid compound")};
    }
    const auto &fields{*compound_value};
    std::optional<std::string> typed_name;
    if (const auto *type_field{find_field(fields, "type")}) {
        auto name{as_string(*type_field, "type")};
        if (!name) {
            return std::unexpected{std::move(name.error())};
        }
        if (*name == "object") {
            return std::unexpected{
                make_error(error_code::unsupported,
                           "text_component: object component is not modelled")};
        }
        typed_name = std::move(*name);
    } else if (find_field(fields, "sprite") != nullptr ||
               find_field(fields, "player") != nullptr) {
        return std::unexpected{
            make_error(error_code::unsupported,
                       "text_component: object component is not modelled")};
    }
    if (auto status{check_fields_allowed(
            fields,
            {"text",          "translate",  "fallback",    "with",
             "keybind",       "score",      "selector",    "nbt",
             "interpret",     "plain",      "entity",      "block",
             "storage",       "source",     "separator",   "color",
             "shadow_color",  "bold",       "italic",      "underlined",
             "strikethrough", "obfuscated", "click_event", "hover_event",
             "insertion",     "font",       "extra",       "type"},
            "component")};
        !status) {
        return std::unexpected{std::move(status.error())};
    }
    enum class content_kind : std::uint8_t {
        text,
        translatable,
        keybind,
        score,
        selector,
        nbt,
    };
    const auto presence = [&](std::string_view name) {
        return fields.contains(name);
    };
    std::optional<content_kind> kind{};
    if (typed_name) {
        if (*typed_name == "text") {
            kind = content_kind::text;
        } else if (*typed_name == "translatable") {
            kind = content_kind::translatable;
        } else if (*typed_name == "keybind") {
            kind = content_kind::keybind;
        } else if (*typed_name == "score") {
            kind = content_kind::score;
        } else if (*typed_name == "selector") {
            kind = content_kind::selector;
        } else if (*typed_name == "nbt") {
            kind = content_kind::nbt;
        } else {
            return std::unexpected{make_error(
                error_code::parse_error,
                fmt::format("text_component: unknown component type '{}'",
                            *typed_name))};
        }
        const auto required_name = kind == content_kind::text ? "text"
                                   : kind == content_kind::translatable
                                       ? "translate"
                                   : kind == content_kind::keybind  ? "keybind"
                                   : kind == content_kind::score    ? "score"
                                   : kind == content_kind::selector ? "selector"
                                                                    : "nbt";
        if (!presence(required_name)) {
            return std::unexpected{make_error(
                error_code::parse_error,
                fmt::format("text_component: component type requires the '{}' "
                            "field",
                            required_name))};
        }
        const std::array<std::pair<std::string_view, bool>, 6> selectors{{
            {"text", kind == content_kind::text},
            {"translate", kind == content_kind::translatable},
            {"keybind", kind == content_kind::keybind},
            {"score", kind == content_kind::score},
            {"selector", kind == content_kind::selector},
            {"nbt", kind == content_kind::nbt},
        }};
        for (const auto &[name, allowed] : selectors) {
            if (!allowed && presence(name)) {
                return std::unexpected{make_error(
                    error_code::parse_error,
                    "text_component: compound contains conflicting content "
                    "fields")};
            }
        }
    } else {
        std::size_t content_count{0};
        for (const auto name :
             {"text", "translate", "keybind", "score", "selector", "nbt"}) {
            if (presence(name)) {
                ++content_count;
            }
        }
        if (content_count == 0U) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: component compound has no content")};
        }
        if (content_count > 1U) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: component compound has conflicting content "
                "fields")};
        }
        if (presence("text")) {
            kind = content_kind::text;
        } else if (presence("translate")) {
            kind = content_kind::translatable;
        } else if (presence("keybind")) {
            kind = content_kind::keybind;
        } else if (presence("score")) {
            kind = content_kind::score;
        } else if (presence("selector")) {
            kind = content_kind::selector;
        } else {
            kind = content_kind::nbt;
        }
    }
    if (kind != content_kind::translatable &&
        (presence("fallback") || presence("with"))) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       "text_component: fallback and with require translate")};
    }
    if (kind != content_kind::selector && kind != content_kind::nbt &&
        presence("separator")) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       "text_component: separator requires selector or nbt")};
    }
    if (kind != content_kind::nbt &&
        (presence("interpret") || presence("plain") || presence("entity") ||
         presence("block") || presence("storage") || presence("source"))) {
        return std::unexpected{make_error(
            error_code::parse_error,
            "text_component: nbt data source fields require the nbt content")};
    }
    text_component component{};
    auto read_required_string =
        [&](std::string_view name) -> result<std::string> {
        const auto *field{find_field(fields, name)};
        if (field == nullptr) {
            return std::unexpected{make_error(
                error_code::parse_error,
                fmt::format("text_component: missing '{}' field", name))};
        }
        return as_string(*field, name);
    };
    switch (*kind) {
    case content_kind::text: {
        auto text{read_required_string("text")};
        if (!text) {
            return std::unexpected{std::move(text.error())};
        }
        component.text = std::move(*text);
        break;
    }
    case content_kind::translatable: {
        auto &content{component.translatable.emplace()};
        auto key{read_required_string("translate")};
        if (!key) {
            return std::unexpected{std::move(key.error())};
        }
        content.key = std::move(*key);
        if (const auto *fallback{find_field(fields, "fallback")}) {
            auto text{as_string(*fallback, "fallback")};
            if (!text) {
                return std::unexpected{std::move(text.error())};
            }
            content.fallback = std::move(*text);
        }
        if (const auto *with_value{find_field(fields, "with")}) {
            const auto *list{with_value->as_list()};
            if (list == nullptr) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: with must be a list")};
            }
            if (list->items.size() > max_text_component_list_size) {
                return std::unexpected{make_error(
                    error_code::parse_error,
                    "text_component: with exceeds the element limit")};
            }
            content.with.reserve(list->items.size());
            for (const auto &argument_value : list->items) {
                auto argument{decode_argument(
                    unwrap_list_element(argument_value), depth, state)};
                if (!argument) {
                    return std::unexpected{std::move(argument.error())};
                }
                content.with.push_back(std::move(*argument));
            }
        }
        break;
    }
    case content_kind::keybind: {
        auto keybind{read_required_string("keybind")};
        if (!keybind) {
            return std::unexpected{std::move(keybind.error())};
        }
        component.keybind = std::move(*keybind);
        break;
    }
    case content_kind::score: {
        const auto *score_field{find_field(fields, "score")};
        const auto *score_fields{
            score_field == nullptr ? nullptr : score_field->as_compound()};
        if (score_fields == nullptr) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: score must be a compound")};
        }
        if (auto status{check_fields_allowed(*score_fields,
                                             {"name", "objective"}, "score")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        const auto *name_field{find_field(*score_fields, "name")};
        const auto *objective_field{find_field(*score_fields, "objective")};
        if (name_field == nullptr || objective_field == nullptr) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: score requires name and objective")};
        }
        auto name{as_string(*name_field, "score name")};
        if (!name) {
            return std::unexpected{std::move(name.error())};
        }
        auto objective{as_string(*objective_field, "score objective")};
        if (!objective) {
            return std::unexpected{std::move(objective.error())};
        }
        component.score = score_content{.name = std::move(*name),
                                        .objective = std::move(*objective)};
        break;
    }
    case content_kind::selector: {
        auto &content{component.selector.emplace()};
        auto selector{read_required_string("selector")};
        if (!selector) {
            return std::unexpected{std::move(selector.error())};
        }
        content.selector = std::move(*selector);
        if (const auto *separator{find_field(fields, "separator")}) {
            auto child{nbt_to_component(*separator, depth + 1U, state)};
            if (!child) {
                return std::unexpected{std::move(child.error())};
            }
            content.separator = text_component_ref{std::move(*child)};
        }
        break;
    }
    case content_kind::nbt: {
        auto &content{component.nbt.emplace()};
        auto path{read_required_string("nbt")};
        if (!path) {
            return std::unexpected{std::move(path.error())};
        }
        content.path = std::move(*path);
        if (const auto *interpret{find_field(fields, "interpret")}) {
            auto flag{as_bool(*interpret, "interpret")};
            if (!flag) {
                return std::unexpected{std::move(flag.error())};
            }
            content.interpret = *flag;
        }
        if (const auto *plain{find_field(fields, "plain")}) {
            auto flag{as_bool(*plain, "plain")};
            if (!flag) {
                return std::unexpected{std::move(flag.error())};
            }
            content.plain = *flag;
        }
        if (content.interpret && content.plain) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: interpret and plain cannot both be true")};
        }
        std::size_t sources{0};
        if (const auto *entity{find_field(fields, "entity")}) {
            auto text{as_string(*entity, "nbt entity")};
            if (!text) {
                return std::unexpected{std::move(text.error())};
            }
            content.entity = std::move(*text);
            ++sources;
        }
        if (const auto *block{find_field(fields, "block")}) {
            auto text{as_string(*block, "nbt block")};
            if (!text) {
                return std::unexpected{std::move(text.error())};
            }
            content.block = std::move(*text);
            ++sources;
        }
        if (const auto *storage{find_field(fields, "storage")}) {
            auto text{as_string(*storage, "nbt storage")};
            if (!text) {
                return std::unexpected{std::move(text.error())};
            }
            auto id{parse_identifier(*text, "nbt storage")};
            if (!id) {
                return std::unexpected{std::move(id.error())};
            }
            content.storage = std::move(*id);
            ++sources;
        }
        if (sources != 1U) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: nbt content requires exactly one data "
                "source")};
        }
        if (const auto *source_field{find_field(fields, "source")}) {
            auto source_name{as_string(*source_field, "nbt source")};
            if (!source_name) {
                return std::unexpected{std::move(source_name.error())};
            }
            const bool matches{(*source_name == "entity" && content.entity) ||
                               (*source_name == "block" && content.block) ||
                               (*source_name == "storage" && content.storage)};
            if (!matches) {
                return std::unexpected{make_error(
                    error_code::parse_error,
                    "text_component: nbt source does not match its data "
                    "field")};
            }
        }
        if (const auto *separator{find_field(fields, "separator")}) {
            auto child{nbt_to_component(*separator, depth + 1U, state)};
            if (!child) {
                return std::unexpected{std::move(child.error())};
            }
            content.separator = text_component_ref{std::move(*child)};
        }
        break;
    }
    }
    if (auto status{parse_style(fields, component.style, depth, state)};
        !status) {
        return std::unexpected{std::move(status.error())};
    }
    if (const auto *extra_value{find_field(fields, "extra")}) {
        const auto *list{extra_value->as_list()};
        if (list == nullptr) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: extra must be a list")};
        }
        if (list->items.empty()) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: extra must not be empty")};
        }
        if (list->items.size() > max_text_component_list_size) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: extra exceeds the element limit")};
        }
        component.extra.reserve(list->items.size());
        for (const auto &child_value : list->items) {
            auto child{nbt_to_component(unwrap_list_element(child_value),
                                        depth + 1U, state)};
            if (!child) {
                return std::unexpected{std::move(child.error())};
            }
            component.extra.push_back(std::move(*child));
        }
    }
    return component;
}

} // namespace

auto text_identifier::parse(std::string_view text) -> result<text_identifier> {
    std::string_view namespace_part;
    std::string_view path_part;
    const auto colon{text.find(':')};
    if (colon == std::string_view::npos) {
        namespace_part = "minecraft";
        path_part = text;
    } else if (colon == 0U) {
        namespace_part = "minecraft";
        path_part = text.substr(1U);
    } else {
        namespace_part = text.substr(0U, colon);
        path_part = text.substr(colon + 1U);
    }
    if (!identifier_namespace_valid(namespace_part)) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "identifier has an invalid namespace")};
    }
    if (!identifier_path_valid(path_part)) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "identifier has an invalid path")};
    }
    return text_identifier{.namespace_part = std::string{namespace_part},
                           .path_part = std::string{path_part}};
}

auto encode_text_component(writer &out, const text_component &value) -> status {
    encode_state state{};
    auto root{component_to_nbt(value, 1U, state)};
    if (!root) {
        return std::unexpected{std::move(root.error())};
    }
    const nbt::limits bounds{
        .max_bytes = max_text_component_bytes,
        .max_depth = nbt_depth_limit,
        .max_string_bytes = 0xFFFFU,
        .max_collection_items = max_text_component_list_size,
        .max_tags = max_text_component_nbt_tags,
    };
    auto bytes{nbt::write_network(*root, bounds)};
    if (!bytes) {
        return std::unexpected{std::move(bytes.error())};
    }
    out.write_bytes(std::span<const std::byte>{*bytes});
    return status_ok();
}

auto decode_text_component(reader &in, text_component &value) -> status {
    const nbt::limits bounds{
        .max_bytes = max_text_component_bytes,
        .max_depth = nbt_depth_limit,
        .max_string_bytes = 0xFFFFU,
        .max_collection_items = max_text_component_list_size,
        .max_tags = max_text_component_nbt_tags,
    };
    auto document{nbt::read_network(in.remaining_bytes(), bounds)};
    if (!document) {
        return std::unexpected{std::move(document.error())};
    }
    const auto root_type{document->root.type()};
    if (root_type != nbt::tag_type::string &&
        root_type != nbt::tag_type::list &&
        root_type != nbt::tag_type::compound) {
        return std::unexpected{make_error(
            error_code::unsupported,
            fmt::format("text_component: tag type {} is not supported",
                        static_cast<std::uint8_t>(root_type)))};
    }
    if (auto status{validate_decoded_strings(document->root)}; !status) {
        return status;
    }
    decode_state state{};
    auto decoded{nbt_to_component(document->root, 1U, state)};
    if (!decoded) {
        return std::unexpected{std::move(decoded.error())};
    }
    if (auto skipped{in.skip(document->bytes_consumed)}; !skipped) {
        return skipped;
    }
    value = std::move(*decoded);
    return status_ok();
}

} // namespace refrain::net
