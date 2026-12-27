// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Permission checks are a `decide` event: the provider registers the base
// listener, a higher-priority listener can veto or accept without querying it,
// and the tri-state command result is preserved.

#include <refrain/contracts/services/hooks.hpp>
#include <refrain/server/command_bridge.hpp>

#include <support/permission_policy_provider.hpp>

#include <boost/ut.hpp>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace boost::ut;

namespace command = refrain::command;
namespace hooks = refrain::services::hooks;
namespace server = refrain::server;
namespace events = refrain::core::events;

constexpr std::string_view alice_uuid{"11111111-1111-1111-1111-111111111111"};

const suite event_hook_tests = [] {
    "hooks/permission checks dispatch as a decide event and short-circuit"_test =
        [] {
            auto environment{std::make_shared<server::command_environment>()};
            refrain::test_support::permission_policy_provider provider{};
            expect(provider.reload(
                "[defaults]\ndefault = \"deny\"\n"
                "nodes = [\"refrain.command.gamemode\", "
                "\"refrain.command.help\", \"refrain.command.list\"]\n"));
            environment->remember_key(42U, 7U, std::string{alice_uuid}, "Alice",
                                      "minecraft:overworld");
            environment->modes[7U] = refrain::net::game_mode::creative;
            server::bind_permissions(environment, provider.vtable(),
                                     provider.self());
            expect(environment->permission_query != nullptr);
            expect(environment->permission_subscription != 0U);

            command::player_source source{
                "Alice", 42U, command::level::admin,
                [](const command::message &) {},
                [] -> std::vector<std::string> { return {"Alice"}; }};

            // No policy listener: the bound provider decides and sees the same
            // subject and context fields the direct callback used to build.
            provider.clear_queries();
            expect(environment->query_permission(source,
                                                 "refrain.command.gamemode") ==
                   command::permission_decision::allowed);
            expect(provider.queries().size() == 1U);
            if (!provider.queries().empty()) {
                const auto &query{provider.queries().front()};
                expect(query.kind ==
                       refrain::services::permissions::subject_kind::player);
                expect(query.id == alice_uuid);
                expect(query.profile_name == "Alice");
                expect(query.node == "refrain.command.gamemode");
                expect(query.world == "minecraft:overworld");
                expect(query.gamemode == "creative");
                expect(query.op_level ==
                       static_cast<std::uint32_t>(command::level::admin));
            }

            // A higher-priority listener vetoes the node and the provider is
            // not consulted; the remaining lower-priority listeners do not
            // run either.
            auto deny{environment->hooks.subscribe<hooks::permission_check>(
                [](const hooks::permission_check &event) {
                    if (event.node == "refrain.command.gamemode") {
                        return refrain::contracts::event_decision{
                            .decided = true,
                            .outcome = std::unexpected{refrain::make_error(
                                refrain::error_code::permission_denied,
                                "vetoed by test policy")}};
                    }
                    return refrain::contracts::event_decision{.decided = false};
                },
                events::event_priority::high, "refrain.test.policy", 0)};
            auto allow{environment->hooks.subscribe<hooks::permission_check>(
                [](const hooks::permission_check &event) {
                    if (event.node == "refrain.command.help") {
                        return refrain::contracts::event_decision{
                            .decided = true, .outcome = refrain::status_ok()};
                    }
                    return refrain::contracts::event_decision{.decided = false};
                },
                events::event_priority::normal, "refrain.test.policy", 1)};
            provider.clear_queries();
            expect(environment->query_permission(source,
                                                 "refrain.command.gamemode") ==
                   command::permission_decision::denied);
            expect(provider.queries().empty());
            expect(
                environment->query_permission(source, "refrain.command.help") ==
                command::permission_decision::allowed);
            expect(provider.queries().empty());

            // A listener that passes leaves the provider's decision in charge.
            provider.clear_queries();
            expect(
                environment->query_permission(source, "refrain.command.list") ==
                command::permission_decision::allowed);
            expect(provider.queries().size() == 1U);

            // Re-binding replaces the previous provider listener instead of
            // stacking a second one.
            const auto previous{environment->permission_subscription};
            server::bind_permissions(environment, provider.vtable(),
                                     provider.self());
            expect(environment->permission_subscription != previous);
            environment->hooks.unsubscribe(deny);
            environment->hooks.unsubscribe(allow);
            provider.clear_queries();
            expect(
                environment->query_permission(source, "refrain.command.list") ==
                command::permission_decision::allowed);
            expect(provider.queries().size() == 1U);
        };

    "hooks/command interception wraps execution as an around event"_test = [] {
        auto environment{std::make_shared<server::command_environment>()};
        server::register_runtime_commands(environment);
        auto bridge{server::make_command_bridge(environment)};
        expect(static_cast<bool>(bridge.execute));
        const refrain::net::player_identity identity{
            .connection = 7,
            .id = {},
            .name = "Alex",
            .world = "world",
        };

        // Baseline: an unknown command is rejected by the dispatcher.
        const auto unknown{bridge.execute(identity, "wrapped help")};
        expect(unknown.handled);
        expect(!unknown.success);
        expect(!unknown.message.empty());
        expect(unknown.message.key.text().empty());

        // Around listener: rewrite the command before the terminal execution.
        std::vector<std::string> order{};
        const std::string rewritten{"help"};
        auto rewrite{environment->hooks.subscribe<hooks::command_intercept>(
            [&order, &rewritten](hooks::command_intercept &event,
                                 events::typed_bus::next_fn next) {
                order.push_back("rewrite-before");
                if (event.command == "wrapped help") {
                    event.command = rewritten;
                }
                auto result{next()};
                order.push_back("rewrite-after");
                return result;
            },
            events::event_priority::high, "refrain.test.commands", 0)};
        const auto rewritten_result{bridge.execute(identity, "wrapped help")};
        expect(rewritten_result.handled);
        expect(rewritten_result.success);
        expect(order ==
               (std::vector<std::string>{"rewrite-before", "rewrite-after"}));

        // Short-circuit: a listener that does not call next replaces the
        // execution and reports its own failure message.
        auto veto{environment->hooks.subscribe<hooks::command_intercept>(
            [](hooks::command_intercept &event,
               events::typed_bus::next_fn next) -> refrain::status {
                if (event.command == "veto") {
                    return std::unexpected{refrain::make_error(
                        refrain::error_code::permission_denied,
                        "blocked by middleware")};
                }
                return next();
            },
            events::event_priority::normal, "refrain.test.commands", 1)};
        const auto vetoed{bridge.execute(identity, "veto")};
        expect(vetoed.handled);
        expect(!vetoed.success);
        // A listener that replaces the text supplies final content, not a key
        // this server defined, so it arrives as a keyless message.
        expect(vetoed.message.key.text().empty()) << vetoed.message.fallback;
        expect(vetoed.message.fallback == "blocked by middleware");

        // A listener may also provide success feedback without running the
        // wrapped command.
        auto fake_ok{environment->hooks.subscribe<hooks::command_intercept>(
            [](hooks::command_intercept &event,
               events::typed_bus::next_fn next) -> refrain::status {
                if (event.command == "canned") {
                    event.handled = 1;
                    event.success = 1;
                    event.message = "canned response";
                    return refrain::status_ok();
                }
                return next();
            },
            events::event_priority::normal, "refrain.test.commands", 2)};
        const auto canned{bridge.execute(identity, "canned")};
        expect(canned.handled);
        expect(canned.success);
        expect(canned.message.key.text().empty()) << canned.message.fallback;
        expect(canned.message.fallback == "canned response");

        // Removing the around listeners restores the exact baseline behavior.
        environment->hooks.unsubscribe(rewrite);
        environment->hooks.unsubscribe(veto);
        environment->hooks.unsubscribe(fake_ok);
        const auto restored{bridge.execute(identity, "wrapped help")};
        expect(restored.handled);
        expect(!restored.success);
        expect(restored.message == unknown.message);

        // A middleware listener can call next and then clear the terminal
        // feedback message.
        auto clear_message{
            environment->hooks.subscribe<hooks::command_intercept>(
                [](hooks::command_intercept &event,
                   events::typed_bus::next_fn next) -> refrain::status {
                    auto result{next()};
                    if (event.command == "wrapped help") {
                        event.message = {};
                    }
                    return result;
                },
                events::event_priority::high, "refrain.test.commands", 3)};
        const auto cleared{bridge.execute(identity, "wrapped help")};
        expect(cleared.handled);
        expect(!cleared.success);
        expect(cleared.message.empty());
        environment->hooks.unsubscribe(clear_message);

        const auto help{bridge.execute(identity, "help")};
        expect(help.handled);
        expect(help.success);
    };
};

} // namespace
