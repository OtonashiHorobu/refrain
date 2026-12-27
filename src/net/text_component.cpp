// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/net/wire.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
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

constexpr std::uint32_t nbt_max_tree_depth{256U};
constexpr std::size_t nbt_max_nodes{65'536U};
constexpr std::size_t nbt_max_compound_fields{64U};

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

[[nodiscard]] auto check_identifier(const data::resource_location &id,
                                    std::string_view field) -> status {
    if (id.empty() ||
        !data::resource_location::is_valid_namespace(id.namespace_part()) ||
        !data::resource_location::is_valid_path(id.path_part())) {
        return invalid_argument(fmt::format(
            "text_component: {} is not a valid resource location", field));
    }
    return status_ok();
}

[[nodiscard]] auto parse_identifier(std::string_view text,
                                    std::string_view field)
    -> result<data::resource_location> {
    auto parsed{data::resource_location::parse(text)};
    if (!parsed) {
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("text_component: {} is not a valid resource location",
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

[[nodiscard]] auto is_valid_untrusted_url(std::string_view url) -> bool {
    for (const char character : url) {
        const auto byte{static_cast<unsigned char>(character)};
        if (byte <= 0x20U || byte == 0x7FU || character == '<' ||
            character == '>' || character == '"' || character == '{' ||
            character == '}' || character == '|' || character == '\\' ||
            character == '^' || character == '`') {
            return false;
        }
    }
    const auto colon{url.find(':')};
    if (colon == std::string_view::npos || colon == 0U) {
        return false;
    }
    std::string scheme{url.substr(0, colon)};
    for (char &character : scheme) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return scheme == "http" || scheme == "https";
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

// Network NBT value tree. The variant alternative index equals the NBT tag
// id, so `tag_id()` is the variant index and 0 is TAG_End.
struct nbt_list;
struct nbt_compound;

struct nbt_value {
    using storage =
        std::variant<std::monostate, std::int8_t, std::int16_t, std::int32_t,
                     std::int64_t, float, double, std::vector<std::uint8_t>,
                     std::string, std::shared_ptr<nbt_list>,
                     std::shared_ptr<nbt_compound>, std::vector<std::int32_t>,
                     std::vector<std::int64_t>>;
    storage data{};
};

struct nbt_list {
    std::vector<nbt_value> items{};
};

struct nbt_compound {
    std::map<std::string, nbt_value, std::less<>> fields{};
};

using fields_map = std::map<std::string, nbt_value, std::less<>>;

[[nodiscard]] auto tag_id(const nbt_value &value) -> std::uint8_t {
    return static_cast<std::uint8_t>(value.data.index());
}

[[nodiscard]] auto make_string(std::string text) -> nbt_value {
    return nbt_value{std::move(text)};
}

[[nodiscard]] auto as_string(const nbt_value &value, std::string_view field)
    -> result<std::string> {
    if (const auto *text = std::get_if<std::string>(&value.data)) {
        return *text;
    }
    return std::unexpected{
        make_error(error_code::parse_error,
                   fmt::format("text_component: {} must be a string", field))};
}

[[nodiscard]] auto as_bool(const nbt_value &value, std::string_view field)
    -> result<bool> {
    switch (value.data.index()) {
    case 1:
        return std::get<std::int8_t>(value.data) != 0;
    case 2:
        return std::get<std::int16_t>(value.data) != 0;
    case 3:
        return std::get<std::int32_t>(value.data) != 0;
    case 4:
        return std::get<std::int64_t>(value.data) != 0;
    case 5:
        return std::get<float>(value.data) != 0.0F;
    case 6:
        return std::get<double>(value.data) != 0.0;
    default:
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("text_component: {} must be a boolean", field))};
    }
}

[[nodiscard]] auto as_int32(const nbt_value &value, std::string_view field)
    -> result<std::int32_t> {
    if (const auto *number = std::get_if<std::int32_t>(&value.data)) {
        return *number;
    }
    return std::unexpected{
        make_error(error_code::parse_error,
                   fmt::format("text_component: {} must be an int", field))};
}

[[nodiscard]] auto as_float_number(const nbt_value &value,
                                   std::string_view field) -> result<float> {
    switch (value.data.index()) {
    case 1:
        return static_cast<float>(std::get<std::int8_t>(value.data));
    case 2:
        return static_cast<float>(std::get<std::int16_t>(value.data));
    case 3:
        return static_cast<float>(std::get<std::int32_t>(value.data));
    case 4:
        return static_cast<float>(std::get<std::int64_t>(value.data));
    case 5:
        return std::get<float>(value.data);
    case 6:
        return static_cast<float>(std::get<double>(value.data));
    default:
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("text_component: {} must be a number", field))};
    }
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

[[nodiscard]] auto as_shadow_color(const nbt_value &value)
    -> result<std::int32_t> {
    if (const auto *number = std::get_if<std::int32_t>(&value.data)) {
        return *number;
    }
    const auto *list{std::get_if<std::shared_ptr<nbt_list>>(&value.data)};
    if (list == nullptr || !*list || (*list)->items.size() != 4U) {
        return std::unexpected{make_error(
            error_code::parse_error,
            "text_component: shadow_color must be an int or four floats")};
    }
    std::array<std::int32_t, 4> channels{};
    for (std::size_t index{0}; index < channels.size(); ++index) {
        auto component{as_float_number((*list)->items[index], "shadow_color")};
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

[[nodiscard]] auto uuid_from_int_array(const std::vector<std::int32_t> &words)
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

class nbt_parser {
  public:
    nbt_parser(reader &input, std::uint32_t max_depth, std::size_t max_nodes)
        : input_{input}, max_depth_{max_depth}, max_nodes_{max_nodes} {}

    [[nodiscard]] auto parse_root() -> result<nbt_value> {
        auto type{input_.read_u8()};
        if (!type) {
            return std::unexpected{std::move(type.error())};
        }
        if (*type == 0U) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: tag_end is not a component")};
        }
        if (*type > 12U) {
            return std::unexpected{make_error(
                error_code::parse_error,
                fmt::format("text_component: unknown nbt tag type {}", *type))};
        }
        return parse_payload(*type, 1U);
    }

  private:
    [[nodiscard]] auto count_node() -> status {
        ++nodes_;
        if (nodes_ > max_nodes_) {
            return parse_failure("text_component: nbt tree is too large");
        }
        return status_ok();
    }

    [[nodiscard]] auto read_string_payload() -> result<nbt_value> {
        auto length{input_.read_u16()};
        if (!length) {
            return std::unexpected{std::move(length.error())};
        }
        auto bytes{input_.read_bytes(*length)};
        if (!bytes) {
            return std::unexpected{std::move(bytes.error())};
        }
        std::string text;
        if (!bytes->empty()) {
            text.assign(reinterpret_cast<const char *>(bytes->data()),
                        bytes->size());
        }
        if (!is_nbt_text(text)) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: string is not valid BMP UTF-8")};
        }
        return make_string(std::move(text));
    }

    [[nodiscard]] auto read_name() -> result<std::string> {
        auto length{input_.read_u16()};
        if (!length) {
            return std::unexpected{std::move(length.error())};
        }
        auto bytes{input_.read_bytes(*length)};
        if (!bytes) {
            return std::unexpected{std::move(bytes.error())};
        }
        std::string name;
        if (!bytes->empty()) {
            name.assign(reinterpret_cast<const char *>(bytes->data()),
                        bytes->size());
        }
        if (!is_nbt_text(name)) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: nbt field name is not valid BMP UTF-8")};
        }
        return name;
    }

    [[nodiscard]] auto parse_list_payload(std::uint32_t depth)
        -> result<nbt_value> {
        auto element{input_.read_u8()};
        if (!element) {
            return std::unexpected{std::move(element.error())};
        }
        auto count{input_.read_i32()};
        if (!count) {
            return std::unexpected{std::move(count.error())};
        }
        if (*count < 0) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: negative list length")};
        }
        if (*element > 12U) {
            return std::unexpected{make_error(
                error_code::parse_error,
                fmt::format("text_component: unknown nbt tag type {}",
                            *element))};
        }
        if (*element == 0U && *count > 0) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: list has no element type")};
        }
        if (static_cast<std::size_t>(*count) > max_text_component_list_size) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: list exceeds the element limit")};
        }
        auto list{std::make_shared<nbt_list>()};
        list->items.reserve(static_cast<std::size_t>(*count));
        for (std::int32_t index{0}; index < *count; ++index) {
            auto value{parse_payload(*element, depth + 1U)};
            if (!value) {
                return std::unexpected{std::move(value.error())};
            }
            if (*element == 10U) {
                auto *compound{
                    std::get_if<std::shared_ptr<nbt_compound>>(&value->data)};
                if (compound != nullptr && *compound &&
                    (*compound)->fields.size() == 1U) {
                    auto wrapper{(*compound)->fields.find("")};
                    if (wrapper != (*compound)->fields.end()) {
                        list->items.push_back(std::move(wrapper->second));
                        continue;
                    }
                }
            }
            list->items.push_back(std::move(*value));
        }
        return nbt_value{std::move(list)};
    }

    [[nodiscard]] auto parse_compound_payload(std::uint32_t depth)
        -> result<nbt_value> {
        auto compound{std::make_shared<nbt_compound>()};
        while (true) {
            auto type{input_.read_u8()};
            if (!type) {
                return std::unexpected{std::move(type.error())};
            }
            if (*type == 0U) {
                break;
            }
            if (*type > 12U) {
                return std::unexpected{make_error(
                    error_code::parse_error,
                    fmt::format("text_component: unknown nbt tag type {}",
                                *type))};
            }
            auto name{read_name()};
            if (!name) {
                return std::unexpected{std::move(name.error())};
            }
            auto value{parse_payload(*type, depth + 1U)};
            if (!value) {
                return std::unexpected{std::move(value.error())};
            }
            if (compound->fields.size() >= nbt_max_compound_fields) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: compound has too many fields")};
            }
            if (!compound->fields.emplace(std::move(*name), std::move(*value))
                     .second) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: duplicate compound field")};
            }
        }
        return nbt_value{std::move(compound)};
    }

    [[nodiscard]] auto parse_payload(std::uint8_t type, std::uint32_t depth)
        -> result<nbt_value> {
        if (depth > max_depth_) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: nbt nesting is too deep")};
        }
        if (auto status{count_node()}; !status) {
            return std::unexpected{std::move(status.error())};
        }
        switch (type) {
        case 1: {
            auto value{input_.read_u8()};
            if (!value) {
                return std::unexpected{std::move(value.error())};
            }
            return nbt_value{std::bit_cast<std::int8_t>(*value)};
        }
        case 2: {
            auto value{input_.read_u16()};
            if (!value) {
                return std::unexpected{std::move(value.error())};
            }
            return nbt_value{std::bit_cast<std::int16_t>(*value)};
        }
        case 3: {
            auto value{input_.read_i32()};
            if (!value) {
                return std::unexpected{std::move(value.error())};
            }
            return nbt_value{*value};
        }
        case 4: {
            auto value{input_.read_i64()};
            if (!value) {
                return std::unexpected{std::move(value.error())};
            }
            return nbt_value{*value};
        }
        case 5: {
            auto value{input_.read_f32()};
            if (!value) {
                return std::unexpected{std::move(value.error())};
            }
            return nbt_value{*value};
        }
        case 6: {
            auto value{input_.read_f64()};
            if (!value) {
                return std::unexpected{std::move(value.error())};
            }
            return nbt_value{*value};
        }
        case 7: {
            auto length{input_.read_i32()};
            if (!length) {
                return std::unexpected{std::move(length.error())};
            }
            if (*length < 0) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: negative byte array length")};
            }
            if (static_cast<std::size_t>(*length) > max_text_component_bytes) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: byte array is too large")};
            }
            auto bytes{input_.read_bytes(static_cast<std::size_t>(*length))};
            if (!bytes) {
                return std::unexpected{std::move(bytes.error())};
            }
            std::vector<std::uint8_t> values;
            values.reserve(bytes->size());
            for (const auto byte : *bytes) {
                values.push_back(static_cast<std::uint8_t>(byte));
            }
            return nbt_value{std::move(values)};
        }
        case 8:
            return read_string_payload();
        case 9:
            return parse_list_payload(depth);
        case 10:
            return parse_compound_payload(depth);
        case 11: {
            auto length{input_.read_i32()};
            if (!length) {
                return std::unexpected{std::move(length.error())};
            }
            if (*length < 0) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: negative int array length")};
            }
            if (static_cast<std::size_t>(*length) >
                max_text_component_list_size) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: int array is too large")};
            }
            std::vector<std::int32_t> values;
            values.reserve(static_cast<std::size_t>(*length));
            for (std::int32_t index{0}; index < *length; ++index) {
                auto value{input_.read_i32()};
                if (!value) {
                    return std::unexpected{std::move(value.error())};
                }
                values.push_back(*value);
            }
            return nbt_value{std::move(values)};
        }
        case 12: {
            auto length{input_.read_i32()};
            if (!length) {
                return std::unexpected{std::move(length.error())};
            }
            if (*length < 0) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: negative long array length")};
            }
            if (static_cast<std::size_t>(*length) >
                max_text_component_list_size) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: long array is too large")};
            }
            std::vector<std::int64_t> values;
            values.reserve(static_cast<std::size_t>(*length));
            for (std::int32_t index{0}; index < *length; ++index) {
                auto value{input_.read_i64()};
                if (!value) {
                    return std::unexpected{std::move(value.error())};
                }
                values.push_back(*value);
            }
            return nbt_value{std::move(values)};
        }
        default:
            return std::unexpected{make_error(
                error_code::parse_error,
                fmt::format("text_component: unknown nbt tag type {}", type))};
        }
    }

    reader &input_;
    std::uint32_t max_depth_{};
    std::size_t max_nodes_{};
    std::size_t nodes_{0};
};

