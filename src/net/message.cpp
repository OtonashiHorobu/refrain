// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/net/base.hpp>
#include <refrain/net/message.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <fmt/format.h>

namespace refrain::net {
namespace {

[[nodiscard]] auto unusable(std::string_view subject) -> error {
    return make_error(error_code::invalid_argument,
                      fmt::format("message: {} is not usable", subject));
}

[[nodiscard]] auto key_segment_valid(std::string_view segment) noexcept
    -> bool {
    if (segment.empty() || segment.size() > 64U) {
        return false;
    }
    for (const char character : segment) {
        const bool valid = (character >= 'a' && character <= 'z') ||
                           (character >= 'A' && character <= 'Z') ||
                           (character >= '0' && character <= '9') ||
                           character == '_' || character == '-';
        if (!valid) {
            return false;
        }
    }
    return true;
}

/// Count the characters of a string the way the component codec bounds them: by
/// code point, measured on the lead byte so a continuation byte is never
/// counted twice. Every code point the codec accepts is in the Basic
/// Multilingual Plane and is one UTF-16 unit.
[[nodiscard]] auto utf16_units(std::string_view text) noexcept -> std::size_t {
    std::size_t units{0};
    for (const char character : text) {
        const auto byte{static_cast<unsigned char>(character)};
        if (byte < 0x80U || byte >= 0xC0U) {
            ++units;
        }
    }
    return units;
}

/// Trim a string to the two limits a component string field carries: at most
/// `max_units` characters and at most `max_bytes` of UTF-8. The scan stops on a
/// sequence boundary so a cut never leaves half of a multi-byte character
/// behind.
[[nodiscard]] auto clamp_component_text_view(std::string_view text,
                                             std::size_t max_units,
                                             std::size_t max_bytes)
    -> std::string_view {
    std::size_t units{0};
    std::size_t bytes{0};
    for (std::size_t index{0}; index < text.size();) {
        const auto byte{static_cast<unsigned char>(text[index])};
        std::size_t width{1U};
        if (byte >= 0xC0U && byte < 0xE0U) {
            width = 2U;
        } else if (byte >= 0xE0U && byte < 0xF0U) {
            width = 3U;
        } else if (byte >= 0xF0U) {
            width = 4U;
        }
        width = std::min(width, text.size() - index);
        if (units == max_units || bytes + width > max_bytes) {
            return text.substr(0, index);
        }
        ++units;
        bytes += width;
        index += width;
    }
    return text;
}

[[nodiscard]] auto boolean_text(bool value) -> std::string {
    return value ? std::string{"true"} : std::string{"false"};
}

/// The shortest decimal form that round-trips, with the decimal point Java's
/// `Double.toString` and `Float.toString` always print.
template <typename T> [[nodiscard]] auto real_text(T value) -> std::string {
    if (std::isnan(value)) {
        return std::string{"NaN"};
    }
    if (std::isinf(value)) {
        return value > 0 ? std::string{"Infinity"} : std::string{"-Infinity"};
    }
    std::string text{fmt::format("{}", value)};
    if (text.find_first_of(".eEnN") == std::string_view::npos) {
        text += ".0";
    }
    return text;
}

/// Append one JSON string with escaping, dropping control characters that would
/// make the document invalid rather than emitting a broken reason field.
void append_json_string(std::string &out, std::string_view text) {
    out.push_back('"');
    for (const char character : text) {
        const auto byte{static_cast<unsigned char>(character)};
        switch (character) {
        case '"':
            out += R"(\")";
            break;
        case '\\':
            out += R"(\\)";
            break;
        case '\n':
            out += R"(\n)";
            break;
        case '\r':
            out += R"(\r)";
            break;
        case '\t':
            out += R"(\t)";
            break;
        case '\b':
            out += R"(\b)";
            break;
        case '\f':
            out += R"(\f)";
            break;
        default:
            if (byte < 0x20U || byte == 0x7FU) {
                out += fmt::format(R"(\u{:04x})", byte);
            } else {
                out.push_back(character);
            }
            break;
        }
    }
    out.push_back('"');
}

/// Shared budget for one rendering pass: nodes visited and bytes produced. Both
/// bounds are checked as work happens so an over-limit tree costs a bounded
/// amount of time and never yields a truncated rendering.
struct render_state {
    std::size_t nodes{0};
    std::size_t bytes{0};
};

[[nodiscard]] auto render_component(const text_component &component,
                                    std::uint32_t depth, render_state &state,
                                    std::string &out) -> status;

[[nodiscard]] auto render_argument(const text_argument &argument,
                                   std::uint32_t depth, render_state &state)
    -> result<std::string> {
    return std::visit(
        [&](const auto &alternative) -> result<std::string> {
            using stored = std::remove_cvref_t<decltype(alternative)>;
            if constexpr (std::is_same_v<stored, std::string>) {
                return alternative;
            } else if constexpr (std::is_same_v<stored, bool>) {
                return boolean_text(alternative);
            } else if constexpr (std::is_same_v<stored, float>) {
                return real_text(alternative);
            } else if constexpr (std::is_same_v<stored, double>) {
                return real_text(alternative);
            } else if constexpr (std::is_same_v<stored, text_component_ref>) {
                if (!alternative) {
                    return std::string{"null"};
                }
                std::string nested{};
                if (auto status{render_component(*alternative, depth + 1U,
                                                 state, nested)};
                    !status) {
                    return std::unexpected{std::move(status.error())};
                }
                return nested;
            } else {
                return std::to_string(alternative);
            }
        },
        argument.value);
}

[[nodiscard]] auto put(std::string &out, std::string_view text,
                       render_state &state) -> status {
    // A string the wire codec would reject has no English rendering either, so
    // a malformed component is reported instead of being rendered as if it were
    // valid.
    if (!component_text_is_valid(text)) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: component text is not valid UTF-8 BMP text")};
    }
    if (text.size() > max_rendered_message_bytes - state.bytes) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: rendered text exceeds the size limit")};
    }
    state.bytes += text.size();
    out.append(text);
    return status_ok();
}

