// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/command_bridge.hpp>

#include <refrain/app/mod_management.hpp>
#include <refrain/command/parsers.hpp>
#include <refrain/core/hash.hpp>
#include <refrain/permissions/client.hpp>
#include <refrain/server/command_tree_wire.hpp>

#include "command_world_commands.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace refrain::server {

auto player_identity_key(const net::uuid &id) -> std::uint64_t {
    return core::hash::fnv1a_64(std::as_bytes(std::span{id.bytes}));
}

auto command_message(const net::known_message &text,
                     std::vector<command::message_argument> arguments)
    -> command::message {
    return command::message{std::string{text.key}, std::string{text.fallback},
                            std::move(arguments)};
}

auto net_message(const command::message &text) -> net::player_message {
    if (text.empty()) {
        // No feedback at all. Turning it into a message with content would make
        // the network layer send a packet the command never asked for.
        return net::player_message{};
    }
    std::vector<net::message_argument> arguments{};
    arguments.reserve(text.arguments.size());
    for (const auto &argument : text.arguments) {
        std::visit(
            [&](const auto &alternative) {
                using stored = std::remove_cvref_t<decltype(alternative)>;
                if constexpr (std::is_same_v<stored, std::string>) {
                    // Player-authored or data-driven text is carried unchanged,
                    // only stripped of what a component string cannot hold.
                    arguments.push_back(net::message_argument{
                        net::sanitize_component_text(alternative)});
                } else {
                    arguments.push_back(net::message_argument{alternative});
                }
            },
            argument.value);
    }
    if (text.key.empty()) {
        // Pass-through text with no key: a client must show it verbatim, so any
        // arguments are substituted here rather than dropped on the floor.
        // Clamping keeps an over-long downstream message readable and
        // shortened, which beats replacing it with a generic sentence that says
        // nothing about what failed.
        const auto rendered{
            text.arguments.empty()
                ? std::string{text.fallback}
                : net::format_english(text.fallback, arguments)};
        auto literal{net::literal_message(net::clamp_component_text(rendered))};
        return literal ? *literal : net::player_message{};
    }
    // Passed as an lvalue on purpose: `make` takes its arguments by value, so a
    // rejection leaves the local vector intact for the rendering below.
    auto message{net::player_message::make(text.key, text.fallback, arguments)};
    if (message) {
        return *message;
    }
    // The message does not fit the component limits. Send its rendered English
    // instead of losing the feedback: the player still reads what happened,
    // only untranslated.
    const auto rendered{net::format_english(text.fallback, arguments)};
    auto fallback{net::literal_message(net::clamp_component_text(rendered))};
    return fallback ? *fallback : net::player_message{};
}

namespace {

/// The input token an argument was parsed from, so a message can name the value
/// the player typed rather than the value the parser produced.
[[nodiscard]] auto raw_token(const command::context &context,
                             std::string_view name) -> std::string {
    const auto *entry{context.find(name)};
    if (entry == nullptr || entry->end > context.input().size()) {
        return {};
    }
    return std::string{
        context.input().substr(entry->start, entry->end - entry->start)};
}

/// The weather word a `/weather` line named, so the reply echoes the state the
/// player asked for rather than the two flags it resolved to.
[[nodiscard]] auto weather_name(bool raining, bool thundering)
    -> std::string_view {
    if (thundering) {
        return "thunder";
    }
    return raining ? "rain" : "clear";
}

/// The vanilla difficulty word for a level, so the message argument matches the
/// name a client shows for that difficulty.
[[nodiscard]] auto difficulty_name(std::int32_t level) -> std::string_view {
    switch (level) {
    case 0:
        return "peaceful";
    case 1:
        return "easy";
    case 3:
        return "hard";
    default:
        return "normal";
    }
}

[[nodiscard]] auto identity_key(const net::player_identity &identity)
    -> std::uint64_t {
    return player_identity_key(identity.id);
}

/// The command module's typed game mode and the network layer's enum enumerate
/// the same four modes in the same order; keep the conversion explicit so a
/// renumbering on either side fails to compile instead of silently mapping.
[[nodiscard]] auto to_net_mode(command::game_mode mode) -> net::game_mode {
    switch (mode) {
    case command::game_mode::survival:
        return net::game_mode::survival;
    case command::game_mode::creative:
        return net::game_mode::creative;
    case command::game_mode::adventure:
        return net::game_mode::adventure;
    case command::game_mode::spectator:
        return net::game_mode::spectator;
    }
    return net::game_mode::survival;
}

[[nodiscard]] auto make_source(const std::shared_ptr<command_environment> &env,
                               const net::player_identity &identity)
    -> command::player_source {
    const auto key{identity_key(identity)};
    env->remember_key(key, identity.connection, identity.id.to_string(),
                      std::string{identity.name}, std::string{identity.world});
    auto online = [env]() -> std::vector<std::string> {
        std::vector<std::string> names{};
        if (env->listener == nullptr) {
            return names;
        }
        for (auto &player : env->listener->player_names()) {
            names.push_back(std::move(player.name));
        }
        return names;
    };
    // An active permission provider makes the policy authoritative, and no
    // persisted operator list supplies a real vanilla level yet, so the
    // subject's op level is zero. Without a provider the fallback level
    // applies to every player; it defaults to everyone so only everyone-level
    // nodes are usable, while an embedding can raise it explicitly.
    const auto ladder{env->permission_query ? command::level::everyone
                                            : env->permission};
    return command::player_source{
        std::string{identity.name}, key, ladder,
        [env, connection = identity.connection](const command::message &text) {
            if (env->listener != nullptr) {
                env->listener->send_system_chat(connection, net_message(text));
            }
        },
        std::move(online)};
}

/// Fingerprint of the command source a tree is filtered for: the display name,
/// the vanilla ladder level (the fallback when no provider is active) and the
/// opaque identity key.
[[nodiscard]] auto subject_fingerprint(const command::source &source)
    -> std::uint64_t {
    std::uint64_t hash = core::hash::fnv1a_64(source.name());
    hash = core::hash::fnv1a_64_le(0xFFU, hash);
    hash = core::hash::fnv1a_64_le(
        static_cast<std::uint64_t>(source.permission()), hash);
    hash = core::hash::fnv1a_64_le(source.identity().key, hash);
    return hash;
}

/// First whitespace-delimited word of a command line, used to answer an
/// explicit permission denial for a command the tree hides from this source.
[[nodiscard]] auto first_word(std::string_view input) -> std::string_view {
    while (!input.empty() && input.front() == ' ') {
        input.remove_prefix(1);
    }
    const auto end{input.find(' ')};
    return input.substr(0, end);
}

/// Run one shared mod management command for the calling player and deliver
/// its lines and failure through the command feedback path.
[[nodiscard]] auto
execute_mods_command(const std::shared_ptr<command_environment> &environment,
                     command::context &context, std::vector<std::string> tokens)
    -> refrain::result<int> {
    if (environment->mods == nullptr) {
        context.fail(command_message(net::messages::command_service_unavailable,
                                     {"Mod management"}));
        return std::unexpected{refrain::make_error(
            refrain::error_code::unsupported, "mod management is unavailable")};
    }
    app::mod_management_actor actor{};
    actor.kind = app::mod_management_actor_kind::player;
    actor.name = std::string{context.source().name()};
    if (const auto uuid{environment->uuid_for(context.source().identity().key)};
        uuid.has_value()) {
        actor.uuid = *uuid;
    }
    std::vector<std::string_view> arguments{};
    arguments.reserve(tokens.size());
    for (const auto &token : tokens) {
        arguments.push_back(token);
    }
    const auto report{environment->mods->execute(arguments, actor)};
    for (const auto &line : report.lines) {
        context.reply(line);
    }
    if (!report.ok) {
        // `fail` already delivers the message through the source sink; the
        // returned value only marks the execution as failed, so the bridge does
        // not send the reason a second time.
        context.fail(report.error);
        return 1;
    }
    return 1;
}

} // namespace