class nbt_encoder {
  public:
    explicit nbt_encoder(std::vector<std::byte> &output) : output_{output} {}

    [[nodiscard]] auto write_byte(std::uint8_t value) -> status {
        return write_bytes(std::span{&value, 1U});
    }

    [[nodiscard]] auto write_bytes(std::span<const std::uint8_t> bytes)
        -> status {
        if (bytes.size() > max_text_component_bytes - output_.size()) {
            return invalid_argument(fmt::format(
                "text_component: encoded component exceeds {} bytes",
                max_text_component_bytes));
        }
        output_.reserve(output_.size() + bytes.size());
        for (const auto byte : bytes) {
            output_.push_back(static_cast<std::byte>(byte));
        }
        return status_ok();
    }

    [[nodiscard]] auto write_string_bytes(std::span<const std::uint8_t> bytes)
        -> status {
        if (bytes.size() > 0xFFFFU) {
            return invalid_argument(
                "text_component: string exceeds 65535 bytes");
        }
        if (auto status{write_u16(static_cast<std::uint16_t>(bytes.size()))};
            !status) {
            return status;
        }
        return write_bytes(bytes);
    }

    [[nodiscard]] auto write_string(std::string_view text) -> status {
        return write_string_bytes(std::span{
            reinterpret_cast<const std::uint8_t *>(text.data()), text.size()});
    }

