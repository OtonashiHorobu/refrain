// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/data/json.hpp>
#include <refrain/net/message.hpp>
#include <refrain/net/wire.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace {

using namespace boost::ut;

namespace json = refrain::data::json;
namespace net = refrain::net;

/// Encode a component through the wire codec and read it back, so a test
/// asserts on what a client actually receives.
[[nodiscard]] auto round_trip(const net::text_component &component)
    -> std::optional<net::text_component> {
    std::vector<std::byte> bytes;
    net::writer out{bytes};
    if (auto encoded{net::encode_text_component(out, component)}; !encoded) {
        return std::nullopt;
    }
    net::reader in{bytes};
    net::text_component decoded{};
    if (auto status{net::decode_text_component(in, decoded)}; !status) {
        return std::nullopt;
    }
    return decoded;
}

/// A list of rendered argument texts, for the template helper.
[[nodiscard]] auto texts(std::initializer_list<std::string_view> values)
    -> std::vector<std::string> {
    return std::vector<std::string>{values.begin(), values.end()};
}

/// The English text a message produces, or a marker when it cannot be built or
/// rendered, so a failing case names itself in the assertion output.
[[nodiscard]] auto english(const refrain::result<net::player_message> &message)
    -> std::string {
    if (!message) {
        return "<rejected>";
    }
    return net::render_english(*message).value_or("<unrenderable>");
}