[[nodiscard]] auto render_component(const text_component &component,
                                    std::uint32_t depth, render_state &state,
                                    std::string &out) -> status {
    if (depth > max_text_component_depth) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: component tree is too deep to render")};
    }
    if (++state.nodes > max_text_component_nodes) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: component tree is too large to render")};
    }
    // Siblings render after the content they follow, in list order, matching
    // the order a client concatenates them in.
    const auto finish = [&](std::string_view head) -> status {
        if (auto status{put(out, head, state)}; !status) {
            return status;
        }
        for (const auto &sibling : component.extra) {
            if (auto status{render_component(sibling, depth + 1U, state, out)};
                !status) {
                return status;
            }
        }
        return status_ok();
    };
    if (component.translatable) {
        const auto &content{*component.translatable};
        std::vector<std::string> rendered{};
        rendered.reserve(content.with.size());
        for (const auto &argument : content.with) {
            auto text{render_argument(argument, depth, state)};
            if (!text) {
                return std::unexpected{std::move(text.error())};
            }
            rendered.push_back(std::move(*text));
        }
        std::string_view fallback{content.key};
        if (content.fallback && !content.fallback->empty()) {
            fallback = *content.fallback;
        }
        return finish(format_english(fallback, rendered));
    }
    if (component.keybind) {
        // A keybind resolves against the recipient's key settings, so the
        // binding name is the only text the server has.
        return finish(*component.keybind);
    }
    if (component.score) {
        return finish(component.score->objective);
    }
    if (component.selector) {
        return finish(component.selector->selector);
    }
    if (component.nbt) {
        return finish(component.nbt->path);
    }
    return finish(component.text);
}

/// Check one component string field against the codec's rules, so an invalid
/// string is reported at build time rather than at encode time.
[[nodiscard]] auto check_string(std::string_view text, std::string_view field)
    -> status {
    if (!component_text_is_valid(text)) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("message: {} is not valid component text", field))};
    }
    if (utf16_units(text) > max_message_argument_chars) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("message: {} exceeds the character limit", field))};
    }
    return status_ok();
}

} // namespace