    [[nodiscard]] auto write_u16(std::uint16_t value) -> status {
        const std::array<std::uint8_t, 2> bytes{
            static_cast<std::uint8_t>((value >> 8U) & 0xFFU),
            static_cast<std::uint8_t>(value & 0xFFU)};
        return write_bytes(bytes);
    }

    [[nodiscard]] auto write_u32(std::uint32_t value) -> status {
        const std::array<std::uint8_t, 4> bytes{
            static_cast<std::uint8_t>((value >> 24U) & 0xFFU),
            static_cast<std::uint8_t>((value >> 16U) & 0xFFU),
            static_cast<std::uint8_t>((value >> 8U) & 0xFFU),
            static_cast<std::uint8_t>(value & 0xFFU)};
        return write_bytes(bytes);
    }

    [[nodiscard]] auto write_u64(std::uint64_t value) -> status {
        const std::array<std::uint8_t, 8> bytes{
            static_cast<std::uint8_t>((value >> 56U) & 0xFFU),
            static_cast<std::uint8_t>((value >> 48U) & 0xFFU),
            static_cast<std::uint8_t>((value >> 40U) & 0xFFU),
            static_cast<std::uint8_t>((value >> 32U) & 0xFFU),
            static_cast<std::uint8_t>((value >> 24U) & 0xFFU),
            static_cast<std::uint8_t>((value >> 16U) & 0xFFU),
            static_cast<std::uint8_t>((value >> 8U) & 0xFFU),
            static_cast<std::uint8_t>(value & 0xFFU)};
        return write_bytes(bytes);
    }