void bind_permissions(std::shared_ptr<command_environment> environment,
                      const refrain_services_permissions_vtable &vtable,
                      void *self) {
    if (!environment || vtable.query == nullptr) {
        return;
    }
    const refrain::permissions::client client{vtable, self};
    command_environment *const raw{environment.get()};
    if (environment->permission_subscription != 0) {
        environment->hooks.unsubscribe(environment->permission_subscription);
        environment->permission_subscription = 0;
    }
    const auto decide =
        [raw, client](const refrain::services::hooks::permission_check &event)
        -> refrain::contracts::event_decision {
        // The subject and its strings must outlive the provider call: the ABI
        // borrows them, so the uuid is owned here rather than in the branch
        // that resolves it.
        std::string uuid_text{};
        refrain::permissions::subject who{};
        if (event.player == 0) {
            // The server console holds every node; the resolver answers that
            // itself, but building the subject here keeps the command module
            // free of the policy.
            who = refrain::permissions::subject::console();
        } else {
            const auto uuid{raw->uuid_for(event.source_key)};
            if (!uuid.has_value()) {
                // A source the bridge never saw join has no canonical profile
                // uuid, so the provider cannot identify it and the permission
                // is denied instead of falling back to the op-level ladder.
                return refrain::contracts::event_decision{
                    .decided = true,
                    .outcome = std::unexpected{refrain::make_error(
                        refrain::error_code::permission_denied,
                        "permission denied")}};
            }
            uuid_text = *uuid;
            who = refrain::permissions::subject::player(uuid_text, event.name,
                                                        event.op_level);
        }
        const auto is_player{event.player != 0};
        const auto player_world{is_player ? raw->world_for(event.source_key)
                                          : std::string{}};
        const auto player_gamemode{
            is_player ? raw->gamemode_name(event.source_key) : std::string{}};
        const refrain::permissions::context query_context{
            .world = player_world, .gamemode = player_gamemode, .extra = {}};
        switch (client.query(who, event.node, query_context)) {
        case refrain::permissions::permission_result::allowed:
            return refrain::contracts::event_decision{
                .decided = true, .outcome = refrain::status_ok()};
        case refrain::permissions::permission_result::denied:
            return refrain::contracts::event_decision{
                .decided = true,
                .outcome = std::unexpected{
                    refrain::make_error(refrain::error_code::permission_denied,
                                        "permission denied")}};
        case refrain::permissions::permission_result::not_handled:
            break;
        }
        return refrain::contracts::event_decision{.decided = false};
    };
    environment->permission_subscription =
        environment->hooks
            .subscribe<refrain::services::hooks::permission_check>(
                decide, refrain::core::events::event_priority::normal,
                "refrain:permissions", 0);
    environment->permission_query =
        [raw](const command::source &source,
              std::string_view node) -> command::permission_decision {
        refrain::services::hooks::permission_check event{};
        event.source_key = source.identity().key;
        event.player =
            source.identity().player ? std::uint8_t{1} : std::uint8_t{0};
        event.op_level = static_cast<std::uint32_t>(source.permission());
        event.name = source.name();
        event.node = node;
        auto decision{refrain::services::hooks::event_dispatch::decide(
            event, raw->hooks)};
        if (!decision) {
            return command::permission_decision::denied;
        }
        if (!decision->decided) {
            return command::permission_decision::not_handled;
        }
        return decision->outcome ? command::permission_decision::allowed
                                 : command::permission_decision::denied;
    };
    environment->permission_revision = [client] { return client.revision(); };
}

auto command_environment::join_state(std::uint64_t connection) const
    -> net::join_state {
    const std::lock_guard lock{mode_mutex};
    if (const auto found{modes.find(connection)}; found != modes.end()) {
        return net::join_state{.mode = found->second};
    }
    return net::join_state{.mode = default_mode};
}

auto command_environment::mode_of(std::uint64_t connection) const
    -> net::game_mode {
    return join_state(connection).mode;
}

void command_environment::remember_key(std::uint64_t key,
                                       std::uint64_t connection,
                                       std::string uuid, std::string name,
                                       std::string world_name) {
    const std::lock_guard lock{mode_mutex};
    key_to_connection[key] = connection;
    identity_uuids[key] = std::move(uuid);
    identity_names[key] = std::move(name);
    identity_worlds[key] = std::move(world_name);
}

auto command_environment::connection_for(std::uint64_t key) const
    -> std::optional<std::uint64_t> {
    const std::lock_guard lock{mode_mutex};
    if (const auto found{key_to_connection.find(key)};
        found != key_to_connection.end()) {
        return found->second;
    }
    return std::nullopt;
}