// --- message keys ----------------------------------------------------------

auto message_key::is_valid(std::string_view text) noexcept -> bool {
    if (text.empty() || text.size() > max_message_key_bytes) {
        return false;
    }
    if (text.front() == '.' || text.back() == '.') {
        return false;
    }
    std::size_t segments{0};
    std::size_t start{0};
    for (std::size_t index{0}; index <= text.size(); ++index) {
        if (index != text.size() && text[index] != '.') {
            continue;
        }
        if (!key_segment_valid(text.substr(start, index - start))) {
            return false;
        }
        ++segments;
        start = index + 1U;
    }
    return segments >= 2U;
}

auto message_key::parse(std::string_view text) -> result<message_key> {
    if (!is_valid(text)) {
        return std::unexpected{unusable("message key")};
    }
    return message_key{std::string{text}};
}

auto message_key::namespace_part() const noexcept -> std::string_view {
    const auto dot{text_.find('.')};
    return dot == std::string::npos ? std::string_view{text_}
                                    : std::string_view{text_}.substr(0, dot);
}

auto message_key::path_part() const noexcept -> std::string_view {
    const auto dot{text_.find('.')};
    return dot == std::string::npos ? std::string_view{}
                                    : std::string_view{text_}.substr(dot + 1U);
}

// --- arguments -------------------------------------------------------------

auto message_argument::to_text_argument() const -> text_argument {
    return std::visit(
        [](const auto &alternative) -> text_argument {
            using stored = std::remove_cvref_t<decltype(alternative)>;
            if constexpr (std::is_same_v<stored, text_component>) {
                return text_argument{text_component_ref{alternative}};
            } else {
                return text_argument{alternative};
            }
        },
        value);
}

// --- messages --------------------------------------------------------------

auto player_message::make(std::string_view key, std::string fallback,
                          std::vector<message_argument> arguments)
    -> result<player_message> {
    auto parsed{message_key::parse(key)};
    if (!parsed) {
        return std::unexpected{std::move(parsed.error())};
    }
    if (fallback.empty()) {
        return std::unexpected{unusable("empty fallback")};
    }
    if (fallback.size() > max_message_fallback_bytes) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: fallback exceeds the size limit")};
    }
    if (auto status{check_string(fallback, "fallback")}; !status) {
        return std::unexpected{std::move(status.error())};
    }
    if (arguments.size() > max_message_arguments) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: too many arguments for one message")};
    }
    for (const auto &argument : arguments) {
        if (const auto *nested = std::get_if<text_component>(&argument.value);
            nested != nullptr) {
            if (auto status{component_is_valid(*nested)}; !status) {
                return std::unexpected{std::move(status.error())};
            }
            continue;
        }
        if (const auto *text = std::get_if<std::string>(&argument.value);
            text != nullptr) {
            if (auto status{check_string(*text, "string argument")}; !status) {
                return std::unexpected{std::move(status.error())};
            }
        }
    }
    player_message built{.key = std::move(*parsed),
                         .fallback = std::move(fallback),
                         .arguments = std::move(arguments)};
    // Every field is bounded above, yet the assembled tree can still exceed the
    // component byte or node limits. Checking the whole component here is what
    // makes the documented promise hold: a message that builds is a message the
    // transport can encode, so a caller never has to guess whether the send
    // will silently fail later.
    if (auto status{component_is_valid(built.to_text_component())}; !status) {
        return std::unexpected{std::move(status.error())};
    }
    return built;
}

auto player_message::to_text_component() const -> text_component {
    if (key.text().empty()) {
        // Final text: a literal component, so a client shows it verbatim and a
        // percent sign in it is not read as a template placeholder. Arguments
        // cannot belong to text that is already finished, so the message
        // carries none; a caller that needs a dynamic value uses a keyed
        // message.
        return text_component::literal(fallback);
    }
    std::vector<text_argument> with{};
    with.reserve(arguments.size());
    for (const auto &argument : arguments) {
        with.push_back(argument.to_text_argument());
    }
    return text_component::translatable_text(
        std::string{key.text()}, std::string{fallback}, std::move(with));
}