    [[nodiscard]] auto write_payload(const nbt_value &value) -> status {
        switch (value.data.index()) {
        case 1:
            return write_byte(
                std::bit_cast<std::uint8_t>(std::get<std::int8_t>(value.data)));
        case 2:
            return write_u16(std::bit_cast<std::uint16_t>(
                std::get<std::int16_t>(value.data)));
        case 3:
            return write_u32(std::bit_cast<std::uint32_t>(
                std::get<std::int32_t>(value.data)));
        case 4:
            return write_u64(std::bit_cast<std::uint64_t>(
                std::get<std::int64_t>(value.data)));
        case 5:
            return write_u32(
                std::bit_cast<std::uint32_t>(std::get<float>(value.data)));
        case 6:
            return write_u64(
                std::bit_cast<std::uint64_t>(std::get<double>(value.data)));
        case 7: {
            const auto &bytes{std::get<std::vector<std::uint8_t>>(value.data)};
            if (auto status{
                    write_u32(static_cast<std::uint32_t>(bytes.size()))};
                !status) {
                return status;
            }
            return write_bytes(bytes);
        }
        case 8:
            return write_string(std::get<std::string>(value.data));
        case 9:
            return write_list(std::get<std::shared_ptr<nbt_list>>(value.data));
        case 10:
            return write_compound(
                std::get<std::shared_ptr<nbt_compound>>(value.data));
        case 11: {
            const auto &values{std::get<std::vector<std::int32_t>>(value.data)};
            if (auto status{
                    write_u32(static_cast<std::uint32_t>(values.size()))};
                !status) {
                return status;
            }
            for (const auto number : values) {
                if (auto written{
                        write_u32(std::bit_cast<std::uint32_t>(number))};
                    !written) {
                    return written;
                }
            }
            return status_ok();
        }
        case 12: {
            const auto &values{std::get<std::vector<std::int64_t>>(value.data)};
            if (auto status{
                    write_u32(static_cast<std::uint32_t>(values.size()))};
                !status) {
                return status;
            }
            for (const auto number : values) {
                if (auto written{
                        write_u64(std::bit_cast<std::uint64_t>(number))};
                    !written) {
                    return written;
                }
            }
            return status_ok();
        }
        default:
            return invalid_argument("text_component: cannot encode an end tag");
        }
    }

  private:
    [[nodiscard]] auto
    write_compound(const std::shared_ptr<nbt_compound> &compound) -> status {
        if (!compound) {
            return invalid_argument("text_component: empty compound pointer");
        }
        for (const auto &[name, field] : compound->fields) {
            if (auto status{write_byte(tag_id(field))}; !status) {
                return status;
            }
            if (auto status{write_string(name)}; !status) {
                return status;
            }
            if (auto status{write_payload(field)}; !status) {
                return status;
            }
        }
        return write_byte(0);
    }

    [[nodiscard]] auto write_list(const std::shared_ptr<nbt_list> &list)
        -> status {
        if (!list) {
            return invalid_argument("text_component: empty list pointer");
        }
        std::uint8_t element_type{0};
        for (const auto &item : list->items) {
            const auto id{tag_id(item)};
            if (element_type == 0U) {
                element_type = id;
            } else if (element_type != id) {
                element_type = 10U;
                break;
            }
        }
        if (auto status{write_byte(element_type)}; !status) {
            return status;
        }
        if (auto status{
                write_u32(static_cast<std::uint32_t>(list->items.size()))};
            !status) {
            return status;
        }
        for (const auto &item : list->items) {
            if (element_type == 10U) {
                bool wrapped{false};
                if (const auto *compound{
                        std::get_if<std::shared_ptr<nbt_compound>>(
                            &item.data)}) {
                    if (*compound && (*compound)->fields.size() == 1U &&
                        (*compound)->fields.contains("")) {
                        wrapped = true;
                    }
                }
                const bool is_compound{item.data.index() == 10U};
                if (is_compound && !wrapped) {
                    if (auto status{write_payload(item)}; !status) {
                        return status;
                    }
                    continue;
                }
                if (auto status{write_byte(tag_id(item))}; !status) {
                    return status;
                }
                if (auto status{write_string(std::string_view{})}; !status) {
                    return status;
                }
                if (auto status{write_payload(item)}; !status) {
                    return status;
                }
                if (auto status{write_byte(0)}; !status) {
                    return status;
                }
            } else {
                if (auto status{write_payload(item)}; !status) {
                    return status;
                }
            }
        }
        return status_ok();
    }