auto command_environment::uuid_for(std::uint64_t key) const
    -> std::optional<std::string> {
    const std::lock_guard lock{mode_mutex};
    if (const auto found{identity_uuids.find(key)};
        found != identity_uuids.end()) {
        return found->second;
    }
    return std::nullopt;
}

auto command_environment::world_for(std::uint64_t key) const -> std::string {
    const std::lock_guard lock{mode_mutex};
    if (const auto found{identity_worlds.find(key)};
        found != identity_worlds.end()) {
        return found->second;
    }
    return {};
}

auto command_environment::gamemode_name(std::uint64_t key) const
    -> std::string {
    const auto connection{connection_for(key)};
    if (!connection.has_value()) {
        return {};
    }
    switch (mode_of(*connection)) {
    case net::game_mode::survival:
        return "survival";
    case net::game_mode::creative:
        return "creative";
    case net::game_mode::adventure:
        return "adventure";
    case net::game_mode::spectator:
        return "spectator";
    }
    return "survival";
}

auto command_environment::find_online_player(std::string_view name_or_uuid)
    const -> std::optional<permissions_online_player> {
    if (name_or_uuid.empty()) {
        return std::nullopt;
    }
    const auto ascii_lower = [](char character) {
        return character >= 'A' && character <= 'Z'
                   ? static_cast<char>(character - 'A' + 'a')
                   : character;
    };
    const auto equals_ignoring_case = [&ascii_lower](std::string_view left,
                                                     std::string_view right) {
        if (left.size() != right.size()) {
            return false;
        }
        for (std::size_t index{0}; index < left.size(); ++index) {
            if (ascii_lower(left[index]) != ascii_lower(right[index])) {
                return false;
            }
        }
        return true;
    };
    struct joined_player {
        permissions_online_player value{};
        std::uint64_t connection{0};
    };
    // The identity maps remember every player the bridge has seen; only a
    // connection the listener still lists as in play counts as online.
    std::vector<joined_player> joined{};
    {
        const std::lock_guard lock{mode_mutex};
        joined.reserve(identity_names.size());
        for (const auto &[key, name] : identity_names) {
            joined_player player{};
            player.value.name = name;
            player.value.uuid = identity_uuids.at(key);
            if (const auto world_name{identity_worlds.find(key)};
                world_name != identity_worlds.end()) {
                player.value.world = world_name->second;
            }
            const auto connection{key_to_connection.find(key)};
            if (connection == key_to_connection.end()) {
                continue;
            }
            player.connection = connection->second;
            if (const auto mode{modes.find(player.connection)};
                mode != modes.end()) {
                switch (mode->second) {
                case net::game_mode::survival:
                    player.value.gamemode = "survival";
                    break;
                case net::game_mode::creative:
                    player.value.gamemode = "creative";
                    break;
                case net::game_mode::adventure:
                    player.value.gamemode = "adventure";
                    break;
                case net::game_mode::spectator:
                    player.value.gamemode = "spectator";
                    break;
                }
            }
            joined.push_back(std::move(player));
        }
    }
    std::vector<std::uint64_t> live{};
    if (listener != nullptr) {
        live = listener->active_connections();
    }
    for (const auto &player : joined) {
        if (listener != nullptr &&
            std::ranges::find(live, player.connection) == live.end()) {
            continue;
        }
        if (equals_ignoring_case(player.value.name, name_or_uuid) ||
            (!player.value.uuid.empty() &&
             equals_ignoring_case(player.value.uuid, name_or_uuid))) {
            return player.value;
        }
    }
    return std::nullopt;
}

auto command_environment::query_permission(const command::source &source,
                                           std::string_view node) const
    -> command::permission_decision {
    if (!permission_query) {
        return command::permission_decision::not_handled;
    }
    // With a provider active its answer is authoritative: an unhandled node
    // is denied rather than falling back to the declared op-level ladder.
    const auto decision{permission_query(source, node)};
    return decision == command::permission_decision::not_handled
               ? command::permission_decision::denied
               : decision;
}

