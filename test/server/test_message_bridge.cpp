// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/command/command.hpp>
#include <refrain/net/server.hpp>
#include <refrain/server/command_bridge.hpp>

#include <boost/ut.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace boost::ut;

namespace command = refrain::command;
namespace net = refrain::net;
namespace server = refrain::server;

const suite message_bridge_tests = [] {
    "a keyed command message becomes a translatable component with its "
    "arguments"_test = [] {
        const auto text{
            server::command_message(net::messages::chat_announcement,
                                    {"Admin", std::string{"restart in 1m"}})};
        const auto message{server::net_message(text)};
        expect(message.key.text() == "chat.type.announcement");
        expect(message.fallback == "[%s] %s");
        expect(message.arguments.size() == 2U);

        const auto component{message.to_text_component()};
        expect(component.translatable.has_value());
        if (!component.translatable) {
            return;
        }
        expect(component.translatable->with.size() == 2U);
        if (component.translatable->with.size() != 2U) {
            return;
        }
        const auto *first{
            std::get_if<std::string>(&component.translatable->with[0].value)};
        expect(first != nullptr && *first == "Admin");
    };

    "text with no key travels as a literal component so nothing in it is "
    "substituted"_test = [] {
        const auto text{command::message::literal("50% done, %s stays")};
        const auto message{server::net_message(text)};
        expect(message.key.text().empty());
        const auto component{message.to_text_component()};
        expect(!component.translatable.has_value());
        expect(component.text == "50% done, %s stays");
    };

    "arguments supplied with keyless text are substituted rather than dropped"_test =
        [] {
            const command::message text{
                {}, "used %s of %s", {std::int64_t{3}, std::int64_t{9}}};
            const auto message{server::net_message(text)};
            expect(message.key.text().empty());
            expect(message.fallback == "used 3 of 9") << message.fallback;
        };

    "an empty command message converts to nothing to send"_test = [] {
        const auto message{server::net_message(command::message{})};
        expect(message.empty());
    };

    "player-authored text keeps its characters and sheds what a component "
    "string cannot hold"_test = [] {
        const auto text{server::command_message(net::messages::chat_text,
                                                {"Notch", "héllo ok"})};
        const auto message{server::net_message(text)};
        expect(message.arguments.size() == 2U);
        if (message.arguments.size() != 2U) {
            return;
        }
        expect(std::get<std::string>(message.arguments[1].value) == "héllo ok");

        // A supplementary code point cannot be encoded, so it is removed and
        // the rest of the line still reaches the recipient.
        const auto emoji{server::command_message(net::messages::chat_text,
                                                 {"Notch", "a\U0001F600b"})};
        const auto cleaned{server::net_message(emoji)};
        expect(cleaned.arguments.size() == 2U);
        if (cleaned.arguments.size() == 2U) {
            expect(std::get<std::string>(cleaned.arguments[1].value) == "ab");
        }
        expect(static_cast<bool>(
            net::component_is_valid(cleaned.to_text_component())));
    };

    "a message too large to encode still reaches the player in english"_test =
        [] {
            // Every argument is at the component string limit, so the tree
            // cannot be encoded. Dropping the feedback would hide what the
            // command reported.
            std::vector<command::message_argument> widest{};
            for (std::size_t index{0}; index < net::max_message_arguments;
                 ++index) {
                widest.emplace_back(std::string(30'000U, 'x'));
            }
            const command::message text{"refrain.command.test",
                                        "first %s second %s",
                                        std::move(widest)};
            const auto message{server::net_message(text)};
            expect(!message.empty());
            expect(message.key.text().empty())
                << "oversized feedback falls back to "
                   "final text";
            expect(!message.fallback.empty());
            // The English rendering kept both argument values rather than a
            // generic sentence.
            expect(message.fallback.rfind("first ", 0U) == 0U)
                << message.fallback.substr(0, 32);
            expect(static_cast<bool>(
                net::component_is_valid(message.to_text_component())));
        };

    "an over-long pass-through message is shortened rather than replaced"_test =
        [] {
            const auto text{
                command::message::literal(std::string(10'000U, 'e'))};
            const auto message{server::net_message(text)};
            expect(!message.empty());
            expect(message.fallback.size() <= net::max_message_fallback_bytes);
            expect(message.fallback.find('e') != std::string::npos);
            expect(static_cast<bool>(
                net::component_is_valid(message.to_text_component())));
        };
};

} // namespace