const suite tests = [] {
    "a message sends a key, an always-present english fallback and separate "
    "arguments"_test = [] {
        const auto message{net::make_message(net::messages::chat_announcement,
                                             {"Admin", "restart in 1m"})};
        expect(static_cast<bool>(message));
        if (!message) {
            return;
        }
        expect(message->key.text() == "chat.type.announcement");
        expect(message->fallback == "[%s] %s");
        expect(message->arguments.size() == 2U);

        const auto component{message->to_text_component()};
        expect(component.translatable.has_value());
        if (!component.translatable) {
            return;
        }
        expect(component.translatable->key == "chat.type.announcement");
        // The fallback travels with the key, so a client without the
        // translation still shows the sentence.
        expect(component.translatable->fallback == "[%s] %s");
        expect(component.text.empty());
        expect(component.translatable->with.size() == 2U);
        expect(round_trip(component).has_value());
    };

    "text a player wrote stays a dynamic argument and is never localized"_test =
        [] {
            const std::string_view typed{R"(say "hi" %s {a:1})"};
            const auto message{net::make_message(
                net::messages::chat_text, {"Notch", std::string{typed}})};
            expect(static_cast<bool>(message));
            if (!message) {
                return;
            }
            const auto decoded{round_trip(message->to_text_component())};
            expect(decoded.has_value());
            if (!decoded || !decoded->translatable) {
                return;
            }
            // The template is the vanilla one; the player's text, including its
            // own percent sign and braces, is carried unchanged as an argument.
            expect(decoded->translatable->key == "chat.type.text");
            expect(decoded->translatable->fallback == "<%s> %s");
            expect(decoded->translatable->with.size() == 2U);
            if (decoded->translatable->with.size() != 2U) {
                return;
            }
            const auto *text{std::get_if<std::string>(
                &decoded->translatable->with[1].value)};
            expect(text != nullptr);
            if (text != nullptr) {
                expect(*text == typed);
            }
            expect(net::render_english(*message) ==
                   "<Notch> " + std::string{typed});
        };

    "vanilla keys render the vanilla english sentence"_test = [] {
        expect(english(net::make_message(net::messages::death_slayer,
                                         {"Victim", "Killer"})) ==
               "Victim was slain by Killer");
        expect(
            english(net::make_message(net::messages::death_fall, {"Steve"})) ==
            "Steve hit the ground too hard");
        expect(english(net::make_message(net::messages::chat_text,
                                         {"Notch", "hi"})) == "<Notch> hi");
        expect(english(net::make_message(net::messages::chat_announcement,
                                         {"Admin", "restart in 1m"})) ==
               "[Admin] restart in 1m");
        expect(english(net::make_message(net::messages::message_incoming,
                                         {"Alice", "hello there"})) ==
               "Alice whispers to you: hello there");
        expect(english(net::make_message(net::messages::chat_emote,
                                         {"Alice", "waves"})) ==
               "* Alice waves");
    };

    "template substitution follows the positional and sequential forms"_test =
        [] {
            // `%1$s`-style indices are one-based and may repeat.
            expect(net::format_english("%2$s then %1$s", texts({"a", "b"})) ==
                   "b then a");
            expect(net::format_english("%1$s and %1$s", texts({"only"})) ==
                   "only and only");
            // A plain `%s` consumes arguments in order.
            expect(net::format_english("%s/%s/%s", texts({"x", "y", "z"})) ==
                   "x/y/z");
        };

    "an unsupported template renders as its raw text rather than a partial "
    "substitution"_test = [] {
        const std::string_view two{"%1$s and %2$s met"};
        expect(net::format_english(two, texts({"only"})) == two);
        expect(net::format_english(two, texts({"a", "b"})) == "a and b met");
        // `%%` is a literal percent sign.
        expect(net::format_english("100%% loaded", texts({})) == "100% loaded");
        // A flag other than `s`, a lone `%`, index zero and a malformed index
        // all keep the template.
        expect(net::format_english("value %d", texts({"7"})) == "value %d");
        expect(net::format_english("trailing %", texts({"7"})) == "trailing %");
        expect(net::format_english("%0$s", texts({"7"})) == "%0$s");
        // A `$s` tail is not a placeholder: only a percent sign starts one, so
        // the argument substitutes and the tail is copied as plain text.
        expect(net::format_english("%s$s", texts({"7", "8"})) == "7$s");
        // A message sent without its arguments is still deliverable.
        expect(english(net::make_message(net::messages::command_list, {})) ==
               "Players (%s): %s");
    };

    "scalar arguments render as the text a client shows for them"_test = [] {
        expect(english(net::make_message(net::messages::command_list,
                                         {std::int64_t{2}, "Alice, Bob"})) ==
               "Players (2): Alice, Bob");
        expect(english(net::make_message(std::string_view{"refrain.test.three"},
                                         "a %s b %s c %s", {true, 3, 1.5})) ==
               "a true b 3 c 1.5");
        expect(
            english(net::make_message(std::string_view{"refrain.test.negative"},
                                      "x %s y", {-4})) == "x -4 y");
    };

    "a nested component argument renders inside the outer sentence and keeps "
    "its key"_test = [] {
        const auto inner{
            net::make_message(net::messages::chat_text, {"Notch", "hi"})};
        expect(static_cast<bool>(inner));
        if (!inner) {
            return;
        }
        const auto outer{net::make_message(
            std::string_view{"refrain.test.nested"}, "said: %s",
            {net::message_argument{inner->to_text_component()}})};
        expect(outer && net::render_english(*outer) == "said: <Notch> hi");
        const auto decoded{round_trip(outer->to_text_component())};
        expect(decoded.has_value());
        if (!decoded || !decoded->translatable ||
            decoded->translatable->with.empty()) {
            return;
        }
        const auto *nested{std::get_if<net::text_component_ref>(
            &decoded->translatable->with[0].value)};
        expect(nested != nullptr && nested->has_value());
        if (nested != nullptr && nested->has_value()) {
            expect((*nested)->translatable &&
                   (*nested)->translatable->key == "chat.type.text");
        }
    };

    "final text travels as a literal component so a percent sign is not read "
    "as a placeholder"_test = [] {
        const auto message{net::literal_message("50% done and %s stays")};
        expect(static_cast<bool>(message));
        if (!message) {
            return;
        }
        expect(message->key.text().empty());
        const auto component{message->to_text_component()};
        expect(component.text == "50% done and %s stays");
        expect(!component.translatable.has_value());
        const auto decoded{round_trip(component)};
        expect(decoded.has_value());
        if (decoded) {
            expect(decoded->text == component.text);
            const auto back{net::player_message::from_text_component(*decoded)};
            expect(back.has_value());
            if (back) {
                expect(back->key.text().empty());
                expect(back->fallback == component.text);
            }
        }
        expect(net::render_english(*message) == "50% done and %s stays");
    };

    "a keyed message always carries its english fallback on the wire"_test =
        [] {
            const auto message{
                net::make_message(net::messages::save_success, {})};
            expect(static_cast<bool>(message));
            if (!message) {
                return;
            }
            expect(!message->key.text().empty());
            const auto component{message->to_text_component()};
            expect(component.translatable.has_value());
            if (component.translatable) {
                expect(component.translatable->key == "commands.save.success");
                expect(component.translatable->fallback == "Saved the game");
                expect(component.translatable->with.empty());
            }
            expect(net::render_english(*message) == "Saved the game");
        };

    "an unusable key, fallback or argument count fails as a value"_test = [] {
        // A key is dotted and bounded.
        expect(!net::player_message::make("nodot", "x", {}).has_value());
        expect(!net::player_message::make(
                    std::string(net::max_message_key_bytes + 1U, 'a'), "x", {})
                    .has_value());
        expect(!net::player_message::make("refrain.", "x", {}).has_value());
        expect(!net::player_message::make(".refrain", "x", {}).has_value());
        expect(!net::player_message::make("", "x", {}).has_value());
        // The English fallback is required and bounded.
        expect(!net::player_message::make("refrain.a", "", {}).has_value());
        expect(!net::player_message::make(
                    "refrain.a",
                    std::string(net::max_message_fallback_bytes + 1U, 'x'), {})
                    .has_value());
        // Too many arguments.
        std::vector<net::message_argument> many(net::max_message_arguments + 1U,
                                                net::message_argument{"x"});
        expect(!net::player_message::make("refrain.a", "x", many).has_value());
        // Text a component string field cannot carry.
        expect(!net::player_message::make("refrain.a", "\U0001F600", {})
                    .has_value());
        expect(!net::player_message::make("refrain.a",
                                          std::string{"nul\0byte", 7}, {})
                    .has_value());
        expect(net::player_message::make("refrain.a", "ok", {}).has_value());
        expect(net::player_message::make("death.attack.fall", "x", {})
                   .has_value());
        expect(!net::literal_message("").has_value());
    };

    "a default message is empty and carries nothing to send"_test = [] {
        const net::player_message none{};
        expect(none.empty());
        const auto some{net::literal_message("text")};
        expect(some && !some->empty());
    };

    "an oversized or malformed component is reported before it reaches the "
    "wire"_test = [] {
        // A chain one sibling deep past the nesting limit: built by appending
        // the current node as a child of a fresh parent, so the tree grows by
        // one node per level. Re-appending a node to itself would double the
        // tree at every level and exhaust memory before the depth bound is ever
        // reached.
        net::text_component chain{.text = "leaf"};
        for (std::size_t level{0}; level <= net::max_text_component_depth;
             ++level) {
            net::text_component parent{.text = "level"};
            parent.extra.push_back(std::move(chain));
            chain = std::move(parent);
        }
        expect(!net::component_is_valid(chain));
        expect(!net::render_english(chain).has_value());

        net::text_component astral{.text = "ok \U0001F600"};
        expect(!net::component_is_valid(astral));
        expect(!net::render_english(astral).has_value());
        expect(!net::literal_message(std::string{"\U0001F600"}).has_value());

        // A message whose arguments make the tree too large fails at build
        // time rather than yielding a packet that drops the whole message. Each
        // argument is at the per-string character limit, so every field passes
        // on its own and only the assembled tree exceeds the component byte
        // bound.
        std::vector<net::message_argument> widest{};
        for (std::size_t index{0}; index < net::max_message_arguments;
             ++index) {
            widest.emplace_back(
                std::string(net::max_message_argument_chars, 'x'));
        }
        expect(!net::player_message::make("refrain.a", "x %s", widest)
                    .has_value());
    };

    "player text is stripped of what a component string cannot hold"_test = [] {
        expect(net::sanitize_component_text("plain ascii") == "plain ascii");
        // Two- and three-byte characters are in the Basic Multilingual Plane
        // and survive: they are what a component string field is limited to.
        expect(net::sanitize_component_text("héllo λόγος") == "héllo λόγος");
        // A supplementary code point is dropped rather than losing the message.
        expect(net::sanitize_component_text("a\U0001F600b") == "ab");
        expect(net::sanitize_component_text(std::string{"nul\0byte", 8}) ==
               "nulbyte");
        // A long run of ASCII is cut at the character limit.
        const auto long_text{net::sanitize_component_text(
            std::string(net::max_message_argument_chars + 100U, 'x'))};
        expect(long_text.size() == net::max_message_argument_chars);
        // Invalid bytes are dropped one at a time, so the valid text that
        // follows them survives instead of being swallowed with them.
        expect(net::sanitize_component_text("bad\xFF\xFE"
                                            "end") == "badend");
        // A 3-byte character is one character but three bytes: both bounds
        // hold, and the cut lands on a whole character.
        const std::string third{"\xE4\xB8\x96"}; // one BMP character
        std::string repeated{};
        for (std::size_t index{0}; index < 40'000U; ++index) {
            repeated += third;
        }
        const auto wide{net::sanitize_component_text(repeated + "ab")};
        expect(!wide.empty());
        expect(wide.size() % 3U == 0U) << wide.size();
        expect(wide.size() <= 0xFFFFU) << wide.size();
        expect(wide.substr(0, 3U) == third);
        // Sanitized text is always something the codec accepts.
        expect(static_cast<bool>(net::component_is_valid(net::text_component{
            .text =
                net::sanitize_component_text("mix \U0001F600 héllo\xFF")})));
    };

    "component JSON keeps text inside its string field"_test = [] {
        const auto message{net::literal_message(R"json(a"}{"evil":1})json")};
        expect(static_cast<bool>(message));
        if (!message) {
            return;
        }
        const auto json{net::component_to_json(message->to_text_component())};
        expect(static_cast<bool>(json));
        if (!json) {
            return;
        }
        // The serialized form keeps the payload inside one JSON string: the
        // quote and backslash runs are escaped, so the reason cannot close its
        // string.
        expect(*json == R"json({"text":"a\"}{\"evil\":1}"})json") << *json;
        const auto parsed{json::value::parse(*json)};
        expect(static_cast<bool>(parsed));
        if (!parsed) {
            return;
        }
        expect((*parsed)["text"].as_string().value_or("") ==
               R"json(a"}{"evil":1})json");

        const auto control{net::literal_message(std::string{"tab\there"})};
        const auto escaped{
            control ? net::component_to_json(control->to_text_component())
                    : refrain::result<std::string>{std::string{}}};
        expect(escaped && escaped->find(R"(\t)") != std::string::npos);
    };

    "component JSON emits the server's shapes and refuses the rest"_test = [] {
        const auto message{
            net::make_message(net::messages::chat_text, {"Notch", "hi"})};
        expect(static_cast<bool>(message));
        if (!message) {
            return;
        }
        const auto body{net::component_to_json(message->to_text_component())};
        expect(static_cast<bool>(body));
        if (!body) {
            return;
        }
        const auto parsed{json::value::parse(*body)};
        expect(static_cast<bool>(parsed));
        if (!parsed) {
            return;
        }
        expect((*parsed)["translate"].as_string().value_or("") ==
               "chat.type.text");
        expect((*parsed)["fallback"].as_string().value_or("") == "<%s> %s");
        const auto items{(*parsed)["with"].as_array()};
        expect(items.has_value());
        if (items && items->size() == 2U) {
            expect((*items)[0].as_string().value_or("") == "Notch");
            expect((*items)[1].as_string().value_or("") == "hi");
        }

        net::text_component styled{.text = "red",
                                   .style = net::text_style{.bold = true}};
        expect(!net::component_to_json(styled));
        expect(net::component_to_json(styled).error().code ==
               refrain::error_code::unsupported);

        net::text_component nbt{.nbt = net::nbt_content{
                                    .path = "Items",
                                    .entity = std::string{"@s"},
                                }};
        expect(net::component_to_json(nbt).error().code ==
               refrain::error_code::unsupported);
    };

    "a decoded component converts back only when it carries a key and a "
    "fallback"_test = [] {
        const auto message{net::make_message(net::messages::death_slayer,
                                             {"Victim", "Killer"})};
        expect(static_cast<bool>(message));
        if (!message) {
            return;
        }
        const auto decoded{round_trip(message->to_text_component())};
        expect(decoded.has_value());
        if (!decoded) {
            return;
        }
        const auto back{net::player_message::from_text_component(*decoded)};
        expect(static_cast<bool>(back));
        if (back) {
            expect(*back == *message);
        }

        // A client may send any component, so it cannot smuggle a keyless or
        // fallback-less message into a server-originated send.
        net::text_component no_fallback{};
        no_fallback.translatable = net::translatable_content{
            .key = "multiplayer.player.joined", .fallback = std::nullopt};
        expect(
            !net::player_message::from_text_component(no_fallback).has_value());

        net::text_component keyless{};
        keyless.translatable =
            net::translatable_content{.key = "", .fallback = std::string{"x"}};
        expect(!net::player_message::from_text_component(keyless).has_value());

        // A plain string component is final text, so it converts to a
        // keyless message rather than being rejected.
        net::text_component literal{.text = "hello"};
        const auto final_text{
            net::player_message::from_text_component(literal)};
        expect(final_text.has_value());
        if (final_text) {
            expect(final_text->key.text().empty());
            expect(final_text->fallback == "hello");
        }

        // Content only a client can resolve has no server-side equivalent.
        net::text_component bound{.keybind = std::string{"key.jump"}};
        expect(!net::player_message::from_text_component(bound).has_value());

        // A component with siblings or style is refused rather than
        // converted into a message that lost part of what it showed.
        net::text_component with_extra{.text = "head"};
        with_extra.extra.push_back(net::text_component{.text = " tail"});
        expect(
            !net::player_message::from_text_component(with_extra).has_value());
        net::text_component styled_in{.text = "red",
                                      .style = net::text_style{.bold = true}};
        expect(
            !net::player_message::from_text_component(styled_in).has_value());

        net::text_component wide_key{};
        wide_key.translatable = net::translatable_content{
            .key = std::string(net::max_message_key_bytes + 1U, 'a'),
            .fallback = std::string{"x"}};
        expect(!net::player_message::from_text_component(wide_key).has_value());
    };

    "a key reports its namespace and path"_test = [] {
        const auto key{net::message_key::parse("refrain.command.list")};
        expect(static_cast<bool>(key));
        if (!key) {
            return;
        }
        expect(key->namespace_part() == "refrain");
        expect(key->path_part() == "command.list");
        expect(key->text() == "refrain.command.list");

        // A camel-case segment is legal: the vanilla table mixes both forms.
        const auto vanilla{net::message_key::parse("death.attack.outOfWorld")};
        expect(static_cast<bool>(vanilla));
        if (vanilla) {
            expect(vanilla->namespace_part() == "death");
            expect(vanilla->path_part() == "attack.outOfWorld");
        }

        // A mod id is a valid key prefix; malformed syntax is not.
        expect(net::message_key::parse("refrain.example_mod.some.thing")
                   .has_value());
        expect(!net::message_key::parse("").has_value());
        expect(!net::message_key::parse("a..b").has_value());
        expect(!net::message_key::parse("a. b").has_value());
        expect(!net::message_key::parse("a/b.c").has_value());
        expect(!net::message_key::parse("single").has_value());
    };

    "the reviewed message table is valid, encodable and english-renderable"_test =
        [] {
            // The table is the whole player-facing surface this server
            // originates, so every entry must build, survive the wire codec,
            // serialize to JSON and render non-empty English, both bare and
            // with enough arguments to fill any of its templates.
            std::vector<std::string> keys{};
            for (const auto &entry : net::all_messages) {
                keys.push_back(std::string{entry.key});
                const auto bare{net::player_message::make(
                    entry.key, std::string{entry.fallback}, {})};
                expect(bare.has_value()) << entry.key;
                if (!bare) {
                    continue;
                }
                expect(round_trip(bare->to_text_component()).has_value())
                    << entry.key;
                const auto rendered{net::render_english(*bare)};
                expect(rendered.has_value()) << entry.key;
                expect(rendered && !rendered->empty()) << entry.key;
                expect(static_cast<bool>(
                    net::component_to_json(bare->to_text_component())))
                    << entry.key;

                std::vector<net::message_argument> widest{};
                for (std::size_t index{0}; index < net::max_message_arguments;
                     ++index) {
                    widest.emplace_back("x");
                }
                const auto full{net::player_message::make(
                    entry.key, std::string{entry.fallback}, std::move(widest))};
                expect(full.has_value()) << entry.key;
                if (full) {
                    expect(round_trip(full->to_text_component()).has_value())
                        << entry.key;
                }
            }
            expect(!keys.empty());
            // A key appears once, so a call site can never pick two different
            // templates for the same message.
            std::sort(keys.begin(), keys.end());
            const auto duplicate{std::adjacent_find(keys.begin(), keys.end())};
            expect(duplicate == keys.end())
                << (duplicate == keys.end() ? std::string{} : *duplicate);
        };
};

} // namespace