    std::vector<std::byte> &output_;
};

struct encode_state {
    std::size_t nodes{0};
};

struct decode_state {
    std::size_t nodes{0};
};

[[nodiscard]] auto style_is_empty(const text_style &style) -> bool {
    return !style.color && !style.shadow_color && !style.bold &&
           !style.italic && !style.underlined && !style.strikethrough &&
           !style.obfuscated && !style.click_event && !style.hover_event &&
           !style.insertion && !style.font;
}

[[nodiscard]] auto build_click_event(const text_click_event &event)
    -> result<std::shared_ptr<nbt_compound>> {
    auto compound{std::make_shared<nbt_compound>()};
    auto &fields{compound->fields};
    auto add_action = [&](std::string_view action) {
        fields.emplace("action", make_string(std::string{action}));
    };
    switch (event.action) {
    case text_click_action::open_url:
        if (auto status{check_encode_text(event.url, "click url")}; !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (!is_valid_untrusted_url(event.url)) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "text_component: click url must be an http or https URI")};
        }
        add_action("open_url");
        fields.emplace("url", make_string(event.url));
        break;
    case text_click_action::open_file:
        return std::unexpected{make_error(
            error_code::unsupported,
            "text_component: open_file click events are not allowed")};
    case text_click_action::run_command:
    case text_click_action::suggest_command:
        if (auto status{check_encode_text(event.command, "click command")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (!is_allowed_chat_string(event.command)) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           "text_component: click command contains a "
                           "disallowed character")};
        }
        add_action(event.action == text_click_action::run_command
                       ? "run_command"
                       : "suggest_command");
        fields.emplace("command", make_string(event.command));
        break;
    case text_click_action::show_dialog:
        if (auto status{check_identifier(event.dialog, "click dialog")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        add_action("show_dialog");
        fields.emplace("dialog", make_string(event.dialog.to_string()));
        break;
    case text_click_action::change_page:
        if (event.page == 0U ||
            event.page > static_cast<std::uint32_t>(
                             std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           "text_component: click page must be positive")};
        }
        add_action("change_page");
        fields.emplace("page",
                       nbt_value{static_cast<std::int32_t>(event.page)});
        break;
    case text_click_action::copy_to_clipboard:
        if (auto status{check_encode_text(event.value, "click value")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        add_action("copy_to_clipboard");
        fields.emplace("value", make_string(event.value));
        break;
    case text_click_action::custom:
        if (auto status{check_identifier(event.id, "click id")}; !status) {
            return std::unexpected{std::move(status.error())};
        }
        add_action("custom");
        fields.emplace("id", make_string(event.id.to_string()));
        break;
    default:
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "text_component: unknown click event action")};
    }
    return compound;
}

[[nodiscard]] auto build_hover_event(const text_hover_event &event,
                                     std::uint32_t depth, encode_state &state)
    -> result<std::shared_ptr<nbt_compound>>;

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
        fields.emplace("color", make_string(std::move(text)));
    }
    if (style.shadow_color) {
        fields.emplace("shadow_color", nbt_value{*style.shadow_color});
    }
    auto add_bool = [&](std::string_view name,
                        const std::optional<bool> &flag) -> status {
        if (!flag) {
            return status_ok();
        }
        fields.emplace(std::string{name},
                       nbt_value{static_cast<std::int8_t>(*flag ? 1 : 0)});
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
        fields.emplace("click_event", nbt_value{std::move(*event)});
    }
    if (style.hover_event) {
        auto event{build_hover_event(*style.hover_event, depth, state)};
        if (!event) {
            return std::unexpected{std::move(event.error())};
        }
        fields.emplace("hover_event", nbt_value{std::move(*event)});
    }
    if (style.insertion) {
        if (auto status{check_encode_text(*style.insertion, "insertion")};
            !status) {
            return status;
        }
        fields.emplace("insertion", make_string(*style.insertion));
    }
    if (style.font) {
        if (auto status{check_identifier(*style.font, "font")}; !status) {
            return status;
        }
        fields.emplace("font", make_string(style.font->to_string()));
    }
    return status_ok();
}

[[nodiscard]] auto component_to_nbt(const text_component &value,
                                    std::uint32_t depth, encode_state &state)
    -> result<nbt_value>;

[[nodiscard]] auto argument_to_nbt(const text_argument &argument,
                                   std::uint32_t depth, encode_state &state)
    -> result<nbt_value> {
    return std::visit(
        [&](const auto &alternative) -> result<nbt_value> {
            using alternative_type = std::decay_t<decltype(alternative)>;
            if constexpr (std::is_same_v<alternative_type, std::string>) {
                if (auto status{
                        check_encode_text(alternative, "with argument")};
                    !status) {
                    return std::unexpected{std::move(status.error())};
                }
                return make_string(alternative);
            } else if constexpr (std::is_same_v<alternative_type, bool>) {
                return nbt_value{static_cast<std::int8_t>(alternative ? 1 : 0)};
            } else if constexpr (std::is_same_v<alternative_type,
                                                text_component_ref>) {
                if (!alternative.has_value()) {
                    return std::unexpected{make_error(
                        error_code::invalid_argument,
                        "text_component: with argument has an empty component "
                        "reference")};
                }
                return component_to_nbt(*alternative, depth + 1U, state);
            } else {
                return nbt_value{alternative};
            }
        },
        argument.value);
}