auto player_message::from_text_component(const text_component &component)
    -> result<player_message> {
    if (!component.translatable) {
        // A plain string component with nothing else attached carries text that
        // is already final. Siblings and style are refused rather than dropped,
        // because a message that lost part of what it showed would still look
        // like it succeeded.
        if (!component.text.empty() && component.extra.empty() &&
            component.style == text_style{} && !component.keybind &&
            !component.score && !component.selector && !component.nbt) {
            return player_message{
                .key = message_key{},
                .fallback = component.text,
                .arguments = {},
            };
        }
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: component is not translatable")};
    }
    const auto &content{*component.translatable};
    if (!content.fallback) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: component carries no english fallback")};
    }
    std::vector<message_argument> arguments{};
    arguments.reserve(content.with.size());
    for (const auto &argument : content.with) {
        const auto converted{std::visit(
            [](const auto &alternative) -> message_argument {
                using stored = std::remove_cvref_t<decltype(alternative)>;
                if constexpr (std::is_same_v<stored, std::string>) {
                    return message_argument{alternative};
                } else if constexpr (std::is_same_v<stored, bool>) {
                    return message_argument{alternative};
                } else if constexpr (std::is_same_v<stored, std::int8_t>) {
                    return message_argument{
                        static_cast<std::int32_t>(alternative)};
                } else if constexpr (std::is_same_v<stored, std::int16_t>) {
                    return message_argument{
                        static_cast<std::int32_t>(alternative)};
                } else if constexpr (std::is_same_v<stored, std::int32_t>) {
                    return message_argument{alternative};
                } else if constexpr (std::is_same_v<stored, std::int64_t>) {
                    return message_argument{alternative};
                } else if constexpr (std::is_same_v<stored, float>) {
                    return message_argument{static_cast<double>(alternative)};
                } else if constexpr (std::is_same_v<stored, double>) {
                    return message_argument{alternative};
                } else {
                    return message_argument{alternative ? *alternative
                                                        : text_component{}};
                }
            },
            argument.value)};
        arguments.push_back(std::move(converted));
    }
    return make(content.key, *content.fallback, std::move(arguments));
}

// --- text safety -----------------------------------------------------------

auto component_text_is_valid(std::string_view text) noexcept -> bool {
    if (text.size() > 0xFFFFU || !is_valid_utf8(text)) {
        return false;
    }
    for (const char character : text) {
        const auto byte{static_cast<unsigned char>(character)};
        if (byte == 0U || byte >= 0xF0U) {
            return false;
        }
    }
    return true;
}

auto sanitize_component_text(std::string_view text) -> std::string {
    std::string clean{};
    clean.reserve(text.size());
    for (std::size_t index{0}; index < text.size();) {
        const auto byte{static_cast<unsigned char>(text[index])};
        std::size_t width{1U};
        if (byte >= 0xC0U && byte < 0xE0U) {
            width = 2U;
        } else if (byte >= 0xE0U && byte < 0xF0U) {
            width = 3U;
        } else if (byte >= 0xF0U) {
            width = 4U;
        }
        if (byte == 0U) {
            // A NUL byte is the one character the codec rejects in every form.
            ++index;
            continue;
        }
        const auto sequence{
            text.substr(index, std::min(width, text.size() - index))};
        if (!is_valid_utf8(sequence)) {
            // A stray continuation byte, an invalid lead byte or a truncated
            // sequence: advance one byte and rescan, so valid text that follows
            // an unsupported byte is not swallowed with it.
            ++index;
            continue;
        }
        if (byte >= 0xF0U) {
            // A well-formed supplementary code point is one code point the
            // codec cannot carry: drop the whole sequence, keeping the rest
            // deliverable.
            index += width;
            continue;
        }
        if (width == 1U) {
            clean.push_back(text[index]);
        } else {
            clean.append(sequence);
        }
        index += width;
    }
    return std::string{
        clamp_component_text_view(clean, max_message_argument_chars, 0xFFFFU)};
}