namespace {

/// Declare the mod-administration permission on one command node. The `/mods`
/// tree is gated by `refrain.mods.admin`; without a permission provider the
/// fallback level defaults to everyone, hiding and denying the tree for every
/// player unless the embedding explicitly raises it. The console is always
/// allowed by its own source.
[[nodiscard]] auto gate_mod_node(command::node_ref node) -> command::node_ref {
    return node.require_node(app::mod_admin_permission, command::level::admin);
}

/// Register the in-game `/mods` tree. Every leaf hands its tokens to the
/// shared application service, so the console and the game report the same
/// lines and the same errors. Every node of the tree declares
/// `refrain.mods.admin`, so the tree snapshot, the completion list and the
/// execution path agree on who may use it; the bridge answers an explicit
/// denial when a player without the node types it.
void register_mod_commands(
    const std::shared_ptr<command_environment> &environment) {
    auto &dispatcher{environment->dispatcher};
    /// Attach an executor that runs `prefix [<argument>] [suffix...]` through
    /// the shared service. `argument` names a parser node the tokens take the
    /// value from; the argument entry stays visible on the node's children.
    const auto leaf = [environment](command::node_ref node,
                                    std::vector<std::string> prefix,
                                    std::string argument,
                                    std::vector<std::string> suffix = {}) {
        static_cast<void>(gate_mod_node(node));
        node.executes([environment, prefix = std::move(prefix),
                       argument = std::move(argument),
                       suffix = std::move(suffix)](
                          command::context &context) -> refrain::result<int> {
            auto tokens{prefix};
            if (!argument.empty()) {
                tokens.emplace_back(context.string(argument));
            }
            tokens.insert(tokens.end(), suffix.begin(), suffix.end());
            return execute_mods_command(environment, context,
                                        std::move(tokens));
        });
        return node;
    };

    auto mods{gate_mod_node(dispatcher.literal("mods"))};
    mods.executes(
        [environment](command::context &context) -> refrain::result<int> {
            return execute_mods_command(environment, context, {});
        });
    mods.then(leaf(dispatcher.literal("list"), {"list"}, {}));
    mods.then(leaf(dispatcher.literal("installed"), {"installed"}, {}));

    auto verify{gate_mod_node(dispatcher.literal("verify"))};
    verify.then(leaf(dispatcher.argument("package", command::word_arg()),
                     {"verify"}, "package"));
    mods.then(verify);

    auto install{gate_mod_node(dispatcher.literal("install"))};
    auto install_package{
        leaf(dispatcher.argument("package", command::word_arg()), {"install"},
             "package")};
    install_package.then(leaf(dispatcher.literal("confirm"), {"install"},
                              "package", {"confirm"}));
    install_package.then(leaf(dispatcher.literal("--dry-run"), {"install"},
                              "package", {"--dry-run"}));
    install.then(install_package);
    mods.then(install);

    auto uninstall{gate_mod_node(dispatcher.literal("uninstall"))};
    auto uninstall_id{leaf(dispatcher.argument("id", command::word_arg()),
                           {"uninstall"}, "id")};
    uninstall_id.then(
        leaf(dispatcher.literal("confirm"), {"uninstall"}, "id", {"confirm"}));
    uninstall_id.then(leaf(dispatcher.literal("--dry-run"), {"uninstall"}, "id",
                           {"--dry-run"}));
    uninstall.then(uninstall_id);
    mods.then(uninstall);

    auto reload{gate_mod_node(dispatcher.literal("reload"))};
    auto reload_id{
        leaf(dispatcher.argument("id", command::word_arg()), {"reload"}, "id")};
    reload_id.then(
        leaf(dispatcher.literal("--dry-run"), {"reload"}, "id", {"--dry-run"}));
    reload.then(reload_id);
    mods.then(reload);

    auto reload_data{gate_mod_node(dispatcher.literal("reload-data"))};
    auto reload_data_node{leaf(reload_data, {"reload-data"}, {})};
    reload_data_node.then(leaf(dispatcher.literal("--dry-run"), {"reload-data"},
                               {}, {"--dry-run"}));
    mods.then(reload_data_node);

    auto trust{gate_mod_node(dispatcher.literal("trust"))};
    trust.executes(
        [environment](command::context &context) -> refrain::result<int> {
            return execute_mods_command(environment, context, {"trust"});
        });
    trust.then(leaf(dispatcher.literal("list"), {"trust", "list"}, {}));
    auto pin{gate_mod_node(dispatcher.literal("pin"))};
    auto pin_id{leaf(dispatcher.argument("id", command::word_arg()),
                     {"trust", "pin"}, "id")};
    pin_id.then(leaf(dispatcher.literal("confirm"), {"trust", "pin"}, "id",
                     {"confirm"}));
    pin_id.then(leaf(dispatcher.literal("--dry-run"), {"trust", "pin"}, "id",
                     {"--dry-run"}));
    pin.then(pin_id);
    trust.then(pin);
    auto clear{gate_mod_node(dispatcher.literal("clear"))};
    auto clear_id{leaf(dispatcher.argument("id", command::word_arg()),
                       {"trust", "clear"}, "id")};
    clear_id.then(leaf(dispatcher.literal("confirm"), {"trust", "clear"}, "id",
                       {"confirm"}));
    clear_id.then(leaf(dispatcher.literal("--dry-run"), {"trust", "clear"},
                       "id", {"--dry-run"}));
    clear.then(clear_id);
    trust.then(clear);
    mods.then(trust);
}

/// Word parser for the subject of a `/permissions` command. It accepts the
/// same single word a player-name argument accepts and completes it with the
/// console and the online player names, the two subjects an operator normally
/// names.
class subject_argument final : public command::argument_parser {
  public:
    [[nodiscard]] auto descriptor() const
        -> command::parser_descriptor override {
        command::parser_descriptor descriptor{};
        descriptor.kind = command::parser_kind::string;
        descriptor.string = command::string_mode::single_word;
        return descriptor;
    }

    [[nodiscard]] auto parse(command::reader &input) const
        -> command::parse_result override {
        const auto word{input.read_word()};
        if (word.empty()) {
            return std::unexpected{
                command::make_argument_error("expected a subject", 0)};
        }
        return command::argument_value{word};
    }

    void suggest(std::string_view remaining, const command::source &src,
                 command::suggestion_builder &out) const override {
        static_cast<void>(remaining);
        out.add("console", "the server console holds every node");
        for (const auto &name : src.online_players()) {
            out.add(name);
        }
    }
};

/// Register the `/permissions` tree. Every leaf is gated by
/// `refrain.permissions.admin`; its declared fallback is the admin level, so a
/// composition without the permission service hides and denies every leaf for
/// players at the default everyone fallback, and only the console or an
/// explicit embedding override can reach it.
void register_permissions_commands_impl(
    const std::shared_ptr<command_environment> &environment) {
    auto &dispatcher{environment->dispatcher};
    const auto gate = [](command::node_ref node) {
        return node.require_node("refrain.permissions.admin",
                                 command::level::admin);
    };
    const auto run =
        [environment](
            command::context &context,
            std::vector<std::string_view> tokens) -> refrain::result<int> {
        permissions_actor actor{};
        const auto &identity{context.source().identity()};
        if (identity.player) {
            actor.kind = permissions_actor_kind::player;
            if (const auto uuid{environment->uuid_for(identity.key)};
                uuid.has_value()) {
                actor.uuid = *uuid;
            }
        }
        actor.name = std::string{context.source().name()};
        const auto report{execute_permissions_command(environment->permissions,
                                                      tokens, actor)};
        for (const auto &line : report.lines) {
            context.reply(line);
        }
        if (!report.ok) {
            // `fail` already delivers the message through the source sink; the
            // returned value only marks the execution as failed, so the bridge
            // does not send the reason a second time.
            context.fail(report.error);
        }
        return 1;
    };
    const auto leaf = [&run](command::node_ref node,
                             std::string_view subcommand) -> command::node_ref {
        return node.executes(
            [run,
             subcommand](command::context &context) -> refrain::result<int> {
                return run(context, {subcommand});
            });
    };
    auto permissions{gate(dispatcher.literal("permissions"))};
    permissions.executes(
        [run](command::context &context) -> refrain::result<int> {
            return run(context, {});
        });
    for (const auto subcommand : {"check", "grant", "revoke"}) {
        auto node{gate(dispatcher.literal(subcommand))};
        auto subject{dispatcher.argument("subject", subject_argument{})};
        auto target{dispatcher.argument("node", command::word_arg())};
        if (std::string_view{subcommand} == "check") {
            target.executes([run, subcommand](command::context &context)
                                -> refrain::result<int> {
                return run(context, {subcommand, context.string("subject"),
                                     context.string("node")});
            });
            auto op_level{
                dispatcher.argument("op-level", command::integer_arg(0, 4))};
            op_level.executes([run, subcommand](command::context &context)
                                  -> refrain::result<int> {
                const auto level{std::to_string(context.integer("op-level"))};
                return run(context, {subcommand, context.string("subject"),
                                     context.string("node"), level});
            });
            target.then(op_level);
        } else {
            target.executes([run, subcommand](command::context &context)
                                -> refrain::result<int> {
                return run(context, {subcommand, context.string("subject"),
                                     context.string("node")});
            });
        }
        subject.then(target);
        node.then(subject);
        permissions.then(node);
    }
    permissions.then(leaf(gate(dispatcher.literal("groups")), "groups"));
    permissions.then(leaf(gate(dispatcher.literal("reload")), "reload"));
}

} // namespace