[[nodiscard]] auto build_hover_event(const text_hover_event &event,
                                     std::uint32_t depth, encode_state &state)
    -> result<std::shared_ptr<nbt_compound>> {
    auto compound{std::make_shared<nbt_compound>()};
    auto &fields{compound->fields};
    auto add_action = [&](std::string_view action) {
        fields.emplace("action", make_string(std::string{action}));
    };
    switch (event.action) {
    case text_hover_action::show_text: {
        if (!event.text.has_value()) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           "text_component: show_text requires a component")};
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
        if (auto status{check_identifier(event.id, "hover item id")}; !status) {
            return std::unexpected{std::move(status.error())};
        }
        if (event.count == 0U || event.count > 99U) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "text_component: hover item count must be in 1..99")};
        }
        add_action("show_item");
        fields.emplace("id", make_string(event.id.to_string()));
        if (event.count != 1U) {
            fields.emplace("count",
                           nbt_value{static_cast<std::int32_t>(event.count)});
        }
        break;
    case text_hover_action::show_entity:
        if (auto status{check_identifier(event.id, "hover entity id")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        add_action("show_entity");
        fields.emplace("id", make_string(event.id.to_string()));
        fields.emplace("uuid", nbt_value{uuid_to_int_array(event.entity_uuid)});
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
    return compound;
}

[[nodiscard]] auto component_to_nbt(const text_component &value,
                                    std::uint32_t depth, encode_state &state)
    -> result<nbt_value> {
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
            return make_string(value.text);
        }
    }
    auto compound{std::make_shared<nbt_compound>()};
    auto &fields{compound->fields};
    if (literal) {
        fields.emplace("text", make_string(value.text));
    } else if (value.translatable) {
        const auto &content{*value.translatable};
        if (auto status{check_encode_text(content.key, "translate")}; !status) {
            return std::unexpected{std::move(status.error())};
        }
        fields.emplace("translate", make_string(content.key));
        if (content.fallback) {
            if (auto status{check_encode_text(*content.fallback, "fallback")};
                !status) {
                return std::unexpected{std::move(status.error())};
            }
            fields.emplace("fallback", make_string(*content.fallback));
        }
        if (content.with.size() > max_text_component_list_size) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "text_component: with list exceeds the element limit")};
        }
        if (!content.with.empty()) {
            auto list{std::make_shared<nbt_list>()};
            list->items.reserve(content.with.size());
            for (const auto &argument : content.with) {
                auto node{argument_to_nbt(argument, depth, state)};
                if (!node) {
                    return std::unexpected{std::move(node.error())};
                }
                list->items.push_back(std::move(*node));
            }
            fields.emplace("with", nbt_value{std::move(list)});
        }
    } else if (value.keybind) {
        if (auto status{check_encode_text(*value.keybind, "keybind")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        fields.emplace("keybind", make_string(*value.keybind));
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
        auto inner{std::make_shared<nbt_compound>()};
        inner->fields.emplace("name", make_string(value.score->name));
        inner->fields.emplace("objective", make_string(value.score->objective));
        fields.emplace("score", nbt_value{std::move(inner)});
    } else if (value.selector) {
        if (auto status{
                check_encode_text(value.selector->selector, "selector")};
            !status) {
            return std::unexpected{std::move(status.error())};
        }
        fields.emplace("selector", make_string(value.selector->selector));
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
        fields.emplace("nbt", make_string(content.path));
        if (content.interpret) {
            fields.emplace("interpret", nbt_value{std::int8_t{1}});
        }
        if (content.plain) {
            fields.emplace("plain", nbt_value{std::int8_t{1}});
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
            fields.emplace("entity", make_string(*content.entity));
        } else if (content.block) {
            if (auto status{check_encode_text(*content.block, "nbt block")};
                !status) {
                return std::unexpected{std::move(status.error())};
            }
            fields.emplace("block", make_string(*content.block));
        } else {
            if (auto status{check_identifier(*content.storage, "nbt storage")};
                !status) {
                return std::unexpected{std::move(status.error())};
            }
            fields.emplace("storage",
                           make_string(content.storage->to_string()));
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
        auto list{std::make_shared<nbt_list>()};
        list->items.reserve(value.extra.size());
        for (const auto &child : value.extra) {
            auto node{component_to_nbt(child, depth + 1U, state)};
            if (!node) {
                return std::unexpected{std::move(node.error())};
            }
            list->items.push_back(std::move(*node));
        }
        fields.emplace("extra", nbt_value{std::move(list)});
    }
    return nbt_value{std::move(compound)};
}

[[nodiscard]] auto find_field(const fields_map &fields, std::string_view name)
    -> const nbt_value * {
    const auto found{fields.find(name)};
    return found == fields.end() ? nullptr : &found->second;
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

[[nodiscard]] auto decode_click_event(const nbt_value &value)
    -> result<text_click_event> {
    const auto *compound{
        std::get_if<std::shared_ptr<nbt_compound>>(&value.data)};
    if (compound == nullptr || !*compound) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       "text_component: click_event must be a compound")};
    }
    const auto &fields{(*compound)->fields};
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
                "text_component: click url must be an http or https URI")};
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
        if (dialog_value->data.index() == 10U) {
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

[[nodiscard]] auto nbt_to_component(const nbt_value &value, std::uint32_t depth,
                                    decode_state &state)
    -> result<text_component>;

[[nodiscard]] auto decode_hover_event(const nbt_value &value,
                                      std::uint32_t depth, decode_state &state)
    -> result<text_hover_event> {
    const auto *compound{
        std::get_if<std::shared_ptr<nbt_compound>>(&value.data)};
    if (compound == nullptr || !*compound) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       "text_component: hover_event must be a compound")};
    }
    const auto &fields{(*compound)->fields};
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
            const auto *component_fields{
                std::get_if<std::shared_ptr<nbt_compound>>(&components->data)};
            if (component_fields == nullptr || !*component_fields) {
                return std::unexpected{make_error(
                    error_code::parse_error,
                    "text_component: hover item components must be a "
                    "compound")};
            }
            if (!(*component_fields)->fields.empty()) {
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
        if (const auto *words{
                std::get_if<std::vector<std::int32_t>>(&uuid_value->data)}) {
            parsed_uuid = uuid_from_int_array(*words);
        } else if (const auto *text{
                       std::get_if<std::string>(&uuid_value->data)}) {
            auto parsed{uuid::parse(*text)};
            if (parsed) {
                parsed_uuid = *parsed;
            }
        }
        if (!parsed_uuid) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: hover entity uuid must be a four-int array "
                "or a canonical uuid string")};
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