auto make_message(const known_message &text,
                  std::vector<message_argument> arguments)
    -> result<player_message> {
    return player_message::make(text.key, std::string{text.fallback},
                                std::move(arguments));
}

auto make_message(std::string_view key, std::string fallback,
                  std::vector<message_argument> arguments)
    -> result<player_message> {
    return player_message::make(key, std::move(fallback), std::move(arguments));
}

auto static_message(const known_message &text) -> player_message {
    auto built{player_message::make(text.key, std::string{text.fallback}, {})};
    if (built) {
        return *built;
    }
    // A reviewed entry that does not validate would otherwise drop the message
    // entirely; sending its English text as final content keeps the player
    // informed, and the test that asserts the table's entries stay valid is
    // what surfaces the defect.
    return player_message{
        .key = message_key{},
        .fallback =
            std::string{text.fallback.empty() ? text.key : text.fallback},
        .arguments = {}};
}

auto clamp_component_text(std::string_view text) -> std::string {
    const auto clean{sanitize_component_text(text)};
    if (clean.size() <= max_message_fallback_bytes) {
        return clean;
    }
    // Cut on a character boundary: a byte-position cut would leave half of a
    // multi-byte character, which is not valid UTF-8 and would be rejected
    // outright instead of arriving shortened.
    const auto clipped{clamp_component_text_view(
        clean, max_message_fallback_bytes + 1U, max_message_fallback_bytes)};
    return std::string{clipped};
}

auto literal_message(std::string text) -> result<player_message> {
    if (text.empty()) {
        return std::unexpected{unusable("empty literal message")};
    }
    if (!component_text_is_valid(text)) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: literal text is not valid component text")};
    }
    if (text.size() > max_message_fallback_bytes) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: literal text exceeds the size limit")};
    }
    return player_message{
        .key = message_key{}, .fallback = std::move(text), .arguments = {}};
}

// --- english rendering -----------------------------------------------------

auto format_english(std::string_view fallback,
                    std::span<const message_argument> arguments)
    -> std::string {
    std::vector<std::string> rendered{};
    rendered.reserve(arguments.size());
    for (const auto &argument : arguments) {
        rendered.push_back(std::visit(
            [](const auto &alternative) -> std::string {
                using stored = std::remove_cvref_t<decltype(alternative)>;
                if constexpr (std::is_same_v<stored, std::string>) {
                    return alternative;
                } else if constexpr (std::is_same_v<stored, bool>) {
                    return boolean_text(alternative);
                } else if constexpr (std::is_same_v<stored, double>) {
                    return real_text(alternative);
                } else if constexpr (std::is_same_v<stored, text_component>) {
                    return render_english(alternative).value_or(std::string{});
                } else {
                    return std::to_string(alternative);
                }
            },
            argument.value));
    }
    return format_english(fallback, rendered);
}

auto format_english(std::string_view fallback,
                    std::span<const std::string> arguments) -> std::string {
    if (fallback.find('%') == std::string_view::npos) {
        return std::string{fallback};
    }
    std::string out{};
    out.reserve(fallback.size() + arguments.size() * 8U);
    std::size_t cursor{0};
    std::size_t sequence{0};
    while (cursor < fallback.size()) {
        const auto percent{fallback.find('%', cursor)};
        if (percent == std::string_view::npos) {
            out.append(fallback.substr(cursor));
            break;
        }
        out.append(fallback.substr(cursor, percent - cursor));
        const auto after{percent + 1U};
        if (after == fallback.size()) {
            // A trailing percent sign is not a placeholder: the raw template is
            // what a client shows for it.
            return std::string{fallback};
        }
        if (fallback[after] == '%') {
            out.push_back('%');
            cursor = after + 1U;
            continue;
        }
        std::size_t index{after};
        std::size_t position{0};
        bool explicit_position{false};
        while (index < fallback.size() && fallback[index] >= '0' &&
               fallback[index] <= '9') {
            if (position > max_message_arguments) {
                return std::string{fallback};
            }
            position = position * 10U +
                       static_cast<std::size_t>(fallback[index] - '0');
            explicit_position = true;
            ++index;
        }
        if (explicit_position) {
            if (index == fallback.size() || fallback[index] != '$') {
                return std::string{fallback};
            }
            ++index;
            if (position == 0U) {
                return std::string{fallback};
            }
            --position;
        } else {
            position = sequence++;
        }
        if (index == fallback.size() || fallback[index] != 's') {
            return std::string{fallback};
        }
        if (position >= arguments.size()) {
            return std::string{fallback};
        }
        out.append(arguments[position]);
        cursor = index + 1U;
    }
    return out;
}