void register_permissions_commands(
    std::shared_ptr<command_environment> environment) {
    if (!environment) {
        return;
    }
    register_permissions_commands_impl(environment);
}

void register_runtime_commands(
    std::shared_ptr<command_environment> environment) {
    if (!environment) {
        return;
    }
    auto &dispatcher{environment->dispatcher};

    auto help{dispatcher.literal("help").require_node("refrain.command.help")};
    help.executes([](command::context &context) -> refrain::result<int> {
        context.reply(command_message(net::messages::command_help));
        return 1;
    });

    auto list{dispatcher.literal("list").require_node("refrain.command.list")};
    list.executes([environment](
                      command::context &context) -> refrain::result<int> {
        std::vector<std::string> names{};
        if (environment->listener != nullptr) {
            for (const auto &player : environment->listener->player_names()) {
                names.push_back(player.name);
            }
        }
        std::string roster{};
        for (std::size_t index{0}; index < names.size(); ++index) {
            if (index != 0) {
                roster += ", ";
            }
            roster += names[index];
        }
        // The count and the roster are arguments: a client localizes the
        // sentence around them, and the names stay as the players wrote them.
        context.reply(command_message(
            net::messages::command_list,
            {static_cast<std::int64_t>(names.size()), std::move(roster)}));
        return static_cast<int>(names.size());
    });

    auto say{dispatcher.literal("say").require_node("refrain.command.say",
                                                    command::level::gamemode)};
    auto message{dispatcher.argument("message", command::greedy_arg())};
    message.executes(
        [environment](command::context &context) -> refrain::result<int> {
            const auto text{context.string("message")};
            if (environment->listener != nullptr) {
                const auto announcement{net::make_message(
                    net::messages::chat_announcement,
                    {net::sanitize_component_text(context.source().name()),
                     net::sanitize_component_text(text)})};
                if (announcement) {
                    environment->listener->broadcast_system_chat(*announcement);
                }
            }
            return 1;
        });
    say.then(message);

    auto gamemode{dispatcher.literal("gamemode")
                      .require_node("refrain.command.gamemode",
                                    command::level::gamemode)};
    auto mode_argument{dispatcher.argument("mode", command::gamemode_arg())};
    mode_argument.executes(
        [environment](command::context &context) -> refrain::result<int> {
            const auto mode{context.gamemode("mode")};
            if (!mode.has_value()) {
                context.fail(command_message(net::messages::gamemode_invalid,
                                             {raw_token(context, "mode")}));
                return std::unexpected{make_error(error_code::invalid_argument,
                                                  "unknown game mode")};
            }
            const auto connection{
                environment->connection_for(context.source().identity().key)};
            if (!connection) {
                context.fail(
                    command_message(net::messages::command_player_not_in_play));
                return std::unexpected{
                    make_error(error_code::not_found, "player not found")};
            }
            // The simulation owns the game-mode rules; the network push only
            // tells the client what changed. Applying both in the same command
            // keeps damage, flight and collision rules effective on the next
            // tick.
            if (environment->world != nullptr) {
                if (auto changed{environment->world->set_player_game_mode(
                        *connection, static_cast<std::uint32_t>(
                                         static_cast<std::uint8_t>(*mode)))};
                    !changed) {
                    context.fail(command_message(
                        net::messages::gamemode_failed,
                        {std::string{changed.error().message}}));
                    return std::unexpected{changed.error()};
                }
            }
            {
                const std::lock_guard lock{environment->mode_mutex};
                environment->modes[*connection] = to_net_mode(*mode);
            }
            if (environment->listener != nullptr) {
                environment->listener->set_player_game_mode(*connection,
                                                            to_net_mode(*mode));
            }
            context.reply(
                command_message(net::messages::gamemode_success_self,
                                {std::string{command::to_string(*mode)}}));
            return 1;
        });
    gamemode.then(mode_argument);

    auto default_gamemode{dispatcher.literal("defaultgamemode")
                              .require_node("refrain.command.defaultgamemode",
                                            command::level::gamemode)};
    auto default_argument{dispatcher.argument("mode", command::gamemode_arg())};
    default_argument.executes(
        [environment](command::context &context) -> refrain::result<int> {
            const auto mode{context.gamemode("mode")};
            if (!mode.has_value()) {
                context.fail(command_message(net::messages::gamemode_invalid,
                                             {raw_token(context, "mode")}));
                return std::unexpected{make_error(error_code::invalid_argument,
                                                  "unknown game mode")};
            }
            if (environment->world == nullptr) {
                context.fail(command_message(net::messages::command_no_world));
                return std::unexpected{
                    make_error(error_code::not_found, "no world")};
            }
            auto settings{environment->world->read_gameplay()};
            if (!settings) {
                context.fail(command_message(
                    net::messages::command_settings_unreadable));
                return std::unexpected{std::move(settings.error())};
            }
            settings->game_mode =
                static_cast<std::int32_t>(static_cast<std::uint8_t>(*mode));
            if (auto written{environment->world->write_gameplay(*settings)};
                !written) {
                context.fail(
                    command_message(net::messages::command_settings_unwritable,
                                    {"default game mode"}));
                return std::unexpected{std::move(written.error())};
            }
            {
                const std::lock_guard lock{environment->mode_mutex};
                environment->default_mode = to_net_mode(*mode);
            }
            context.reply(
                command_message(net::messages::default_gamemode_success,
                                {std::string{command::to_string(*mode)}}));
            return 1;
        });
    default_gamemode.then(default_argument);

    auto difficulty{dispatcher.literal("difficulty")
                        .require_node("refrain.command.difficulty",
                                      command::level::gamemode)};
    auto difficulty_argument{
        dispatcher.argument("level", command::integer_arg(0, 3))};
    difficulty_argument.executes([environment](command::context &context)
                                     -> refrain::result<int> {
        if (environment->world == nullptr) {
            context.fail(command_message(net::messages::command_no_world));
            return std::unexpected{
                make_error(error_code::not_found, "no world")};
        }
        auto settings{environment->world->read_gameplay()};
        if (!settings) {
            context.fail(
                command_message(net::messages::command_settings_unreadable));
            return std::unexpected{std::move(settings.error())};
        }
        settings->difficulty =
            static_cast<std::int32_t>(context.integer("level"));
        if (auto written{environment->world->write_gameplay(*settings)};
            !written) {
            context.fail(command_message(
                net::messages::command_settings_unwritable, {"difficulty"}));
            return std::unexpected{std::move(written.error())};
        }
        if (environment->listener != nullptr) {
            environment->listener->set_difficulty(
                static_cast<std::uint32_t>(settings->difficulty),
                settings->difficulty_locked);
        }
        context.reply(command_message(net::messages::difficulty_success,
                                      {difficulty_name(settings->difficulty)}));
        return 1;
    });
    difficulty.then(difficulty_argument);

    auto hardcore{
        dispatcher.literal("hardcore")
            .require_node("refrain.command.hardcore", command::level::admin)};
    auto hardcore_argument{dispatcher.argument("enabled", command::bool_arg())};
    hardcore_argument.executes(
        [environment](command::context &context) -> refrain::result<int> {
            if (environment->world == nullptr) {
                context.fail(command_message(net::messages::command_no_world));
                return std::unexpected{
                    make_error(error_code::not_found, "no world")};
            }
            auto settings{environment->world->read_gameplay()};
            if (!settings) {
                context.fail(command_message(
                    net::messages::command_settings_unreadable));
                return std::unexpected{std::move(settings.error())};
            }
            settings->hardcore = context.boolean("enabled");
            if (auto written{environment->world->write_gameplay(*settings)};
                !written) {
                context.fail(command_message(
                    net::messages::command_settings_unwritable, {"hardcore"}));
                return std::unexpected{std::move(written.error())};
            }
            if (environment->listener != nullptr) {
                environment->listener->set_hardcore(settings->hardcore);
            }
            context.reply(command_message(
                settings->hardcore ? net::messages::hardcore_enabled
                                   : net::messages::hardcore_disabled));
            return 1;
        });
    hardcore.then(hardcore_argument);

    // /time: the daylight clock of the overworld. `set` accepts absolute
    // ticks and the reference's named times; `add`, `pause` and `resume`
    // mirror the reference's clock controls. The command is deliberately
    // unqualified: only the overworld clock is modelled.
    const auto publish_clock = [environment] {
        if (environment->listener == nullptr || environment->world == nullptr) {
            return;
        }
        auto state{environment->world->read_clock()};
        if (!state) {
            return;
        }
        const auto &snapshot{state->clock};
        const auto &weather{state->weather};
        environment->listener->set_world_state(net::world_state_snapshot{
            .game_time = snapshot.game_time,
            .clock_total_ticks = snapshot.total_ticks,
            .clock_partial_tick = snapshot.partial_tick,
            .clock_rate = snapshot.paused ? 0.0F : snapshot.rate,
            .raining = weather.raining,
            .rain_level = weather.rain_level,
            .thunder_level = weather.thunder_level,
        });
        environment->listener->broadcast_world_time();
    };
    const auto read_clock =
        [environment](
            command::context &context,
            std::string_view operation) -> std::optional<clock_projection> {
        if (environment->world == nullptr) {
            context.fail(command_message(net::messages::command_no_world));
            return std::nullopt;
        }
        auto state{environment->world->read_clock()};
        if (!state) {
            context.fail(command_message(
                net::messages::command_action_failed,
                {std::string{operation}, std::string{state.error().message}}));
            return std::nullopt;
        }
        return *state;
    };

    auto time{dispatcher.literal("time").require_node(
        "refrain.command.time", command::level::gamemode)};
    time.then(dispatcher.literal("query").executes(
        [read_clock](command::context &context) -> refrain::result<int> {
            const auto state{read_clock(context, "read")};
            if (!state) {
                return std::unexpected{make_error(
                    error_code::not_found, "world clock is unavailable")};
            }
            context.reply(command_message(
                net::messages::clock_query,
                {static_cast<std::int64_t>(state->clock.game_time),
                 static_cast<std::int64_t>(state->clock.total_ticks)}));
            return static_cast<int>(state->clock.total_ticks % 2147483647LL);
        }));
    auto time_set{dispatcher.literal("set")};
    // The clock's day markers are named arguments of the same parser that
    // accepts a tick count with the reference's `d`/`s`/`t` suffixes, so
    // `/time set day` and `/time set 1000` stay one executable node.
    auto time_set_argument{dispatcher.argument(
        "time", command::time_arg(0, command::world_time_markers()))};
    time_set_argument.executes(
        [environment,
         publish_clock](command::context &context) -> refrain::result<int> {
            if (environment->world == nullptr) {
                context.fail(command_message(net::messages::command_no_world));
                return std::unexpected{
                    make_error(error_code::not_found, "world is unavailable")};
            }
            const auto ticks{context.integer("time")};
            if (auto changed{environment->world->set_clock_ticks(ticks)};
                !changed) {
                context.fail(command_message(
                    net::messages::command_action_failed,
                    {"set", std::string{changed.error().message}}));
                return std::unexpected{make_error(
                    error_code::not_found, "world clock is unavailable")};
            }
            publish_clock();
            context.reply(command_message(net::messages::clock_set,
                                          {static_cast<std::int64_t>(ticks)}));
            return static_cast<int>(ticks % 2147483647LL);
        });
    time_set.then(time_set_argument);
    auto time_add{dispatcher.literal("add")};
    auto time_add_argument{dispatcher.argument(
        "time", command::time_arg(std::numeric_limits<std::int32_t>::min()))};
    time_add_argument.executes(
        [environment, publish_clock,
         read_clock](command::context &context) -> refrain::result<int> {
            if (environment->world == nullptr) {
                context.fail(command_message(net::messages::command_no_world));
                return std::unexpected{
                    make_error(error_code::not_found, "world is unavailable")};
            }
            if (auto changed{environment->world->add_clock_ticks(
                    context.integer("time"))};
                !changed) {
                context.fail(command_message(
                    net::messages::command_action_failed,
                    {"advance", std::string{changed.error().message}}));
                return std::unexpected{make_error(
                    error_code::not_found, "world clock is unavailable")};
            }
            publish_clock();
            const auto state{read_clock(context, "read")};
            if (!state) {
                return std::unexpected{make_error(
                    error_code::not_found, "world clock is unavailable")};
            }
            context.reply(command_message(
                net::messages::clock_set,
                {static_cast<std::int64_t>(state->clock.total_ticks)}));
            return static_cast<int>(state->clock.total_ticks % 2147483647LL);
        });
    time_add.then(time_add_argument);
    time.then(time_set);
    time.then(time_add);
    time.then(dispatcher.literal("pause").executes(
        [environment,
         publish_clock](command::context &context) -> refrain::result<int> {
            if (environment->world == nullptr) {
                context.fail(command_message(net::messages::command_no_world));
                return std::unexpected{
                    make_error(error_code::not_found, "world is unavailable")};
            }
            if (auto changed{environment->world->set_clock_paused(true)};
                !changed) {
                context.fail(command_message(
                    net::messages::command_action_failed,
                    {"pause", std::string{changed.error().message}}));
                return std::unexpected{make_error(
                    error_code::not_found, "world clock is unavailable")};
            }
            publish_clock();
            context.reply(command_message(net::messages::clock_paused));
            return 1;
        }));
    time.then(dispatcher.literal("resume").executes(
        [environment,
         publish_clock](command::context &context) -> refrain::result<int> {
            if (environment->world == nullptr) {
                context.fail(command_message(net::messages::command_no_world));
                return std::unexpected{
                    make_error(error_code::not_found, "world is unavailable")};
            }
            if (auto changed{environment->world->set_clock_paused(false)};
                !changed) {
                context.fail(command_message(
                    net::messages::command_action_failed,
                    {"resume", std::string{changed.error().message}}));
                return std::unexpected{make_error(
                    error_code::not_found, "world clock is unavailable")};
            }
            publish_clock();
            context.reply(command_message(net::messages::clock_resumed));
            return 1;
        }));

    // /weather: switch the level weather with the reference's timers.
    auto weather{dispatcher.literal("weather").require_node(
        "refrain.command.weather", command::level::gamemode)};
    const auto set_weather =
        [environment](command::context &context, bool raining,
                      bool thundering) -> refrain::result<int> {
        if (environment->world == nullptr) {
            context.fail(command_message(net::messages::command_no_world));
            return std::unexpected{
                make_error(error_code::not_found, "world is unavailable")};
        }
        std::int32_t duration{6000};
        if (context.has("duration")) {
            duration = static_cast<std::int32_t>(context.integer("duration"));
        }
        duration = std::max<std::int32_t>(duration, 1);
        refrain::status changed{};
        if (raining && thundering) {
            changed = environment->world->set_weather(true, true, 0, duration,
                                                      duration);
        } else if (raining) {
            changed =
                environment->world->set_weather(true, false, 0, duration, 0);
        } else {
            changed =
                environment->world->set_weather(false, false, duration, 0, 0);
        }
        if (!changed) {
            context.fail(command_message(
                net::messages::command_action_failed,
                {"set the weather", std::string{changed.error().message}}));
            return std::unexpected{
                make_error(error_code::not_found, "weather is unavailable")};
        }
        if (environment->listener != nullptr) {
            auto state{environment->world->read_clock()};
            if (state) {
                environment->listener->broadcast_game_event(raining ? 1 : 2,
                                                            0.0F);
                environment->listener->broadcast_game_event(
                    7, state->weather.rain_level);
                environment->listener->broadcast_game_event(
                    8, state->weather.thunder_level);
            }
        }
        context.reply(command_message(net::messages::weather_set,
                                      {weather_name(raining, thundering)}));
        return 1;
    };
    for (const auto &[name, raining, thundering] :
         std::array<std::tuple<std::string_view, bool, bool>, 3>{{
             {"clear", false, false},
             {"rain", true, false},
             {"thunder", true, true},
         }}) {
        auto node{dispatcher.literal(name)};
        node.executes([set_weather, raining, thundering](
                          command::context &context) -> refrain::result<int> {
            return set_weather(context, raining, thundering);
        });
        auto duration{dispatcher.argument(
            "duration", command::integer_arg(1, std::nullopt))};
        duration.executes(
            [set_weather, raining,
             thundering](command::context &context) -> refrain::result<int> {
                return set_weather(context, raining, thundering);
            });
        node.then(duration);
        weather.then(node);
    }

    register_world_commands(environment);
    register_mod_commands(environment);
    register_permissions_commands_impl(environment);
}