[[nodiscard]] auto decode_argument(const nbt_value &value, std::uint32_t depth,
                                   decode_state &state)
    -> result<text_argument> {
    switch (value.data.index()) {
    case 1:
        return text_argument{std::get<std::int8_t>(value.data)};
    case 2:
        return text_argument{std::get<std::int16_t>(value.data)};
    case 3:
        return text_argument{std::get<std::int32_t>(value.data)};
    case 4:
        return text_argument{std::get<std::int64_t>(value.data)};
    case 5:
        return text_argument{std::get<float>(value.data)};
    case 6:
        return text_argument{std::get<double>(value.data)};
    case 8:
        return text_argument{std::get<std::string>(value.data)};
    case 9:
    case 10: {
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

[[nodiscard]] auto nbt_to_component(const nbt_value &value, std::uint32_t depth,
                                    decode_state &state)
    -> result<text_component> {
    if (depth > max_text_component_depth) {
        return std::unexpected{make_error(
            error_code::parse_error, "text_component: nesting is too deep")};
    }
    ++state.nodes;
    if (state.nodes > max_text_component_nodes) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       "text_component: too many component nodes")};
    }
    switch (value.data.index()) {
    case 8:
        return text_component{.text = std::get<std::string>(value.data)};
    case 9: {
        const auto &list{*std::get<std::shared_ptr<nbt_list>>(value.data)};
        if (list.items.empty()) {
            return std::unexpected{
                make_error(error_code::parse_error,
                           "text_component: component list must not be empty")};
        }
        auto first{nbt_to_component(list.items.front(), depth + 1U, state)};
        if (!first) {
            return std::unexpected{std::move(first.error())};
        }
        if (first->extra.size() + list.items.size() - 1U >
            max_text_component_list_size) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: extra list exceeds the element limit")};
        }
        for (std::size_t index{1U}; index < list.items.size(); ++index) {
            auto sibling{
                nbt_to_component(list.items[index], depth + 1U, state)};
            if (!sibling) {
                return std::unexpected{std::move(sibling.error())};
            }
            first->extra.push_back(std::move(*sibling));
        }
        return first;
    }
    case 10: {
        const auto &compound{
            *std::get<std::shared_ptr<nbt_compound>>(value.data)};
        const auto &fields{compound.fields};
        if (!find_field(fields, "type") &&
            (find_field(fields, "sprite") != nullptr ||
             find_field(fields, "player") != nullptr)) {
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
        if (const auto *type_field{find_field(fields, "type")}) {
            auto type_name{as_string(*type_field, "type")};
            if (!type_name) {
                return std::unexpected{std::move(type_name.error())};
            }
            if (*type_name == "object") {
                return std::unexpected{make_error(
                    error_code::unsupported,
                    "text_component: object component is not modelled")};
            }
            if (*type_name == "text") {
                kind = content_kind::text;
            } else if (*type_name == "translatable") {
                kind = content_kind::translatable;
            } else if (*type_name == "keybind") {
                kind = content_kind::keybind;
            } else if (*type_name == "score") {
                kind = content_kind::score;
            } else if (*type_name == "selector") {
                kind = content_kind::selector;
            } else if (*type_name == "nbt") {
                kind = content_kind::nbt;
            } else {
                return std::unexpected{make_error(
                    error_code::parse_error,
                    fmt::format("text_component: unknown component type '{}'",
                                *type_name))};
            }
            const auto required_name =
                kind == content_kind::text           ? "text"
                : kind == content_kind::translatable ? "translate"
                : kind == content_kind::keybind      ? "keybind"
                : kind == content_kind::score        ? "score"
                : kind == content_kind::selector     ? "selector"
                                                     : "nbt";
            if (!presence(required_name)) {
                return std::unexpected{make_error(
                    error_code::parse_error,
                    fmt::format("text_component: component type requires "
                                "the '{}' field",
                                required_name))};
            }
            const std::array<std::pair<std::string_view, bool>, 6> selectors{{
                {"text", true},
                {"translate", kind == content_kind::translatable},
                {"keybind", kind == content_kind::keybind},
                {"score", kind == content_kind::score},
                {"selector", kind == content_kind::selector},
                {"nbt", kind == content_kind::nbt},
            }};
            for (const auto &[name, allowed] : selectors) {
                if (name == required_name) {
                    continue;
                }
                if (!allowed && presence(name)) {
                    return std::unexpected{make_error(
                        error_code::parse_error,
                        "text_component: compound contains conflicting "
                        "content fields")};
                }
            }
            if (kind != content_kind::text && presence("text")) {
                return std::unexpected{make_error(
                    error_code::parse_error,
                    "text_component: compound contains conflicting content "
                    "fields")};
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
                    "text_component: component compound has conflicting "
                    "content fields")};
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
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: fallback and with require translate")};
        }
        if (kind != content_kind::selector && kind != content_kind::nbt &&
            presence("separator")) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: separator requires selector or nbt")};
        }
        if (kind != content_kind::nbt &&
            (presence("interpret") || presence("plain") || presence("entity") ||
             presence("block") || presence("storage") || presence("source"))) {
            return std::unexpected{make_error(
                error_code::parse_error,
                "text_component: nbt data source fields require the nbt "
                "content")};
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
                const auto *list{
                    std::get_if<std::shared_ptr<nbt_list>>(&with_value->data)};
                if (list == nullptr || !*list) {
                    return std::unexpected{
                        make_error(error_code::parse_error,
                                   "text_component: with must be a list")};
                }
                if ((*list)->items.size() > max_text_component_list_size) {
                    return std::unexpected{make_error(
                        error_code::parse_error,
                        "text_component: with exceeds the element limit")};
                }
                content.with.reserve((*list)->items.size());
                for (const auto &argument_value : (*list)->items) {
                    auto argument{
                        decode_argument(argument_value, depth, state)};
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
            const auto *score_compound{
                score_field == nullptr
                    ? nullptr
                    : std::get_if<std::shared_ptr<nbt_compound>>(
                          &score_field->data)};
            if (score_compound == nullptr || !*score_compound) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: score must be a compound")};
            }
            const auto &score_fields{(*score_compound)->fields};
            if (auto status{check_fields_allowed(
                    score_fields, {"name", "objective"}, "score")};
                !status) {
                return std::unexpected{std::move(status.error())};
            }
            const auto *name_field{find_field(score_fields, "name")};
            const auto *objective_field{find_field(score_fields, "objective")};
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
                    "text_component: interpret and plain cannot both be "
                    "true")};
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
                const bool matches{
                    (*source_name == "entity" && content.entity) ||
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
            const auto *list{
                std::get_if<std::shared_ptr<nbt_list>>(&extra_value->data)};
            if (list == nullptr || !*list) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: extra must be a list")};
            }
            if ((*list)->items.empty()) {
                return std::unexpected{
                    make_error(error_code::parse_error,
                               "text_component: extra must not be empty")};
            }
            if ((*list)->items.size() > max_text_component_list_size) {
                return std::unexpected{make_error(
                    error_code::parse_error,
                    "text_component: extra exceeds the element limit")};
            }
            component.extra.reserve((*list)->items.size());
            for (const auto &child_value : (*list)->items) {
                auto child{nbt_to_component(child_value, depth + 1U, state)};
                if (!child) {
                    return std::unexpected{std::move(child.error())};
                }
                component.extra.push_back(std::move(*child));
            }
        }
        return component;
    }
    default:
        return std::unexpected{make_error(
            error_code::parse_error,
            fmt::format("text_component: tag type {} is not a component",
                        tag_id(value)))};
    }
}

} // namespace