auto render_english(const text_component &component) -> result<std::string> {
    render_state state{};
    std::string out{};
    if (auto status{render_component(component, 1U, state, out)}; !status) {
        return std::unexpected{std::move(status.error())};
    }
    return out;
}

auto render_english(const player_message &message) -> result<std::string> {
    return render_english(message.to_text_component());
}

auto component_is_valid(const text_component &component) -> status {
    // The encoder is the authority on the tree, so validate by rendering (which
    // enforces the component text rules and the node bound) and then encoding
    // into a scratch buffer, instead of re-deriving those rules here.
    if (auto rendered{render_english(component)}; !rendered) {
        return std::unexpected{std::move(rendered.error())};
    }
    std::vector<std::byte> scratch;
    writer out{scratch};
    return encode_text_component(out, component);
}

namespace {

/// One JSON writing pass: the same bounds the renderer enforces, so a tree that
/// renders is a tree that serializes.
struct json_state {
    std::size_t nodes{0};
    std::size_t bytes{0};
};

[[nodiscard]] auto json_put(std::string &out, std::string_view text,
                            json_state &state) -> status {
    if (text.size() > max_rendered_message_bytes - state.bytes) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: component JSON exceeds the size limit")};
    }
    state.bytes += text.size();
    out.append(text);
    return status_ok();
}

/// Append one JSON string. `append_json_string` writes the surrounding quotes,
/// so they are not added a second time here.
[[nodiscard]] auto json_quoted(std::string &out, std::string_view text,
                               json_state &state) -> status {
    if (!component_text_is_valid(text)) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: component text is not valid UTF-8 BMP text")};
    }
    std::string quoted;
    append_json_string(quoted, text);
    return json_put(out, quoted, state);
}

[[nodiscard]] auto component_to_json_body(const text_component &component,
                                          std::uint32_t depth,
                                          json_state &state, std::string &out)
    -> status;

[[nodiscard]] auto argument_to_json(const text_argument &argument,
                                    std::uint32_t depth, json_state &state,
                                    std::string &out) -> status {
    return std::visit(
        [&](const auto &alternative) -> status {
            using stored = std::remove_cvref_t<decltype(alternative)>;
            if constexpr (std::is_same_v<stored, std::string>) {
                if (!component_text_is_valid(alternative)) {
                    return std::unexpected{unusable("string argument")};
                }
                return json_quoted(out, alternative, state);
            } else if constexpr (std::is_same_v<stored, bool>) {
                return json_put(out, boolean_text(alternative), state);
            } else if constexpr (std::is_same_v<stored, float> ||
                                 std::is_same_v<stored, double>) {
                return json_put(out, real_text(alternative), state);
            } else if constexpr (std::is_same_v<stored, text_component_ref>) {
                if (!alternative) {
                    return json_put(out, R"("")", state);
                }
                return component_to_json_body(*alternative, depth + 1U, state,
                                              out);
            } else {
                return json_put(out, std::to_string(alternative), state);
            }
        },
        argument.value);
}

