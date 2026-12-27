// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/net/wire.hpp>

#include <boost/ut.hpp>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace boost::ut;

namespace net = refrain::net;

using bytes = std::vector<std::byte>;

void append_u8(bytes &out, std::uint8_t value) {
    out.push_back(static_cast<std::byte>(value));
}

void append_u16(bytes &out, std::uint16_t value) {
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
}

void append_u32(bytes &out, std::uint32_t value) {
    append_u8(out, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
}

void append_i32(bytes &out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_i64(bytes &out, std::int64_t value) {
    const auto raw{static_cast<std::uint64_t>(value)};
    append_u32(out, static_cast<std::uint32_t>((raw >> 32U) & 0xFFFFFFFFU));
    append_u32(out, static_cast<std::uint32_t>(raw & 0xFFFFFFFFU));
}

void append_raw(bytes &out, std::string_view text) {
    for (const char character : text) {
        out.push_back(
            static_cast<std::byte>(static_cast<unsigned char>(character)));
    }
}

auto string_payload(std::string_view text) -> bytes {
    bytes out;
    append_u16(out, static_cast<std::uint16_t>(text.size()));
    append_raw(out, text);
    return out;
}

auto field(std::uint8_t type, std::string_view name, const bytes &payload)
    -> bytes {
    bytes out;
    append_u8(out, type);
    append_u16(out, static_cast<std::uint16_t>(name.size()));
    append_raw(out, name);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

auto string_field(std::string_view name, std::string_view value) -> bytes {
    return field(8, name, string_payload(value));
}

auto byte_field(std::string_view name, std::int8_t value) -> bytes {
    bytes payload;
    append_u8(payload, static_cast<std::uint8_t>(value));
    return field(1, name, payload);
}

auto int_field(std::string_view name, std::int32_t value) -> bytes {
    bytes payload;
    append_i32(payload, value);
    return field(3, name, payload);
}

auto float_payload(float value) -> bytes {
    bytes payload;
    const auto bits{std::bit_cast<std::uint32_t>(value)};
    append_u32(payload, bits);
    return payload;
}

auto double_field(std::string_view name, double value) -> bytes {
    bytes payload;
    const auto bits{std::bit_cast<std::uint64_t>(value)};
    append_i64(payload, static_cast<std::int64_t>(bits));
    return field(6, name, payload);
}

auto list_payload(std::uint8_t element_type, const std::vector<bytes> &elements)
    -> bytes {
    bytes out;
    append_u8(out, element_type);
    append_i32(out, static_cast<std::int32_t>(elements.size()));
    for (const auto &element : elements) {
        out.insert(out.end(), element.begin(), element.end());
    }
    return out;
}

auto list_field(std::string_view name, std::uint8_t element_type,
                const std::vector<bytes> &elements) -> bytes {
    return field(9, name, list_payload(element_type, elements));
}

auto compound_payload(const std::vector<bytes> &fields) -> bytes {
    bytes out;
    for (const auto &entry : fields) {
        out.insert(out.end(), entry.begin(), entry.end());
    }
    append_u8(out, 0);
    return out;
}

auto nested_compound_field(std::string_view name,
                           const std::vector<bytes> &fields) -> bytes {
    return field(10, name, compound_payload(fields));
}

auto root_compound(const std::vector<bytes> &fields) -> bytes {
    bytes out;
    append_u8(out, 10);
    const auto payload{compound_payload(fields)};
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

auto root_list(std::uint8_t element_type, const std::vector<bytes> &elements)
    -> bytes {
    bytes out;
    append_u8(out, 9);
    const auto payload{list_payload(element_type, elements)};
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

auto wrap_element(std::uint8_t type, const bytes &payload) -> bytes {
    return compound_payload({field(type, "", payload)});
}

auto encode_result(const net::text_component &value, bytes &out)
    -> refrain::status {
    net::writer writer{out};
    return net::encode_text_component(writer, value);
}

auto encode_ok(const net::text_component &value) -> bytes {
    bytes out;
    const auto status{encode_result(value, out)};
    expect(static_cast<bool>(status));
    return out;
}

auto decode_result(std::span<const std::byte> input, net::text_component &out)
    -> refrain::status {
    net::reader reader{input};
    return net::decode_text_component(reader, out);
}

auto decode_ok(std::span<const std::byte> input) -> net::text_component {
    net::text_component out{};
    const auto status{decode_result(input, out)};
    expect(static_cast<bool>(status));
    return out;
}

auto decode_code(std::span<const std::byte> input) -> refrain::error_code {
    net::text_component out{};
    const auto status{decode_result(input, out)};
    if (status) {
        return refrain::error_code::success;
    }
    return status.error().code;
}

auto encode_code(const net::text_component &value) -> refrain::error_code {
    bytes out;
    const auto status{encode_result(value, out)};
    if (status) {
        return refrain::error_code::success;
    }
    return status.error().code;
}

void check_equal(bool condition) { expect(condition); }

auto round_trip(const net::text_component &value) -> net::text_component {
    const auto encoded{encode_ok(value)};
    const auto decoded{decode_ok(encoded)};
    check_equal(decoded == value);
    check_equal(encode_ok(decoded) == encoded);
    return decoded;
}

auto contains_text(const bytes &data, std::string_view needle) -> bool {
    if (needle.size() > data.size()) {
        return false;
    }
    for (std::size_t index{0}; index + needle.size() <= data.size(); ++index) {
        bool matches{true};
        for (std::size_t offset{0}; offset < needle.size(); ++offset) {
            const auto actual{static_cast<unsigned char>(data[index + offset])};
            if (actual != static_cast<unsigned char>(needle[offset])) {
                matches = false;
                break;
            }
        }
        if (matches) {
            return true;
        }
    }
    return false;
}

auto nested_components(std::size_t levels) -> bytes {
    // Build one compound payload per nesting level, innermost first.
    bytes payload{compound_payload({string_field("text", "x")})};
    for (std::size_t level{1}; level < levels; ++level) {
        bytes extra_payload;
        append_u8(extra_payload, 10);
        append_i32(extra_payload, 1);
        extra_payload.insert(extra_payload.end(), payload.begin(),
                             payload.end());
        bytes compound{string_field("text", "x")};
        const auto extra_entry{field(9, "extra", extra_payload)};
        compound.insert(compound.end(), extra_entry.begin(), extra_entry.end());
        append_u8(compound, 0);
        payload = std::move(compound);
    }
    bytes out;
    append_u8(out, 10);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

const suite tests = [] {
    "plain string compatibility keeps the string tag encoding"_test = [] {
        const net::text_component value{.text = "Hello"};
        const bytes expected{std::byte{8},   std::byte{0},   std::byte{5},
                             std::byte{'H'}, std::byte{'e'}, std::byte{'l'},
                             std::byte{'l'}, std::byte{'o'}};
        check_equal(encode_ok(value) == expected);
        const auto decoded{decode_ok(expected)};
        check_equal(decoded == value);
        expect(decoded.text == "Hello");
        expect(!decoded.translatable.has_value());
        expect(!decoded.style.color.has_value());

        const net::text_component empty{};
        check_equal(encode_ok(empty) ==
                    bytes{std::byte{8}, std::byte{0}, std::byte{0}});
        check_equal(decode_ok(encode_ok(empty)) == empty);
        check_equal(net::text_component::literal("Hi") ==
                    net::text_component{.text = "Hi"});
    };

    "translatable component encodes the exact network nbt schema"_test = [] {
        const auto value{net::text_component::translatable_text(
            "refrain.greet", "Hello, %s", {net::text_argument{"Alex"}})};
        const bytes expected{root_compound({
            string_field("fallback", "Hello, %s"),
            string_field("translate", "refrain.greet"),
            list_field("with", 8, {string_payload("Alex")}),
        })};
        check_equal(encode_ok(value) == expected);
        const auto decoded{decode_ok(expected)};
        check_equal(decoded == value);
        expect(decoded.translatable.has_value());
        if (decoded.translatable) {
            expect(decoded.translatable->key == "refrain.greet");
            expect(decoded.translatable->fallback.has_value());
            expect(decoded.translatable->fallback == "Hello, %s");
            expect(decoded.translatable->with.size() == 1U);
        }
        // Compound field order is not significant on decode.
        const bytes reordered{root_compound({
            list_field("with", 8, {string_payload("Alex")}),
            string_field("translate", "refrain.greet"),
            string_field("fallback", "Hello, %s"),
        })};
        check_equal(decode_ok(reordered) == value);
    };

    "translatable fallback presence and mixed with arguments round trip"_test =
        [] {
            const auto no_fallback{net::text_component::translatable_text(
                "refrain.key", std::nullopt,
                {net::text_argument{std::string{"one"}},
                 net::text_argument{std::int8_t{2}},
                 net::text_argument{std::int16_t{3}},
                 net::text_argument{std::int32_t{4}},
                 net::text_argument{std::int64_t{5}}, net::text_argument{1.5F},
                 net::text_argument{2.5}})};
            const auto decoded{round_trip(no_fallback)};
            expect(!decoded.translatable->fallback.has_value());

            const auto empty_fallback{net::text_component::translatable_text(
                "refrain.key", std::string{})};
            const auto decoded_empty{round_trip(empty_fallback)};
            expect(decoded_empty.translatable->fallback.has_value());
            expect(*decoded_empty.translatable->fallback == "");

            net::text_component styled{.text = "Alex"};
            styled.style.color =
                net::text_color{.value = net::named_text_color::red};
            const auto nested{net::text_component::translatable_text(
                "refrain.greet", "Hello, %s",
                {net::text_argument{std::string{"a"}},
                 net::text_argument{styled}})};
            round_trip(nested);

            // Boolean arguments encode as NBT bytes; decoding yields the byte
            // alternative, matching the NBT value model.
            const auto boolean_arg{net::text_component::translatable_text(
                "refrain.flag", "flag=%s", {net::text_argument{true}})};
            const bytes boolean_bytes{encode_ok(boolean_arg)};
            const auto boolean_decoded{decode_ok(boolean_bytes)};
            expect(boolean_decoded.translatable.has_value());
            if (boolean_decoded.translatable) {
                expect(boolean_decoded.translatable->with.size() == 1U);
                expect(std::holds_alternative<std::int8_t>(
                    boolean_decoded.translatable->with[0].value));
                expect(std::get<std::int8_t>(
                           boolean_decoded.translatable->with[0].value) == 1);
            }

            // A nested plain literal collapses to the string tag and decodes
            // back as a primitive string, matching vanilla NBT semantics.
            const auto literal_arg{net::text_component::translatable_text(
                "refrain.plain", "%s",
                {net::text_argument{net::text_component{.text = "plain"}}})};
            const auto literal_decoded{decode_ok(encode_ok(literal_arg))};
            expect(literal_decoded.translatable.has_value());
            if (literal_decoded.translatable) {
                expect(literal_decoded.translatable->with.size() == 1U);
                expect(std::holds_alternative<std::string>(
                    literal_decoded.translatable->with[0].value));
                expect(std::get<std::string>(
                           literal_decoded.translatable->with[0].value) ==
                       "plain");
            }
        };

    "mixed with list uses the compound wrapper convention"_test = [] {
        net::text_component styled{.text = "x"};
        styled.style.bold = true;
        const auto value{net::text_component::translatable_text(
            "refrain.mixed", "%s %s",
            {net::text_argument{std::string{"plain"}},
             net::text_argument{styled}})};
        // Field order is sorted: fallback, translate, with.
        const bytes canonical{root_compound({
            string_field("fallback", "%s %s"),
            string_field("translate", "refrain.mixed"),
            list_field("with", 10,
                       {wrap_element(8, string_payload("plain")),
                        compound_payload({byte_field("bold", 1),
                                          string_field("text", "x")})}),
        })};
        check_equal(encode_ok(value) == canonical);
        const auto decoded{decode_ok(canonical)};
        check_equal(decoded == value);
    };

    "keybind score selector and component list siblings round trip"_test = [] {
        net::text_component keybind{};
        keybind.keybind = std::string{"key.jump"};
        round_trip(keybind);

        net::text_component score{};
        score.score = net::score_content{.name = "@s", .objective = "kills"};
        round_trip(score);

        net::text_component separator{.text = " or "};
        separator.style.color =
            net::text_color{.value = std::uint32_t{0x00FF00U}};
        net::text_component selector{};
        selector.selector =
            net::selector_content{.selector = "@a", .separator = separator};
        const auto decoded_selector{round_trip(selector)};
        expect(decoded_selector.selector.has_value());
        if (decoded_selector.selector) {
            expect(decoded_selector.selector->separator.has_value());
            expect(decoded_selector.selector->separator->has_value());
            expect((*decoded_selector.selector->separator)->text == " or ");
        }

        net::text_component no_separator{};
        no_separator.selector = net::selector_content{.selector = "@e"};
        round_trip(no_separator);

        // Handcrafted score compound: {score:{name,objective}}.
        const bytes raw_score{root_compound({
            nested_compound_field("score", {string_field("name", "Alice"),
                                            string_field("objective", "s")}),
        })};
        const auto decoded_score{decode_ok(raw_score)};
        expect(decoded_score.score.has_value());
        expect(decoded_score.score->name == "Alice");
        expect(decoded_score.score->objective == "s");

        const bytes raw_keybind{
            root_compound({string_field("keybind", "key.jump")})};
        const auto decoded_keybind{decode_ok(raw_keybind)};
        expect(decoded_keybind.keybind.has_value());
        if (decoded_keybind.keybind) {
            expect(*decoded_keybind.keybind == "key.jump");
        }
        const bytes raw_selector{root_compound({
            string_field("selector", "@a"),
            string_field("separator", ", "),
        })};
        const auto decoded_raw_selector{decode_ok(raw_selector)};
        expect(decoded_raw_selector.selector.has_value());
        if (decoded_raw_selector.selector) {
            expect(decoded_raw_selector.selector->selector == "@a");
            expect(decoded_raw_selector.selector->separator.has_value());
            if (decoded_raw_selector.selector->separator) {
                expect((*decoded_raw_selector.selector->separator)->text ==
                       ", ");
            }
        }
    };

    "nbt component supports entity block and storage sources"_test = [] {
        net::text_component entity{};
        net::text_component separator{.text = ", "};
        entity.nbt = net::nbt_content{.path = "Health",
                                      .interpret = true,
                                      .entity = std::string{"@s"},
                                      .separator = separator};
        round_trip(entity);

        net::text_component block{};
        block.nbt = net::nbt_content{
            .path = "Items[0]", .plain = true, .block = std::string{"0 64 0"}};
        round_trip(block);

        net::text_component storage{};
        storage.nbt = net::nbt_content{
            .path = "value",
            .storage = *net::text_identifier::parse("minecraft:s")};
        round_trip(storage);

        net::text_component both_flags{};
        both_flags.nbt = net::nbt_content{.path = "x",
                                          .interpret = true,
                                          .plain = true,
                                          .entity = std::string{"@s"}};
        expect(encode_code(both_flags) ==
               refrain::error_code::invalid_argument);

        const bytes bad_raw{root_compound({
            string_field("nbt", "x"),
            byte_field("interpret", 1),
            byte_field("plain", 1),
            string_field("entity", "@s"),
        })};
        expect(decode_code(bad_raw) == refrain::error_code::parse_error);

        net::text_component missing_source{};
        missing_source.nbt = net::nbt_content{.path = "x"};
        expect(encode_code(missing_source) ==
               refrain::error_code::invalid_argument);

        net::text_component two_sources{};
        two_sources.nbt = net::nbt_content{.path = "x",
                                           .entity = std::string{"@s"},
                                           .block = std::string{"0 0 0"}};
        expect(encode_code(two_sources) ==
               refrain::error_code::invalid_argument);

        const bytes missing_source_raw{
            root_compound({string_field("nbt", "x")})};
        expect(decode_code(missing_source_raw) ==
               refrain::error_code::parse_error);
        const bytes two_sources_raw{root_compound({
            string_field("nbt", "x"),
            string_field("entity", "@s"),
            string_field("block", "0 0 0"),
        })};
        expect(decode_code(two_sources_raw) ==
               refrain::error_code::parse_error);

        const bytes typed_source{root_compound({
            string_field("type", "nbt"),
            string_field("nbt", "value"),
            string_field("source", "storage"),
            string_field("storage", "minecraft:s"),
        })};
        const auto typed_source_decoded{decode_ok(typed_source)};
        expect(typed_source_decoded.nbt.has_value());
        if (typed_source_decoded.nbt) {
            expect(typed_source_decoded.nbt->path == "value");
            expect(typed_source_decoded.nbt->storage.has_value());
        }
        const bytes mismatched_source{root_compound({
            string_field("nbt", "value"),
            string_field("source", "entity"),
            string_field("storage", "minecraft:s"),
        })};
        expect(decode_code(mismatched_source) ==
               refrain::error_code::parse_error);
        const bytes unknown_source{root_compound({
            string_field("nbt", "value"),
            string_field("source", "bogus"),
            string_field("storage", "minecraft:s"),
        })};
        expect(decode_code(unknown_source) == refrain::error_code::parse_error);
    };

    "style fields round trip every flag colour and decoration"_test = [] {
        net::text_component value{.text = "Styled"};
        value.style = net::text_style{
            .color = net::text_color{.value = net::named_text_color::gold},
            .shadow_color = std::int32_t{-12345},
            .bold = true,
            .italic = false,
            .underlined = true,
            .strikethrough = false,
            .obfuscated = true,
            .click_event =
                net::text_click_event{
                    .action = net::text_click_action::open_url,
                    .url = std::string{"https://example.com/path"}},
            .hover_event =
                net::text_hover_event{
                    .action = net::text_hover_action::show_text,
                    .text = net::text_component{.text = "Tip"}},
            .insertion = std::string{"ins"},
            .font = *net::text_identifier::parse("minecraft:uniform"),
        };
        const auto decoded{round_trip(value)};
        check_equal(decoded.style.bold == std::optional<bool>{true});
        check_equal(decoded.style.italic == std::optional<bool>{false});
        check_equal(decoded.style.strikethrough == std::optional<bool>{false});
        check_equal(decoded.style.shadow_color ==
                    std::optional<std::int32_t>{-12345});

        const bytes raw_style{root_compound({
            string_field("text", "Raw"),
            string_field("color", "gold"),
            int_field("shadow_color", -1),
            byte_field("bold", 0),
            byte_field("italic", 1),
            byte_field("underlined", 0),
            byte_field("strikethrough", 1),
            byte_field("obfuscated", 0),
            nested_compound_field("click_event",
                                  {string_field("action", "copy_to_clipboard"),
                                   string_field("value", "v")}),
            nested_compound_field("hover_event",
                                  {string_field("action", "show_text"),
                                   string_field("value", "tip")}),
            string_field("insertion", "ins"),
            string_field("font", "minecraft:uniform"),
        })};
        const auto raw_decoded{decode_ok(raw_style)};
        check_equal(raw_decoded.style.color ==
                    std::optional<net::text_color>{
                        net::text_color{.value = net::named_text_color::gold}});
        check_equal(raw_decoded.style.shadow_color ==
                    std::optional<std::int32_t>{-1});
        check_equal(raw_decoded.style.bold == std::optional<bool>{false});
        check_equal(raw_decoded.style.italic == std::optional<bool>{true});
        check_equal(raw_decoded.style.underlined == std::optional<bool>{false});
        check_equal(raw_decoded.style.strikethrough ==
                    std::optional<bool>{true});
        check_equal(raw_decoded.style.obfuscated == std::optional<bool>{false});
        expect(raw_decoded.style.click_event.has_value());
        if (raw_decoded.style.click_event) {
            check_equal(raw_decoded.style.click_event->action ==
                        net::text_click_action::copy_to_clipboard);
            expect(raw_decoded.style.click_event->value == "v");
        }
        expect(raw_decoded.style.hover_event.has_value());
        if (raw_decoded.style.hover_event) {
            expect(raw_decoded.style.hover_event->text.has_value());
            if (raw_decoded.style.hover_event->text) {
                expect(raw_decoded.style.hover_event->text->text == "tip");
            }
        }
        expect(raw_decoded.style.insertion.has_value());
        if (raw_decoded.style.insertion) {
            expect(*raw_decoded.style.insertion == "ins");
        }
        expect(raw_decoded.style.font.has_value());
        check_equal(encode_ok(decode_ok(encode_ok(raw_decoded))) ==
                    encode_ok(raw_decoded));

        net::text_component rgb{.text = "RGB"};
        rgb.style.color = net::text_color{.value = std::uint32_t{0x12AB34U}};
        const bytes rgb_bytes{encode_ok(rgb)};
        expect(contains_text(rgb_bytes, "#12AB34"));
        const auto rgb_decoded{decode_ok(rgb_bytes)};
        expect(rgb_decoded.style.color.has_value());
        if (rgb_decoded.style.color) {
            expect(std::holds_alternative<std::uint32_t>(
                rgb_decoded.style.color->value));
            expect(std::get<std::uint32_t>(rgb_decoded.style.color->value) ==
                   0x12AB34U);
        }
        // Lowercase hex and a float-vector shadow colour are accepted on
        // decode and canonicalised on re-encode.
        const bytes alternate{root_compound({
            string_field("text", "RGB"),
            string_field("color", "#12ab34"),
            field(9, "shadow_color",
                  list_payload(5, {float_payload(1.0F), float_payload(0.0F),
                                   float_payload(1.0F), float_payload(0.5F)})),
        })};
        const auto alternate_decoded{decode_ok(alternate)};
        expect(alternate_decoded.style.color.has_value());
        if (alternate_decoded.style.color) {
            expect(std::holds_alternative<std::uint32_t>(
                alternate_decoded.style.color->value));
        }
        expect(alternate_decoded.style.shadow_color.has_value());
        if (alternate_decoded.style.shadow_color) {
            expect(*alternate_decoded.style.shadow_color ==
                   static_cast<std::int32_t>(0x7FFF00FFU));
        }
        // Wrapped float elements inside the shadow colour list are unwrapped
        // like vanilla ListTag elements.
        const bytes wrapped_shadow{root_compound({
            string_field("text", "RGB"),
            list_field("shadow_color", 10,
                       {wrap_element(5, float_payload(1.0F)),
                        wrap_element(5, float_payload(0.0F)),
                        wrap_element(5, float_payload(1.0F)),
                        wrap_element(5, float_payload(0.5F))}),
        })};
        const auto wrapped_shadow_decoded{decode_ok(wrapped_shadow)};
        expect(wrapped_shadow_decoded.style.shadow_color.has_value());
        if (wrapped_shadow_decoded.style.shadow_color) {
            expect(*wrapped_shadow_decoded.style.shadow_color ==
                   static_cast<std::int32_t>(0x7FFF00FFU));
        }

        net::text_component bad_rgb{.text = "bad"};
        bad_rgb.style.color =
            net::text_color{.value = std::uint32_t{0x1000000U}};
        expect(encode_code(bad_rgb) == refrain::error_code::invalid_argument);

        const bytes unknown_color{root_compound(
            {string_field("text", "x"), string_field("color", "mauve")})};
        expect(decode_code(unknown_color) == refrain::error_code::parse_error);
        const bytes bad_shadow{root_compound(
            {string_field("text", "x"), string_field("shadow_color", "x")})};
        expect(decode_code(bad_shadow) == refrain::error_code::parse_error);

        // Absent style fields stay absent.
        net::text_component plain{.text = "Plain"};
        plain.style.bold = std::nullopt;
        const auto plain_decoded{decode_ok(encode_ok(plain))};
        expect(!plain_decoded.style.shadow_color.has_value());
        expect(!plain_decoded.style.bold.has_value());
        expect(!plain_decoded.style.click_event.has_value());
    };

    "click event actions round trip and validate their fields"_test = [] {
        const auto click_component = [](net::text_click_event event) {
            return net::text_component{
                .text = "Click",
                .style = net::text_style{.click_event = std::move(event)},
            };
        };
        round_trip(click_component(
            net::text_click_event{.action = net::text_click_action::open_url,
                                  .url = std::string{"https://example.com"}}));
        round_trip(click_component(
            net::text_click_event{.action = net::text_click_action::run_command,
                                  .command = std::string{"/help"}}));
        round_trip(click_component(net::text_click_event{
            .action = net::text_click_action::suggest_command,
            .command = std::string{"/say hi"}}));
        round_trip(click_component(net::text_click_event{
            .action = net::text_click_action::show_dialog,
            .dialog = *net::text_identifier::parse("minecraft:confirm")}));
        round_trip(click_component(net::text_click_event{
            .action = net::text_click_action::change_page, .page = 7U}));
        round_trip(click_component(net::text_click_event{
            .action = net::text_click_action::copy_to_clipboard,
            .value = std::string{"copied"}}));
        round_trip(click_component(net::text_click_event{
            .action = net::text_click_action::custom,
            .id = *net::text_identifier::parse("mod:action")}));

        expect(encode_code(click_component(net::text_click_event{
                   .action = net::text_click_action::open_url,
                   .url = std::string{"ftp://example.com"}})) ==
               refrain::error_code::invalid_argument);
        expect(encode_code(click_component(net::text_click_event{
                   .action = net::text_click_action::run_command,
                   .command = std::string{"say \xC2\xA7"}})) ==
               refrain::error_code::invalid_argument);
        expect(encode_code(click_component(net::text_click_event{
                   .action = net::text_click_action::change_page,
                   .page = 0U})) == refrain::error_code::invalid_argument);
        expect(encode_code(click_component(net::text_click_event{
                   .action = net::text_click_action::open_file})) ==
               refrain::error_code::unsupported);

        const bytes open_file{root_compound({
            string_field("text", "Click"),
            nested_compound_field("click_event",
                                  {string_field("action", "open_file"),
                                   string_field("path", "/tmp/x")}),
        })};
        expect(decode_code(open_file) == refrain::error_code::unsupported);

        const bytes inline_dialog{root_compound({
            string_field("text", "Click"),
            nested_compound_field("click_event",
                                  {string_field("action", "show_dialog"),
                                   nested_compound_field("dialog", {})}),
        })};
        expect(decode_code(inline_dialog) == refrain::error_code::unsupported);

        const bytes custom_payload{root_compound({
            string_field("text", "Click"),
            nested_compound_field("click_event",
                                  {string_field("action", "custom"),
                                   string_field("id", "mod:action"),
                                   int_field("payload", 1)}),
        })};
        expect(decode_code(custom_payload) == refrain::error_code::unsupported);

        const bytes missing_url{root_compound({
            string_field("text", "Click"),
            nested_compound_field("click_event",
                                  {string_field("action", "open_url")}),
        })};
        expect(decode_code(missing_url) == refrain::error_code::parse_error);

        const bytes unknown_action{root_compound({
            string_field("text", "Click"),
            nested_compound_field("click_event",
                                  {string_field("action", "explode")}),
        })};
        expect(decode_code(unknown_action) == refrain::error_code::parse_error);

        const bytes unknown_field{root_compound({
            string_field("text", "Click"),
            nested_compound_field("click_event",
                                  {string_field("action", "open_url"),
                                   string_field("url", "https://example.com"),
                                   string_field("extra", "no")}),
        })};
        expect(decode_code(unknown_field) == refrain::error_code::parse_error);

        const bytes bad_page{root_compound({
            string_field("text", "Click"),
            nested_compound_field(
                "click_event",
                {string_field("action", "change_page"), int_field("page", 0)}),
        })};
        expect(decode_code(bad_page) == refrain::error_code::parse_error);

        const bytes bad_url{root_compound({
            string_field("text", "Click"),
            nested_compound_field("click_event",
                                  {string_field("action", "open_url"),
                                   string_field("url", "mailto:a@b")}),
        })};
        expect(decode_code(bad_url) == refrain::error_code::parse_error);
    };

    "hover event actions round trip and validate item and entity fields"_test =
        [] {
            const auto hover_component = [](net::text_hover_event event) {
                return net::text_component{
                    .text = "Hover",
                    .style = net::text_style{.hover_event = std::move(event)},
                };
            };
            const auto show_text_value{hover_component(net::text_hover_event{
                .action = net::text_hover_action::show_text,
                .text = net::text_component::translatable_text(
                    "refrain.tip", "Tip %s", {net::text_argument{"x"}}),
            })};
            round_trip(show_text_value);
            const auto show_item_default{hover_component(net::text_hover_event{
                .action = net::text_hover_action::show_item,
                .id = *net::text_identifier::parse("minecraft:stone"),
            })};
            round_trip(show_item_default);
            const auto show_item_count{hover_component(net::text_hover_event{
                .action = net::text_hover_action::show_item,
                .id = *net::text_identifier::parse("minecraft:diamond"),
                .count = 42U,
            })};
            round_trip(show_item_count);
            const auto entity{
                net::uuid::parse("12345678-9abc-def0-1234-56789abcdef0")};
            expect(entity.has_value());
            if (entity) {
                const auto value{hover_component(net::text_hover_event{
                    .action = net::text_hover_action::show_entity,
                    .id = *net::text_identifier::parse("minecraft:player"),
                    .entity_uuid = *entity,
                    .name = net::text_component{.text = "Alex"},
                })};
                const auto decoded{round_trip(value)};
                expect(decoded.style.hover_event.has_value());
                if (decoded.style.hover_event) {
                    check_equal(decoded.style.hover_event->entity_uuid ==
                                *entity);
                    expect(decoded.style.hover_event->name.has_value());
                }
            }

            expect(encode_code(hover_component(net::text_hover_event{
                       .action = net::text_hover_action::show_item,
                       .id = *net::text_identifier::parse("minecraft:stone"),
                       .count = 0U})) == refrain::error_code::invalid_argument);
            expect(encode_code(hover_component(net::text_hover_event{
                       .action = net::text_hover_action::show_item,
                       .id = *net::text_identifier::parse("minecraft:stone"),
                       .count = 100U})) ==
                   refrain::error_code::invalid_argument);
            expect(encode_code(hover_component(net::text_hover_event{
                       .action = net::text_hover_action::show_text})) ==
                   refrain::error_code::invalid_argument);

            const bytes default_count{
                encode_ok(hover_component(net::text_hover_event{
                    .action = net::text_hover_action::show_item,
                    .id = *net::text_identifier::parse("minecraft:stone"),
                }))};
            expect(!contains_text(default_count, "count"));
            const bytes explicit_count{
                encode_ok(hover_component(net::text_hover_event{
                    .action = net::text_hover_action::show_item,
                    .id = *net::text_identifier::parse("minecraft:stone"),
                    .count = 2U,
                }))};
            expect(contains_text(explicit_count, "count"));

            const bytes bad_count{root_compound({
                string_field("text", "Hover"),
                nested_compound_field("hover_event",
                                      {string_field("action", "show_item"),
                                       string_field("id", "minecraft:stone"),
                                       int_field("count", 0)}),
            })};
            expect(decode_code(bad_count) == refrain::error_code::parse_error);

            const bytes item_components{root_compound({
                string_field("text", "Hover"),
                nested_compound_field(
                    "hover_event",
                    {string_field("action", "show_item"),
                     string_field("id", "minecraft:stone"),
                     nested_compound_field("components",
                                           {int_field("damage", 1)})}),
            })};
            expect(decode_code(item_components) ==
                   refrain::error_code::unsupported);

            const bytes empty_components{root_compound({
                string_field("text", "Hover"),
                nested_compound_field(
                    "hover_event", {string_field("action", "show_item"),
                                    string_field("id", "minecraft:stone"),
                                    nested_compound_field("components", {})}),
            })};
            const auto empty_decoded{decode_ok(empty_components)};
            expect(empty_decoded.style.hover_event.has_value());
            if (empty_decoded.style.hover_event) {
                check_equal(empty_decoded.style.hover_event->action ==
                            net::text_hover_action::show_item);
                expect(empty_decoded.style.hover_event->count == 1U);
            }

            const bytes string_uuid{root_compound({
                string_field("text", "Hover"),
                nested_compound_field(
                    "hover_event",
                    {string_field("action", "show_entity"),
                     string_field("id", "minecraft:player"),
                     string_field("uuid",
                                  "12345678-9abc-def0-1234-56789abcdef0")}),
            })};
            const auto string_uuid_decoded{decode_ok(string_uuid)};
            expect(string_uuid_decoded.style.hover_event.has_value());
            if (string_uuid_decoded.style.hover_event) {
                const auto expected{
                    net::uuid::parse("12345678-9abc-def0-1234-56789abcdef0")};
                expect(expected.has_value());
                if (expected) {
                    check_equal(
                        string_uuid_decoded.style.hover_event->entity_uuid ==
                        *expected);
                }
            }

            const bytes missing_uuid{root_compound({
                string_field("text", "Hover"),
                nested_compound_field("hover_event",
                                      {string_field("action", "show_entity"),
                                       string_field("id", "minecraft:player")}),
            })};
            expect(decode_code(missing_uuid) ==
                   refrain::error_code::parse_error);
            const bytes bad_uuid{root_compound({
                string_field("text", "Hover"),
                nested_compound_field("hover_event",
                                      {string_field("action", "show_entity"),
                                       string_field("id", "minecraft:player"),
                                       string_field("uuid", "not-a-uuid")}),
            })};
            expect(decode_code(bad_uuid) == refrain::error_code::parse_error);
            const bytes unknown_action{root_compound({
                string_field("text", "Hover"),
                nested_compound_field("hover_event",
                                      {string_field("action", "show_box")}),
            })};
            expect(decode_code(unknown_action) ==
                   refrain::error_code::parse_error);
        };

    "extra siblings and legacy component lists round trip"_test = [] {
        net::text_component root{.text = "Root"};
        root.style.color =
            net::text_color{.value = net::named_text_color::aqua};
        net::text_component plain{.text = " plain"};
        net::text_component styled{.text = " styled"};
        styled.style.italic = true;
        root.extra = {plain, styled};
        const auto decoded{round_trip(root)};
        expect(decoded.extra.size() == 2U);
        if (decoded.extra.size() == 2U) {
            expect(decoded.extra[0].text == " plain");
            check_equal(decoded.extra[1].style.italic ==
                        std::optional<bool>{true});
        }

        const bytes legacy{
            root_list(8, {string_payload("first"), string_payload("second")})};
        const auto legacy_decoded{decode_ok(legacy)};
        expect(legacy_decoded.text == "first");
        expect(legacy_decoded.extra.size() == 1U);
        if (legacy_decoded.extra.size() == 1U) {
            expect(legacy_decoded.extra[0].text == "second");
        }
        const auto reencoded{encode_ok(legacy_decoded)};
        check_equal(decode_ok(reencoded) == legacy_decoded);
        check_equal(encode_ok(decode_ok(reencoded)) == reencoded);

        const bytes empty_list{root_list(0, {})};
        expect(decode_code(empty_list) == refrain::error_code::parse_error);
        const bytes empty_extra{root_compound(
            {string_field("text", "x"), list_field("extra", 0, {})})};
        expect(decode_code(empty_extra) == refrain::error_code::parse_error);

        // Legacy list with a compound first component keeps its style and
        // appends its wrapped string sibling.
        const bytes compound_first{
            root_list(10, {compound_payload({string_field("text", "a"),
                                             byte_field("bold", 1)}),
                           wrap_element(8, string_payload("b"))})};
        const auto compound_decoded{decode_ok(compound_first)};
        expect(compound_decoded.text == "a");
        check_equal(compound_decoded.style.bold == std::optional<bool>{true});
        expect(compound_decoded.extra.size() == 1U);
        if (compound_decoded.extra.size() == 1U) {
            expect(compound_decoded.extra[0].text == "b");
        }
    };

    "typed component forms and nbt numeric booleans decode canonically"_test =
        [] {
            const bytes typed_translatable{root_compound({
                string_field("type", "translatable"),
                string_field("translate", "refrain.typed"),
                string_field("fallback", "Typed"),
            })};
            const auto decoded{decode_ok(typed_translatable)};
            expect(decoded.translatable.has_value());
            if (decoded.translatable) {
                expect(decoded.translatable->key == "refrain.typed");
            }
            // Canonical output sorts fields and omits the type discriminator.
            const auto sorted_expected{root_compound({
                string_field("fallback", "Typed"),
                string_field("translate", "refrain.typed"),
            })};
            check_equal(encode_ok(decoded) == sorted_expected);

            const bytes numeric_flags{root_compound({
                string_field("text", "Flags"),
                int_field("bold", 2),
                double_field("italic", 0.0),
                byte_field("underlined", 1),
            })};
            const auto flagged{decode_ok(numeric_flags)};
            check_equal(flagged.style.bold == std::optional<bool>{true});
            check_equal(flagged.style.italic == std::optional<bool>{false});
            check_equal(flagged.style.underlined == std::optional<bool>{true});

            const bytes typed_text{root_compound({
                string_field("type", "text"),
                string_field("text", "ok"),
            })};
            expect(decode_ok(typed_text).text == "ok");
        };

    "text component rejects malformed wrong-type and conflicting input"_test =
        [] {
            expect(decode_code(bytes{std::byte{10}}) ==
                   refrain::error_code::parse_error);
            expect(decode_code(bytes{std::byte{8}, std::byte{0}, std::byte{5},
                                     std::byte{'a'}}) ==
                   refrain::error_code::parse_error);
            expect(decode_code(bytes{std::byte{0}}) ==
                   refrain::error_code::parse_error);

            const std::array corpus{
                root_compound({int_field("text", 1)}),
                root_compound({string_field("text", "x"),
                               string_field("translate", "y")}),
                root_compound({int_field("translate", 1)}),
                root_compound(
                    {string_field("translate", "x"), int_field("with", 1)}),
                root_compound({string_field("fallback", "orphan")}),
                root_compound(
                    {string_field("text", "x"), string_field("with", "no")}),
                root_compound(
                    {string_field("text", "x"), string_field("bogus", "no")}),
                root_compound(
                    {string_field("text", "x"), string_field("bold", "yes")}),
                root_compound(
                    {string_field("text", "x"), string_field("extra", "no")}),
                root_compound(
                    {string_field("text", "x"), int_field("separator", 1)}),
                root_compound(
                    {string_field("text", "x"), int_field("interpret", 1)}),
                root_compound({string_field("keybind", "k"),
                               string_field("text", "conflict")}),
                root_compound({string_field("type", "text"),
                               string_field("translate", "conflict")}),
                root_compound({string_field("type", "text")}),
                root_compound(
                    {string_field("type", "bogus"), string_field("text", "x")}),
                root_compound({nested_compound_field(
                    "score", {string_field("name", "a")})}),
                root_compound({string_field("text", "x"),
                               string_field("color", "notacolor")}),
                root_compound({string_field("text", "x"),
                               string_field("click_event", "no")}),
                root_compound({string_field("text", "x"),
                               string_field("hover_event", "no")}),
                root_compound({string_field("text", "x"),
                               string_field("font", "Bad Namespace:path")}),
            };
            for (const auto &raw : corpus) {
                expect(decode_code(raw) == refrain::error_code::parse_error);
            }

            const bytes typed_object{
                root_compound({string_field("type", "object")})};
            expect(decode_code(typed_object) ==
                   refrain::error_code::unsupported);
            const bytes typed_object_fields{root_compound({
                string_field("type", "object"),
                string_field("object", "atlas"),
                string_field("sprite", "minecraft:stone"),
            })};
            expect(decode_code(typed_object_fields) ==
                   refrain::error_code::unsupported);
            const bytes untyped_object{
                root_compound({string_field("sprite", "minecraft:stone")})};
            expect(decode_code(untyped_object) ==
                   refrain::error_code::unsupported);
            const bytes compact_object{root_compound({
                string_field("sprite", "minecraft:stone"),
                string_field("atlas", "minecraft:blocks"),
            })};
            expect(decode_code(compact_object) ==
                   refrain::error_code::unsupported);

            const bytes bad_utf8{root_compound(
                {field(8, "text",
                       bytes{std::byte{0}, std::byte{2}, std::byte{0xC0},
                             std::byte{0x80}})})};
            expect(decode_code(bad_utf8) == refrain::error_code::parse_error);
            const bytes supplementary{root_compound({field(
                8, "text",
                bytes{std::byte{0}, std::byte{4}, std::byte{0xF0},
                      std::byte{0x9F}, std::byte{0x98}, std::byte{0x80}})})};
            expect(decode_code(supplementary) ==
                   refrain::error_code::parse_error);
            const bytes nul_text{root_compound(
                {field(8, "text",
                       bytes{std::byte{0}, std::byte{3}, std::byte{'a'},
                             std::byte{0}, std::byte{'b'}})})};
            expect(decode_code(nul_text) == refrain::error_code::parse_error);

            const auto invalid_encode = [](net::text_component value) {
                return encode_code(value);
            };
            net::text_component bad_text{.text = std::string{"\xC0\x80", 2}};
            expect(invalid_encode(bad_text) ==
                   refrain::error_code::invalid_argument);
            auto bad_translate{net::text_component::translatable_text(
                std::string{"a\0b", 3}, std::nullopt, {})};
            expect(encode_code(bad_translate) ==
                   refrain::error_code::invalid_argument);
            auto supplementary_text{net::text_component::translatable_text(
                "key", std::string{"\xF0\x9F\x98\x80"}, {})};
            expect(encode_code(supplementary_text) ==
                   refrain::error_code::invalid_argument);
            net::text_component revision{.text = "x"};
            revision.style.insertion = std::string{"a\0b", 3};
            expect(encode_code(revision) ==
                   refrain::error_code::invalid_argument);
            net::text_component conflicting{.text = "x"};
            conflicting.keybind = std::string{"k"};
            expect(encode_code(conflicting) ==
                   refrain::error_code::invalid_argument);
        };

    "text component enforces size count byte and recursion limits"_test = [] {
        net::text_component huge{.text = std::string(65536U, 'a')};
        expect(encode_code(huge) == refrain::error_code::invalid_argument);

        net::text_component oversized_with{
            .translatable = net::translatable_content{
                .key = "k",
                .with = std::vector<net::text_argument>(
                    net::max_text_component_list_size + 1U,
                    net::text_argument{std::string{"x"}}),
            }};
        expect(encode_code(oversized_with) ==
               refrain::error_code::invalid_argument);

        net::text_component oversized_extra{};
        oversized_extra.extra.assign(net::max_text_component_list_size + 1U,
                                     net::text_component{.text = "x"});
        expect(encode_code(oversized_extra) ==
               refrain::error_code::invalid_argument);

        // Over-limit list counts are rejected before reading elements.
        bytes long_list;
        append_u8(long_list, 9);
        append_u8(long_list, 8);
        append_i32(long_list, static_cast<std::int32_t>(
                                  net::max_text_component_list_size + 1U));
        expect(decode_code(long_list) == refrain::error_code::parse_error);

        net::text_component deepest{};
        net::text_component *cursor{&deepest};
        // Root component is depth 1, so the chain holds exactly
        // max_text_component_depth components.
        for (std::uint32_t level{1}; level < net::max_text_component_depth;
             ++level) {
            cursor->text = "x";
            cursor->extra.push_back(net::text_component{});
            cursor = &cursor->extra.front();
        }
        cursor->text = "leaf";
        const auto deep_decoded{round_trip(deepest)};
        check_equal(deep_decoded == deepest);
        cursor->text = "";
        // Append one more level to exceed the depth limit.
        net::text_component *tail{&deepest};
        while (!tail->extra.empty()) {
            tail = &tail->extra.front();
        }
        tail->extra.push_back(net::text_component{.text = "too deep"});
        expect(encode_code(deepest) == refrain::error_code::invalid_argument);
        expect(decode_code(
                   nested_components(net::max_text_component_depth + 1U)) ==
               refrain::error_code::parse_error);
        expect(
            decode_ok(nested_components(net::max_text_component_depth)).text ==
            "x");

        // Total node limit: root + 1024 siblings each with 3 children.
        net::text_component wide{};
        wide.extra.resize(net::max_text_component_list_size,
                          net::text_component{});
        for (auto &sibling : wide.extra) {
            sibling.extra.resize(3U, net::text_component{.text = "y"});
        }
        expect(encode_code(wide) == refrain::error_code::invalid_argument);

        net::text_component oversized_bytes{};
        for (std::size_t index{0}; index < 20U; ++index) {
            oversized_bytes.extra.push_back(
                net::text_component{.text = std::string(60000U, 'b')});
        }
        bytes target;
        expect(static_cast<bool>(
            encode_result(net::text_component{.text = "prefix"}, target)));
        const auto before{target};
        auto status{encode_result(oversized_bytes, target)};
        expect(!status);
        if (!status) {
            expect(status.error().code ==
                   refrain::error_code::invalid_argument);
        }
        check_equal(target == before);
    };

    "text component encoding omits defaults and is deterministic"_test = [] {
        net::text_component value{};
        value.nbt = net::nbt_content{.path = "p", .entity = std::string{"@s"}};
        const bytes first{encode_ok(value)};
        const bytes second{encode_ok(value)};
        check_equal(first == second);
        expect(!contains_text(first, "interpret"));
        expect(!contains_text(first, "plain"));
        expect(!contains_text(first, "extra"));
        expect(!contains_text(first, "with"));

        const auto decoded{decode_ok(first)};
        check_equal(encode_ok(decoded) == first);
        check_equal(encode_ok(decode_ok(encode_ok(decoded))) == first);
    };

    "nested with and extra component trees round trip"_test = [] {
        net::text_component argument{.text = "arg"};
        argument.extra = {net::text_component{.text = "tail"}};
        const auto nested_with{net::text_component::translatable_text(
            "refrain.nested", "%s", {net::text_argument{argument}})};
        check_equal(round_trip(nested_with) == nested_with);

        net::text_component outer{};
        outer.translatable = net::translatable_content{
            .key = "refrain.outer",
            .fallback = "%s",
            .with = {net::text_argument{net::text_component::translatable_text(
                "refrain.inner", "inner")}},
        };
        outer.extra = {
            net::text_component::translatable_text("refrain.sibling", "sib")};
        outer.style.color =
            net::text_color{.value = net::named_text_color::yellow};
        check_equal(round_trip(outer) == outer);
    };

    "text component rejects unknown compound fields at the nbt layer"_test =
        [] {
            std::vector<bytes> many;
            many.reserve(80U);
            for (std::size_t index{0}; index < 80U; ++index) {
                many.push_back(string_field("f" + std::to_string(index), "x"));
            }
            const auto raw{root_compound(many)};
            expect(decode_code(raw) == refrain::error_code::parse_error);
        };

    "decode enforces the byte budget and leaves target untouched"_test = [] {
        const std::string big(60000U, 'b');
        std::vector<bytes> elements;
        elements.reserve(20U);
        for (std::size_t index{0}; index < 20U; ++index) {
            elements.push_back(compound_payload({string_field("text", big)}));
        }
        const bytes raw{root_compound(
            {string_field("text", "root"), list_field("extra", 10, elements)})};
        expect(raw.size() > net::max_text_component_bytes);
        net::text_component target{.text = "sentinel"};
        net::reader input{raw};
        const auto status{net::decode_text_component(input, target)};
        expect(!status);
        if (!status) {
            expect(status.error().code == refrain::error_code::parse_error);
        }
        expect(target.text == "sentinel");
        expect(input.position() == 0U);
    };

    "text component round trips at the component and nbt tag bounds"_test = [] {
        net::text_component bounded{.text = "root"};
        bounded.extra.resize(net::max_text_component_list_size,
                             net::text_component{.text = "child"});
        for (std::size_t index{0}; index + 1U < bounded.extra.size(); ++index) {
            bounded.extra[index].extra.resize(
                3U, net::text_component{.text = "leaf"});
        }
        bounded.extra.back().extra.resize(2U,
                                          net::text_component{.text = "leaf"});
        const auto bounded_decoded{round_trip(bounded)};
        expect(bounded_decoded.extra.size() ==
               net::max_text_component_list_size);

        net::text_component many_tags{};
        many_tags.text = "root";
        many_tags.extra.reserve(70U);
        for (std::size_t index{0}; index < 70U; ++index) {
            many_tags.extra.push_back(net::text_component::translatable_text(
                "k", std::nullopt,
                std::vector<net::text_argument>(
                    net::max_text_component_list_size,
                    net::text_argument{std::string{}})));
        }
        const auto tags_decoded{round_trip(many_tags)};
        expect(tags_decoded.extra.size() == 70U);

        net::text_component too_many_tags{};
        too_many_tags.text = "root";
        too_many_tags.extra.reserve(130U);
        for (std::size_t index{0}; index < 130U; ++index) {
            too_many_tags.extra.push_back(
                net::text_component::translatable_text(
                    "k", std::nullopt,
                    std::vector<net::text_argument>(
                        net::max_text_component_list_size,
                        net::text_argument{std::string{}})));
        }
        expect(encode_code(too_many_tags) ==
               refrain::error_code::invalid_argument);

        // Raw NBT with 130 groups of 1024 empty compounds exceeds the
        // shared NBT tag budget: tags = 1 + 1 + 130 + 130 + 130*1024.
        std::vector<bytes> empty_compounds(1024U, bytes{std::byte{0}});
        const auto group{
            compound_payload({list_field("extra", 10, empty_compounds)})};
        std::vector<bytes> groups(130U, group);
        const bytes over_tags{root_compound({list_field("extra", 10, groups)})};
        expect(decode_code(over_tags) == refrain::error_code::parse_error);

        // Raw wire tree with 4097 component nodes exceeds the component
        // node budget (root + 1024 children + 3072 grandchildren).
        std::vector<bytes> grandchildren;
        grandchildren.reserve(3U);
        for (std::size_t index{0}; index < 3U; ++index) {
            grandchildren.push_back(string_payload("g"));
        }
        const auto child{
            compound_payload({string_field("text", "c"),
                              list_field("extra", 8, grandchildren)})};
        std::vector<bytes> children(1024U, child);
        const bytes over_nodes{root_compound(
            {string_field("text", "root"), list_field("extra", 10, children)})};
        expect(decode_code(over_nodes) == refrain::error_code::parse_error);
    };

    "text component rejects malformed nbt lengths arrays and depth"_test = [] {
        const auto bad_list_negative{bytes{std::byte{9}, std::byte{8},
                                           std::byte{0xFF}, std::byte{0xFF},
                                           std::byte{0xFF}, std::byte{0xFF}}};
        const auto bad_byte_array{bytes{std::byte{7}, std::byte{0xFF},
                                        std::byte{0xFF}, std::byte{0xFF},
                                        std::byte{0xFF}}};
        const auto bad_int_array{bytes{std::byte{11}, std::byte{0xFF},
                                       std::byte{0xFF}, std::byte{0xFF},
                                       std::byte{0xFF}}};
        const auto bad_long_array{bytes{std::byte{12}, std::byte{0xFF},
                                        std::byte{0xFF}, std::byte{0xFF},
                                        std::byte{0xFF}}};
        expect(decode_code(bad_list_negative) ==
               refrain::error_code::parse_error);
        expect(decode_code(bad_byte_array) == refrain::error_code::parse_error);
        expect(decode_code(bad_int_array) == refrain::error_code::parse_error);
        expect(decode_code(bad_long_array) == refrain::error_code::parse_error);

        bytes oversized_int_array{std::byte{11}};
        append_i32(oversized_int_array, 1025);
        bytes oversized_byte_array{std::byte{7}};
        append_i32(oversized_byte_array, 1025);
        bytes oversized_long_array{std::byte{12}};
        append_i32(oversized_long_array, 1025);
        expect(decode_code(oversized_int_array) ==
               refrain::error_code::parse_error);
        expect(decode_code(oversized_byte_array) ==
               refrain::error_code::parse_error);
        expect(decode_code(oversized_long_array) ==
               refrain::error_code::parse_error);

        bytes truncated_list{std::byte{9}, std::byte{8}};
        append_i32(truncated_list, 2);
        const auto one_string{string_payload("a")};
        truncated_list.insert(truncated_list.end(), one_string.begin(),
                              one_string.end());
        bytes truncated_byte_array{std::byte{7}};
        append_i32(truncated_byte_array, 4);
        truncated_byte_array.push_back(std::byte{1});
        truncated_byte_array.push_back(std::byte{2});
        bytes truncated_int_array{std::byte{11}};
        append_i32(truncated_int_array, 2);
        append_i32(truncated_int_array, 7);
        bytes truncated_long_array{std::byte{12}};
        append_i32(truncated_long_array, 2);
        append_i64(truncated_long_array, 7);
        expect(decode_code(truncated_list) == refrain::error_code::parse_error);
        expect(decode_code(truncated_byte_array) ==
               refrain::error_code::parse_error);
        expect(decode_code(truncated_int_array) ==
               refrain::error_code::parse_error);
        expect(decode_code(truncated_long_array) ==
               refrain::error_code::parse_error);

        // A component tree deeper than the shared NBT depth bound
        // (2 * max_text_component_depth + 2) is rejected by the parser.
        expect(decode_code(
                   nested_components(net::max_text_component_depth * 2U)) ==
               refrain::error_code::parse_error);

        net::text_component target{.text = "sentinel"};
        const bytes empty{std::byte{10}, std::byte{0}, std::byte{0}};
        net::reader input{empty};
        const auto status{net::decode_text_component(input, target)};
        expect(!status);
        expect(target.text == "sentinel");
        expect(input.position() == 0U);
    };

    "identifier fields follow vanilla identifier rules"_test = [] {
        const std::array<std::pair<std::string_view, std::string_view>, 10>
            valid{{
                {":path", "minecraft:path"},
                {"minecraft:", "minecraft:"},
                {"foo//bar", "minecraft:foo//bar"},
                {"foo/..", "minecraft:foo/.."},
                {"/foo", "minecraft:/foo"},
                {"foo/", "minecraft:foo/"},
                {"", "minecraft:"},
                {":", "minecraft:"},
                {"foo", "minecraft:foo"},
                {"foo:bar", "foo:bar"},
            }};
        for (const auto &[input, canonical] : valid) {
            const auto parsed{net::text_identifier::parse(input)};
            expect(parsed.has_value());
            if (parsed) {
                expect(parsed->to_string() == canonical);
                net::text_component value{.text = "x"};
                value.style.font = *parsed;
                const auto decoded{round_trip(value)};
                expect(decoded.style.font.has_value());
                if (decoded.style.font) {
                    expect(decoded.style.font->to_string() == canonical);
                }
            }
        }
        for (const std::string_view input :
             {"..:x", "a:b:c", "A:p", "foo:Bar", "foo:ba$r", "foo bar"}) {
            expect(!net::text_identifier::parse(input).has_value());
        }
        const bytes raw_font{root_compound({
            string_field("text", "x"),
            string_field("font", ":path"),
        })};
        const auto font_decoded{decode_ok(raw_font)};
        expect(font_decoded.style.font.has_value());
        if (font_decoded.style.font) {
            expect(font_decoded.style.font->to_string() == "minecraft:path");
        }
        net::text_component invalid{.text = "x"};
        invalid.style.font =
            net::text_identifier{.namespace_part = "..", .path_part = "x"};
        expect(encode_code(invalid) == refrain::error_code::invalid_argument);
        invalid.style.font =
            net::text_identifier{.namespace_part = "", .path_part = "x"};
        expect(encode_code(invalid) == refrain::error_code::invalid_argument);
    };

    "numeric nbt tags and lenient uuid strings decode in text fields"_test =
        [] {
            const bytes numeric_page{root_compound({
                string_field("text", "Click"),
                nested_compound_field("click_event",
                                      {string_field("action", "change_page"),
                                       double_field("page", 3.0)}),
            })};
            const auto page_decoded{decode_ok(numeric_page)};
            expect(page_decoded.style.click_event.has_value());
            if (page_decoded.style.click_event) {
                expect(page_decoded.style.click_event->page == 3U);
            }

            const bytes numeric_count{root_compound({
                string_field("text", "Hover"),
                nested_compound_field("hover_event",
                                      {string_field("action", "show_item"),
                                       string_field("id", "minecraft:stone"),
                                       double_field("count", 4.0)}),
            })};
            const auto count_decoded{decode_ok(numeric_count)};
            expect(count_decoded.style.hover_event.has_value());
            if (count_decoded.style.hover_event) {
                expect(count_decoded.style.hover_event->count == 4U);
            }

            const bytes numeric_shadow{root_compound({
                string_field("text", "x"),
                double_field("shadow_color", 7.0),
            })};
            const auto shadow_decoded{decode_ok(numeric_shadow)};
            expect(shadow_decoded.style.shadow_color ==
                   std::optional<std::int32_t>{7});

            const bytes irregular_uuid{root_compound({
                string_field("text", "Hover"),
                nested_compound_field("hover_event",
                                      {string_field("action", "show_entity"),
                                       string_field("id", "minecraft:player"),
                                       string_field("uuid", "1-1-1-1-1")}),
            })};
            const auto uuid_decoded{decode_ok(irregular_uuid)};
            expect(uuid_decoded.style.hover_event.has_value());
            const auto expected{
                net::uuid::parse("00000001-0001-0001-0001-000000000001")};
            expect(expected.has_value());
            if (uuid_decoded.style.hover_event && expected) {
                expect(uuid_decoded.style.hover_event->entity_uuid ==
                       *expected);
            }
            const bytes uppercase_uuid{root_compound({
                string_field("text", "Hover"),
                nested_compound_field(
                    "hover_event",
                    {string_field("action", "show_entity"),
                     string_field("id", "minecraft:player"),
                     string_field("uuid",
                                  "12345678-9ABC-DEF0-1234-56789ABCDEF0")}),
            })};
            const auto upper_decoded{decode_ok(uppercase_uuid)};
            const auto upper_expected{
                net::uuid::parse("12345678-9abc-def0-1234-56789abcdef0")};
            expect(upper_expected.has_value());
            if (upper_decoded.style.hover_event && upper_expected) {
                expect(upper_decoded.style.hover_event->entity_uuid ==
                       *upper_expected);
            }

            const auto decode_uuid = [](std::string_view text,
                                        net::uuid &out) -> refrain::error_code {
                const bytes raw{root_compound({
                    string_field("text", "Hover"),
                    nested_compound_field(
                        "hover_event", {string_field("action", "show_entity"),
                                        string_field("id", "minecraft:player"),
                                        string_field("uuid", text)}),
                })};
                net::text_component component{};
                const auto status{decode_result(raw, component)};
                if (!status) {
                    return status.error().code;
                }
                if (!component.style.hover_event) {
                    return refrain::error_code::parse_error;
                }
                out = component.style.hover_event->entity_uuid;
                return refrain::error_code::success;
            };
            for (const std::string_view text :
                 {"+1-1-1-1-1", "1-1-1-1-+1", "00000000000000001-1-1-1-1",
                  "1-1-1-1-00000000000000001"}) {
                net::uuid decoded{};
                expect(decode_uuid(text, decoded) ==
                       refrain::error_code::success);
                const auto canonical{
                    net::uuid::parse("00000001-0001-0001-0001-000000000001")};
                expect(canonical.has_value());
                if (canonical) {
                    expect(decoded == *canonical);
                }
            }
            for (const std::string_view text :
                 {"1234567890123456-1234-1234-1234-123456789012",
                  "123456789012345-1234-1234-1234-123456789012",
                  "12345678901234567-1-1-1-1", "ffffffffffffffff-1-1-1-1",
                  "-1-1-1-1-1", "++1-1-1-1-1", "1-1-1-1-+"}) {
                net::uuid decoded{};
                expect(decode_uuid(text, decoded) ==
                       refrain::error_code::parse_error);
            }
        };

    "click urls follow Java untrusted URI syntax"_test = [] {
        const auto click_component = [](std::string_view url) {
            return net::text_component{
                .text = "Click",
                .style =
                    net::text_style{
                        .click_event =
                            net::text_click_event{
                                .action = net::text_click_action::open_url,
                                .url = std::string{url},
                            }},
            };
        };
        for (const std::string_view url :
             {"https://example.com", "http://[::1]/x",
              "https://example.com/a%20b", "https://example.com/#frag",
              "https://example.com/?q=[x]", "https://example.com/a?b=c",
              "HTTP://Example.COM/Path", "https://user:pass@example.com:8080/p",
              "http://[::]/x", "http://[::1%eth0]/x", "http://[::1%25eth0]/x",
              "http://[1:2:3:4:5:6:7:8]/x", "http://[0000::1]/x",
              "http://[::ffff:1.2.3.4]/x", "http://[1:2:3:4:5:6:1.2.3.4]/x",
              "http://[::ffff:01.2.3.04]/x", "https://example.com/\xC3\xA9"}) {
            const auto component{click_component(url)};
            expect(encode_code(component) == refrain::error_code::success);
            round_trip(component);
        }
        for (const std::string_view url : {"https://example.com/[a]",
                                           "https://example.com/%ZZ",
                                           "https://example.com/#a#b",
                                           "https://example.com/%2",
                                           "https://[v1.foo]/x",
                                           "https://[::1/",
                                           "https://example.com/a b",
                                           "https://example.com/[",
                                           "http:",
                                           "ftp://example.com",
                                           "https://[::1]:abc/",
                                           "https://example.com/a]",
                                           "http://[1:2:3:4:5:6:7]/x",
                                           "http://[1:2:3:4:5:6:7:8:9]/x",
                                           "http://[::1::2]/x",
                                           "http://[::ffff:1.2.3]/x",
                                           "http://[1::2::3]/x",
                                           "http://[12345::1]/x",
                                           "http://[00000::1]/x",
                                           "http://[:]/x",
                                           "http://[:::]/x",
                                           "http://[1:2:3:4:5:6:7:8::]/x",
                                           "http://[::1:2:3:4:5:6:7:8]/x",
                                           "http://[::12345]/x",
                                           "http://[1.2.3.4]/x",
                                           "http://[::ffff:256.2.3.4]/x",
                                           "http://[::1%]/x",
                                           "http://[::1%25a-b.c]/x"}) {
            expect(encode_code(click_component(url)) ==
                   refrain::error_code::invalid_argument);
            const bytes raw{root_compound({
                string_field("text", "Click"),
                nested_compound_field("click_event",
                                      {string_field("action", "open_url"),
                                       string_field("url", url)}),
            })};
            expect(decode_code(raw) == refrain::error_code::parse_error);
        }

        const auto utf8 = [](std::uint32_t code_point) {
            std::string text;
            if (code_point < 0x800U) {
                text.push_back(static_cast<char>(0xC0U | (code_point >> 6U)));
                text.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
            } else {
                text.push_back(static_cast<char>(0xE0U | (code_point >> 12U)));
                text.push_back(
                    static_cast<char>(0x80U | ((code_point >> 6U) & 0x3FU)));
                text.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
            }
            return text;
        };
        for (const std::uint32_t code_point :
             {0x80U, 0x9FU, 0xA0U, 0x1680U, 0x2000U, 0x200AU, 0x2028U, 0x2029U,
              0x202FU, 0x205FU, 0x3000U}) {
            const auto character{utf8(code_point)};
            for (const auto &url :
                 {std::string{"https://example.com/a"} + character + "b",
                  std::string{"https://example.com/?q"} + character + "r",
                  std::string{"https://example.com/#f"} + character + "g",
                  std::string{"https://ex"} + character + "ample.com/",
                  std::string{"https://u"} + character + "v@example.com/"}) {
                expect(encode_code(click_component(url)) ==
                       refrain::error_code::invalid_argument);
                const bytes raw{root_compound({
                    string_field("text", "Click"),
                    nested_compound_field("click_event",
                                          {string_field("action", "open_url"),
                                           string_field("url", url)}),
                })};
                expect(decode_code(raw) == refrain::error_code::parse_error);
            }
        }
    };

    "irrelevant click and hover fields are rejected on encode"_test = [] {
        expect(encode_code(net::text_component{
                   .text = "Click",
                   .style = net::text_style{
                       .click_event = net::text_click_event{
                           .action = net::text_click_action::open_url,
                           .url = std::string{"https://example.com"},
                           .command = std::string{"/help"},
                       }}}) == refrain::error_code::invalid_argument);
        expect(encode_code(net::text_component{
                   .text = "Hover",
                   .style = net::text_style{
                       .hover_event = net::text_hover_event{
                           .action = net::text_hover_action::show_text,
                           .text = net::text_component{.text = "tip"},
                           .count = 2U,
                       }}}) == refrain::error_code::invalid_argument);
        expect(
            encode_code(net::text_component{
                .text = "Hover",
                .style = net::text_style{
                    .hover_event = net::text_hover_event{
                        .action = net::text_hover_action::show_item,
                        .text = net::text_component{.text = "tip"},
                        .id = *net::text_identifier::parse("minecraft:stone"),
                    }}}) == refrain::error_code::invalid_argument);
    };

    "legacy root list component depth matches compound depth"_test = [] {
        const auto compound{
            decode_ok(nested_components(net::max_text_component_depth))};
        const auto nested{nested_components(net::max_text_component_depth)};
        const bytes payload{nested.begin() + 1, nested.end()};
        const auto from_list{decode_ok(root_list(10, {payload}))};
        check_equal(from_list == compound);
    };
};

} // namespace