auto encode_text_component(writer &out, const text_component &value) -> status {
    encode_state state{};
    auto root{component_to_nbt(value, 1U, state)};
    if (!root) {
        return std::unexpected{std::move(root.error())};
    }
    std::vector<std::byte> bytes;
    nbt_encoder encoder{bytes};
    if (auto status{encoder.write_byte(tag_id(*root))}; !status) {
        return status;
    }
    if (auto status{encoder.write_payload(*root)}; !status) {
        return status;
    }
    out.write_bytes(bytes);
    return status_ok();
}

auto decode_text_component(reader &in, text_component &value) -> status {
    nbt_parser parser{in, nbt_max_tree_depth, nbt_max_nodes};
    auto root{parser.parse_root()};
    if (!root) {
        return std::unexpected{std::move(root.error())};
    }
    const auto root_tag{tag_id(*root)};
    if (root_tag != 8U && root_tag != 9U && root_tag != 10U) {
        return std::unexpected{make_error(
            error_code::unsupported,
            fmt::format("text_component: tag type {} is not supported",
                        root_tag))};
    }
    decode_state state{};
    auto decoded{nbt_to_component(*root, 1U, state)};
    if (!decoded) {
        return std::unexpected{std::move(decoded.error())};
    }
    value = std::move(*decoded);
    return status_ok();
}

} // namespace refrain::net