[[nodiscard]] auto component_to_json_body(const text_component &component,
                                          std::uint32_t depth,
                                          json_state &state, std::string &out)
    -> status {
    if (depth > max_text_component_depth) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: component tree is too deep to serialize")};
    }
    if (++state.nodes > max_text_component_nodes) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "message: component tree is too large to serialize")};
    }
    if (component.style != text_style{}) {
        // The style fields have the same names in JSON as in network NBT, but
        // this server never originates styled text on the JSON path; writing a
        // partial encoder would silently drop a colour or an event.
        return std::unexpected{
            make_error(error_code::unsupported,
                       "message: styled component JSON is not supported")};
    }
    if (component.nbt) {
        return std::unexpected{
            make_error(error_code::unsupported,
                       "message: NBT component JSON is not supported")};
    }
    if (auto status{json_put(out, "{", state)}; !status) {
        return status;
    }
    bool first{true};
    const auto comma = [&out, &first, &state]() -> status {
        if (!first) {
            return json_put(out, ",", state);
        }
        first = false;
        return status_ok();
    };
    if (component.translatable) {
        const auto &content{*component.translatable};
        if (auto status{comma()}; !status) {
            return status;
        }
        if (auto status{json_put(out, R"("translate":)", state)}; !status) {
            return status;
        }
        if (auto status{json_quoted(out, content.key, state)}; !status) {
            return status;
        }
        if (content.fallback) {
            if (auto status{comma()}; !status) {
                return status;
            }
            if (auto status{json_put(out, R"("fallback":)", state)}; !status) {
                return status;
            }
            if (auto status{json_quoted(out, *content.fallback, state)};
                !status) {
                return status;
            }
        }
        if (!content.with.empty()) {
            if (auto status{comma()}; !status) {
                return status;
            }
            if (auto status{json_put(out, R"("with":[)", state)}; !status) {
                return status;
            }
            for (std::size_t index{0}; index < content.with.size(); ++index) {
                if (index != 0U) {
                    if (auto status{json_put(out, ",", state)}; !status) {
                        return status;
                    }
                }
                if (auto status{argument_to_json(content.with[index], depth,
                                                 state, out)};
                    !status) {
                    return status;
                }
            }
            if (auto status{json_put(out, "]", state)}; !status) {
                return status;
            }
        }
    } else if (component.keybind) {
        if (auto status{comma()}; !status) {
            return status;
        }
        if (auto status{json_put(out, R"("keybind":)", state)}; !status) {
            return status;
        }
        if (auto status{json_quoted(out, *component.keybind, state)}; !status) {
            return status;
        }
    } else if (component.score) {
        if (auto status{comma()}; !status) {
            return status;
        }
        if (auto status{json_put(out, R"("score":{"name":)", state)}; !status) {
            return status;
        }
        if (auto status{json_quoted(out, component.score->name, state)};
            !status) {
            return status;
        }
        if (auto status{json_put(out, R"(,"objective":)", state)}; !status) {
            return status;
        }
        if (auto status{json_quoted(out, component.score->objective, state)};
            !status) {
            return status;
        }
        if (auto status{json_put(out, "}", state)}; !status) {
            return status;
        }
    } else if (component.selector) {
        if (auto status{comma()}; !status) {
            return status;
        }
        if (auto status{json_put(out, R"("selector":)", state)}; !status) {
            return status;
        }
        if (auto status{json_quoted(out, component.selector->selector, state)};
            !status) {
            return status;
        }
    } else {
        if (auto status{comma()}; !status) {
            return status;
        }
        if (auto status{json_put(out, R"("text":)", state)}; !status) {
            return status;
        }
        if (auto status{json_quoted(out, component.text, state)}; !status) {
            return status;
        }
    }
    if (!component.extra.empty()) {
        if (auto status{comma()}; !status) {
            return status;
        }
        if (auto status{json_put(out, R"("extra":[)", state)}; !status) {
            return status;
        }
        for (std::size_t index{0}; index < component.extra.size(); ++index) {
            if (index != 0U) {
                if (auto status{json_put(out, ",", state)}; !status) {
                    return status;
                }
            }
            if (auto status{component_to_json_body(component.extra[index],
                                                   depth, state, out)};
                !status) {
                return status;
            }
        }
        if (auto status{json_put(out, "]", state)}; !status) {
            return status;
        }
    }
    return json_put(out, "}", state);
}

} // namespace

auto component_to_json(const text_component &component) -> result<std::string> {
    json_state state{};
    std::string out{};
    if (auto status{component_to_json_body(component, 1U, state, out)};
        !status) {
        return std::unexpected{std::move(status.error())};
    }
    return out;
}

} // namespace refrain::net