auto make_command_bridge(std::shared_ptr<command_environment> environment)
    -> net::command_bridge {
    if (!environment) {
        return {};
    }
    register_runtime_commands(environment);

    // Install the injected permission filter after registration, so every
    // node that declares a node is also checked by it. Without a provider the
    // filter stays unset and each node's declared fallback level is compared
    // against the source ladder.
    if (environment->permission_query) {
        // The dispatcher lives inside the environment, so the filter borrows
        // the environment instead of owning it: a captured `shared_ptr` here
        // would make the two keep each other alive.
        command_environment *const raw{environment.get()};
        environment->dispatcher.set_permission_filter(
            [raw](const command::source &source,
                  const command::node_permission &permission) {
                return raw->query_permission(source, permission.node);
            });
    }

    net::command_bridge bridge{};
    bridge.tree = [environment](const net::player_identity &identity) {
        auto source{make_source(environment, identity)};
        // A tree is filtered by permission, so the cache key is the player
        // identity plus both revisions that can change the answer: a
        // dispatcher registration and a permission policy revision. Two
        // players must never share a snapshot built for another permission,
        // and a policy change must not reuse a tree built from the old one.
        const command_environment::tree_cache_key key{
            .dispatcher_revision = environment->dispatcher.revision(),
            .permission_revision = environment->permission_revision
                                       ? environment->permission_revision()
                                       : 0U,
            .subject = subject_fingerprint(source),
        };
        {
            const std::lock_guard lock{environment->tree_cache_mutex};
            if (environment->tree_cache_dispatcher_revision !=
                    key.dispatcher_revision ||
                environment->tree_cache_permission_revision !=
                    key.permission_revision) {
                environment->tree_cache.clear();
                environment->tree_cache_dispatcher_revision =
                    key.dispatcher_revision;
                environment->tree_cache_permission_revision =
                    key.permission_revision;
            }
            if (const auto found{environment->tree_cache.find(key)};
                found != environment->tree_cache.end()) {
                return found->second;
            }
        }
        auto tree{environment->dispatcher.tree(source)};
        auto wire{
            std::make_shared<const net::command_tree>(to_wire_tree(*tree))};
        {
            const std::lock_guard lock{environment->tree_cache_mutex};
            environment->tree_cache[key] = wire;
        }
        return wire;
    };
    bridge.execute = [environment](const net::player_identity &identity,
                                   std::string_view input) {
        const auto run = [environment, &identity](
                             std::string_view line) -> net::command_feedback {
            auto source{make_source(environment, identity)};
            auto result{environment->dispatcher.execute(line, source)};
            if (!result) {
                // A command hidden by the permission filter answers with the
                // node the subject is missing instead of a generic parse
                // error, so a player learns why a command does not work for
                // them.
                const auto command_name{first_word(line)};
                const auto permission{
                    environment->dispatcher.permission_of(command_name)};
                if (!permission.node.empty()) {
                    const auto decision{
                        environment->query_permission(source, permission.node)};
                    // A provider is authoritative, including its unhandled
                    // answer. Only an environment without a provider falls
                    // back to the node's declared op-level ladder.
                    const auto denied{
                        decision == command::permission_decision::denied ||
                        (!environment->permission_query &&
                         !source.has_permission(permission.fallback))};
                    if (denied) {
                        const auto denial{net::make_message(
                            net::messages::command_permission_denied,
                            {std::string{command_name},
                             std::string{permission.node}})};
                        return net::command_feedback{
                            .handled = true,
                            .success = false,
                            .message =
                                denial
                                    ? *denial
                                    : net::static_message(
                                          net::messages::command_unavailable),
                        };
                    }
                }
                // A parse failure carries the parser's own text, which is a
                // value from another layer rather than a message this server
                // defines, so it travels as final text: the player sees where
                // the line stopped parsing and the reason is not invented here.
                return net::command_feedback{
                    .handled = true,
                    .success = false,
                    .message = net_message(
                        command::message::literal(result.error().message)),
                };
            }
            return net::command_feedback{
                .handled = true,
                .success = result->success,
                .message = {},
            };
        };
        refrain::services::hooks::command_intercept event{};
        event.connection = identity.connection;
        event.command = input;
        net::command_feedback feedback{};
        // The interception hook carries a plain string, so the hook sees the
        // rendered English of the message. A hook that leaves it untouched
        // keeps the structured message on the wire; a hook that rewrites it
        // supplies text of its own, which becomes a literal message because it
        // is not a key this server defined.
        std::string rendered{};
        const auto terminal = [&]() -> refrain::status {
            feedback = run(event.command);
            event.handled =
                feedback.handled ? std::uint8_t{1} : std::uint8_t{0};
            event.success =
                feedback.success ? std::uint8_t{1} : std::uint8_t{0};
            rendered = net::render_english(feedback.message)
                           .value_or(feedback.message.fallback);
            event.message = rendered;
            return refrain::status_ok();
        };
        auto dispatched{refrain::services::hooks::event_dispatch::around(
            event, environment->hooks, terminal)};
        if (!dispatched) {
            return net::command_feedback{
                .handled = true,
                .success = false,
                .message = net_message(
                    command::message::literal(dispatched.error().message)),
            };
        }
        feedback.handled = event.handled != 0;
        feedback.success = event.success != 0;
        if (event.message.empty()) {
            // A listener cleared the feedback: send nothing rather than an
            // empty message a client would show as a blank line.
            feedback.message = net::player_message{};
        } else if (std::string_view{event.message} != rendered) {
            // A listener replaced it with text of its own, which is final
            // content rather than a key this server defined. Clamping keeps a
            // replacement the component codec cannot carry deliverable, so a
            // listener cannot make the command answer with nothing.
            auto replaced{
                net::literal_message(net::clamp_component_text(event.message))};
            feedback.message = replaced ? *replaced : net::player_message{};
        }
        return feedback;
    };
    bridge.suggest = [environment](const net::player_identity &identity,
                                   std::string_view input,
                                   std::int32_t cursor) {
        auto source{make_source(environment, identity)};
        auto result{environment->dispatcher.suggest(
            input, static_cast<std::size_t>(std::max(cursor, 0)), source)};
        net::suggestion_result out{};
        out.start = static_cast<std::int32_t>(result.start);
        out.length = static_cast<std::int32_t>(result.end - result.start);
        out.entries.reserve(result.entries.size());
        for (const auto &entry : result.entries) {
            out.entries.push_back(
                {.text = entry.text, .tooltip = entry.tooltip});
        }
        return out;
    };
    bridge.revision = [environment] {
        // The network layer compares this value to decide whether a cached
        // encoded tree is still current, so both revisions that filter a tree
        // contribute to it.
        const auto policy_revision{environment->permission_revision
                                       ? environment->permission_revision()
                                       : 0U};
        return environment->dispatcher.revision() * 1'000'003ULL +
               policy_revision;
    };
    return bridge;
}

} // namespace refrain::server
