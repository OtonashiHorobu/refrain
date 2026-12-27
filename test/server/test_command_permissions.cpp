// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Permission gate at the command frontends: the server console holds every
// node through the injected provider, and a composition without a permission
// service defaults to the everyone fallback so administrative commands stay
// hidden and denied.

#include <refrain/command/command.hpp>
#include <refrain/contracts/services/permissions.hpp>
#include <refrain/net/server.hpp>
#include <refrain/server/command_bridge.hpp>

#include <support/permission_policy_provider.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace command = refrain::command;
namespace net = refrain::net;
namespace server = refrain::server;

template <typename TTree>
[[nodiscard]] auto tree_has_literal(const TTree &tree, std::string_view name)
    -> bool {
    return std::ranges::any_of(
        tree.nodes, [name](const auto &node) { return node.name == name; });
}

/// Policy that holds nothing except the resolver's own console rule.
constexpr std::string_view deny_everything_policy{R"(
[defaults]
default = "deny"
)"};

const suite command_permission_gate_tests = [] {
    "commands/the console holds every node through the provider"_test = [] {
        auto environment{std::make_shared<server::command_environment>()};
        refrain::test_support::permission_policy_provider provider{};
        expect(provider.reload(deny_everything_policy));
        server::bind_permissions(environment, provider.vtable(),
                                 provider.self());
        expect(static_cast<bool>(environment->permission_query));
        expect(static_cast<bool>(environment->permission_revision));
        expect(environment->permission_revision() == provider.revision());
        const auto bridge{server::make_command_bridge(environment)};
        expect(static_cast<bool>(bridge.tree));
        provider.clear_queries();

        // A source at the lowest vanilla level still passes every node,
        // because the provider answers the console subject as allowed.
        command::console_source console{command::level::everyone};
        const auto tree{environment->dispatcher.tree(console)};
        expect(tree != nullptr);
        if (tree == nullptr) {
            return;
        }
        for (const auto *name :
             {"help", "list", "say", "gamemode", "defaultgamemode",
              "difficulty", "time", "weather", "hardcore", "mods"}) {
            expect(tree_has_literal(*tree, name)) << name;
        }
        const auto executed{environment->dispatcher.execute("list", console)};
        expect(static_cast<bool>(executed)) << "the console failed /list";
        bool saw_console_query{false};
        for (const auto &query : provider.queries()) {
            if (query.node != "refrain.command.gamemode") {
                continue;
            }
            saw_console_query = true;
            expect(query.kind ==
                   refrain::services::permissions::subject_kind::console);
        }
        expect(saw_console_query);
    };

    "commands/without a provider every player gets the everyone fallback"_test =
        [] {
            auto environment{std::make_shared<server::command_environment>()};
            expect(environment->permission == command::level::everyone);
            expect(!environment->permission_query);
            const auto bridge{server::make_command_bridge(environment)};
            const auto id{refrain::net::uuid::parse(
                "dd12be42-52a9-4a91-a8a1-11c01849e498")};
            expect(id.has_value());
            const refrain::net::player_identity identity{
                .connection = 1,
                .id = id.value_or(refrain::net::uuid{}),
                .name = "Alice",
                .world = {},
            };
            const auto tree{bridge.tree(identity)};
            expect(tree != nullptr);
            if (tree == nullptr) {
                return;
            }
            for (const auto *name :
                 {"help", "list", "me", "msg", "tell", "w"}) {
                expect(tree_has_literal(*tree, name)) << name;
            }
            for (const auto *name :
                 {"say", "gamemode", "defaultgamemode", "difficulty", "time",
                  "weather", "hardcore", "tp", "give", "mods", "permissions",
                  "save-all"}) {
                expect(!tree_has_literal(*tree, name)) << name;
            }
            const auto denied = [&](std::string_view line,
                                    std::string_view node) {
                const auto feedback{bridge.execute(identity, line)};
                expect(feedback.handled) << line;
                expect(!feedback.success) << line;
                // The denial is a keyed message naming the command and the
                // node, so a client localizes the sentence around both values.
                const auto text{net::render_english(feedback.message)
                                    .value_or(feedback.message.fallback)};
                expect(feedback.message.key.text() ==
                       "refrain.command.permission_denied")
                    << line << ": " << text;
                expect(feedback.message.arguments.size() == 2U) << text;
                expect(std::holds_alternative<std::string>(
                    feedback.message.arguments[1].value))
                    << text;
                expect(std::get<std::string>(
                           feedback.message.arguments[1].value) == node)
                    << line << ": " << text;
            };
            denied("gamemode creative", "refrain.command.gamemode");
            denied("give Alice stone 1", "refrain.command.give");
            denied("tp 0 64 0", "refrain.command.teleport");
            denied("hardcore on", "refrain.command.hardcore");
            denied("mods list", "refrain.mods.admin");
            denied("permissions check Alice refrain.command.help",
                   "refrain.permissions.admin");
        };

    "commands/an explicit embedding override raises the provider-less fallback"_test =
        [] {
            auto environment{std::make_shared<server::command_environment>()};
            environment->permission = command::level::admin;
            const auto bridge{server::make_command_bridge(environment)};
            const auto id{refrain::net::uuid::parse(
                "dd12be42-52a9-4a91-a8a1-11c01849e498")};
            expect(id.has_value());
            const refrain::net::player_identity identity{
                .connection = 1,
                .id = id.value_or(refrain::net::uuid{}),
                .name = "Alice",
                .world = {},
            };
            const auto tree{bridge.tree(identity)};
            expect(tree != nullptr);
            if (tree == nullptr) {
                return;
            }
            for (const auto *name : {"help", "list", "say", "gamemode",
                                     "hardcore", "mods", "permissions"}) {
                expect(tree_has_literal(*tree, name)) << name;
            }
            expect(!tree_has_literal(*tree, "save-all"));
            // /mods passes the permission gate and reaches the missing service.
            const auto feedback{bridge.execute(identity, "mods list")};
            expect(feedback.handled);
            expect(!feedback.success);
            const auto text{net::render_english(feedback.message)
                                .value_or(feedback.message.fallback)};
            expect(text.find("unavailable") != std::string::npos) << text;
        };
};

} // namespace
