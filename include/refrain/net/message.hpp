// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/net/wire.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace refrain::net {

// Translatable player-facing messages.
//
// A server-originated message a player reads is built here as a text component
// with a stable message key, a fixed English fallback, and dynamic arguments
// kept separate from the template. The client localizes the key; the fallback
// keeps the message readable on a client whose language data lacks the key, and
// the arguments carry values the server cannot know in any language: player
// names, counts, coordinates. Text a player wrote is never translated; it
// travels as a dynamic argument, unchanged.
//
// The server never formats a language template for a client and never reads a
// per-player language table, so one message is the same bytes for every
// recipient and localization cannot influence simulation state, state hashes,
// save formats or packet emission order. English rendering exists only where
// the server itself has to show or record the text: the console, a log line
// naming a message, and bot or test inspection.
//
// A translation key is a dotted string, not a resource location. Three
// conventions apply:
// - a vanilla key such as `multiplayer.disconnect.duplicate_login` is used only
//   with the vanilla template and argument order, so a vanilla client resolves
//   the message to the sentence it would show from a vanilla server. Every key
//   and template this server originates is collected in `messages` below.
// - `refrain.*` is the first-party namespace for messages this server defines.
// - `<mod_id>.*` is a mod's own namespace, where `<mod_id>` is the mod-manifest
//   identifier. A mod builds those keys from its own id at runtime; no literal
//   mod-namespaced key belongs to the server.
// A key that does not follow the dotted grammar fails validation, so a
// client-supplied or unvalidated string cannot become a message key. Which
// namespace a message actually uses is fixed by the reviewed entries in
// `messages` below rather than checked by a rule, because the vanilla table
// mixes lowercase and camel-case first segments.

/// Maximum message key length. The longest key in the shipped vanilla
/// translation table fits comfortably; the bound stops an unvalidated key from
/// growing every component that carries it.
inline constexpr std::size_t max_message_key_bytes = 128U;

/// Maximum bytes of one fallback template.
inline constexpr std::size_t max_message_fallback_bytes = 2'048U;

/// Maximum number of arguments attached to one message.
inline constexpr std::size_t max_message_arguments = 64U;

/// Maximum UTF-16 code units of one string argument, matching the component
/// codec's limit for a nested string.
inline constexpr std::size_t max_message_argument_chars = 32'767U;

/// Maximum bytes `render_english` and `component_to_json` may produce before
/// reporting the component as too large to flatten. Kept below the packet
/// string ceiling so a rendered message always fits one string field.
inline constexpr std::size_t max_rendered_message_bytes = 65'536U;

// Reviewed messages: each entry pairs one translation key with the English
// fallback template that belongs to it, in the argument order the key implies.
//
// A vanilla key appears here only with the vanilla template, so a client
// holding the vanilla language table renders the same sentence a vanilla server
// produces. `refrain.*` entries name messages this server defines; a mod never
// uses them. Call sites reference these constants rather than spelling a key
// out, so a key and its template cannot drift apart and the whole player-facing
// surface is auditable from one table.
struct known_message {
    std::string_view key;
    std::string_view fallback;
};

namespace messages {

/// Login and connection failures reported to the client.
inline constexpr known_message login_invalid_username{
    .key = "refrain.login.invalid_username", .fallback = "Invalid username"};
inline constexpr known_message login_entropy_unavailable{
    .key = "refrain.login.entropy_unavailable",
    .fallback = "Server entropy is unavailable"};
inline constexpr known_message login_authentication_unavailable{
    .key = "refrain.login.authentication_unavailable",
    .fallback = "Authentication is unavailable"};
inline constexpr known_message login_encryption_unavailable{
    .key = "refrain.login.encryption_unavailable",
    .fallback = "Server encryption is unavailable"};
inline constexpr known_message login_verification_in_progress{
    .key = "refrain.login.verification_in_progress",
    .fallback = "Login verification is already in progress"};
inline constexpr known_message login_rate_limited{
    .key = "refrain.login.rate_limited",
    .fallback = "Too many login attempts from your address"};
inline constexpr known_message login_verify_backlog{
    .key = "refrain.login.verify_backlog",
    .fallback = "Too many logins are being verified"};
inline constexpr known_message login_connection_backlog{
    .key = "refrain.login.connection_backlog",
    .fallback = "Too many pending connection operations"};
/// The session server rejected the profile. Vanilla key.
inline constexpr known_message disconnect_unverified_username{
    .key = "multiplayer.disconnect.unverified_username",
    .fallback = "Failed to verify username!"};
/// A protocol failure, deliberately without detail so the reason a client sees
/// cannot tell which encryption check failed. The English text is the one this
/// server has always sent; the vanilla key would name a different condition.
inline constexpr known_message login_protocol_error{
    .key = "refrain.login.protocol_error", .fallback = "Protocol error"};
/// Another session took this profile. Vanilla key.
inline constexpr known_message disconnect_duplicate_login{
    .key = "multiplayer.disconnect.duplicate_login",
    .fallback = "You logged in from another location"};
/// The configured player limit is already occupied. Vanilla key.
inline constexpr known_message disconnect_server_full{
    .key = "multiplayer.disconnect.server_full",
    .fallback = "The server is full!"};
/// An out-of-bounds movement report. Vanilla key.
inline constexpr known_message disconnect_invalid_movement{
    .key = "multiplayer.disconnect.invalid_player_movement",
    .fallback = "Invalid move player packet received"};
/// A client declined a required resource pack, so it cannot render the world
/// this server delivers. The reference server disconnects on exactly this
/// condition. Vanilla key.
inline constexpr known_message disconnect_required_resource_pack{
    .key = "multiplayer.requiredTexturePrompt.disconnect",
    .fallback = "Server requires a resource pack you cannot access"};
/// A reason with no content of its own, used when a reason cannot be encoded.
/// Vanilla key.
/// The handshake named a protocol version this server does not speak. No
/// vanilla key fits: the vanilla incompatible-client keys interpolate a version
/// *name*, which this server does not have at handshake time.
inline constexpr known_message disconnect_protocol_mismatch{
    .key = "refrain.login.protocol_mismatch",
    .fallback = "Incompatible client: unsupported protocol version"};

/// Chat and announcement lines. Vanilla keys; the argument order is the
/// client's.
inline constexpr known_message chat_text{.key = "chat.type.text",
                                         .fallback = "<%s> %s"};
inline constexpr known_message chat_announcement{
    .key = "chat.type.announcement", .fallback = "[%s] %s"};
inline constexpr known_message message_incoming{
    .key = "commands.message.display.incoming",
    .fallback = "%s whispers to you: %s"};
inline constexpr known_message message_outgoing{
    .key = "commands.message.display.outgoing",
    .fallback = "You whisper to %s: %s"};

/// Death messages. Vanilla passes the victim first and the killer second, and a
/// client renders a name argument in the recipient's language.
inline constexpr known_message death_fall{
    .key = "death.attack.fall", .fallback = "%1$s hit the ground too hard"};
inline constexpr known_message death_drown{.key = "death.attack.drown",
                                           .fallback = "%1$s drowned"};
inline constexpr known_message death_starve{
    .key = "death.attack.starve", .fallback = "%1$s starved to death"};
inline constexpr known_message death_out_of_world{
    .key = "death.attack.outOfWorld", .fallback = "%1$s fell out of the world"};
inline constexpr known_message death_in_wall{
    .key = "death.attack.inWall", .fallback = "%1$s suffocated in a wall"};
inline constexpr known_message death_slayer{
    .key = "death.attack.player", .fallback = "%1$s was slain by %2$s"};
/// Killed by a mob. Vanilla keeps a separate key from the player-slayer one
/// even where the English text matches, because the two sentences differ in
/// some languages.
inline constexpr known_message death_mob{.key = "death.attack.mob",
                                         .fallback = "%1$s was slain by %2$s"};
inline constexpr known_message death_generic{.key = "death.attack.generic",
                                             .fallback = "%1$s died"};
/// A death whose victim cannot be named in the message at all.
inline constexpr known_message death_unattributed{
    .key = "refrain.death.unattributed", .fallback = "A player died"};

/// Command feedback this server defines.
inline constexpr known_message command_help{
    .key = "refrain.command.help",
    .fallback = "Commands: /help, /list, /say <message>"};
inline constexpr known_message command_list{.key = "refrain.command.list",
                                            .fallback = "Players (%s): %s"};
inline constexpr known_message command_permission_denied{
    .key = "refrain.command.permission_denied",
    .fallback = "You do not have permission to run /%s (requires the '%s' "
                "permission)"};
/// A command whose backing service is not active; the argument names it.
inline constexpr known_message command_service_unavailable{
    .key = "refrain.command.service_unavailable",
    .fallback = "%s is unavailable"};
inline constexpr known_message command_no_world{
    .key = "refrain.command.no_world", .fallback = "No world is open"};
/// The calling source has no live play connection to apply a change to.
inline constexpr known_message command_player_not_in_play{
    .key = "refrain.command.player_not_in_play",
    .fallback = "This command needs a player that is connected"};
/// Reading the world's gameplay settings failed.
inline constexpr known_message command_settings_unreadable{
    .key = "refrain.command.settings_unreadable",
    .fallback = "Could not read the world gameplay settings"};
/// Writing the world's gameplay settings failed; the argument names the
/// setting.
inline constexpr known_message command_settings_unwritable{
    .key = "refrain.command.settings_unwritable",
    .fallback = "Could not save the %s setting"};
/// Hardcore was switched on.
inline constexpr known_message hardcore_enabled{
    .key = "refrain.command.hardcore.enabled", .fallback = "Hardcore enabled"};
/// Hardcore was switched off.
inline constexpr known_message hardcore_disabled{
    .key = "refrain.command.hardcore.disabled",
    .fallback = "Hardcore disabled"};
/// A game-mode change the simulation rejected; the argument is the reason.
inline constexpr known_message gamemode_failed{
    .key = "refrain.command.gamemode.failed",
    .fallback = "Cannot set game mode because %s"};
/// No message content to send, used when a built message does not fit the
/// component limits.
inline constexpr known_message command_unavailable{
    .key = "refrain.command.unavailable",
    .fallback = "That command is not available right now"};

/// Command feedback whose meaning matches vanilla, using the vanilla key and
/// template.
inline constexpr known_message gamemode_invalid{
    .key = "argument.gamemode.invalid", .fallback = "Unknown game mode: %s"};
inline constexpr known_message gamemode_success_self{
    .key = "commands.gamemode.success.self",
    .fallback = "Set own game mode to %s"};
inline constexpr known_message default_gamemode_success{
    .key = "commands.defaultgamemode.success",
    .fallback = "The default game mode is now %s"};
inline constexpr known_message difficulty_success{
    .key = "commands.difficulty.success",
    .fallback = "The difficulty has been set to %s"};
inline constexpr known_message save_success{.key = "commands.save.success",
                                            .fallback = "Saved the game"};
/// An operation on the world failed; the arguments name the operation and the
/// cause. The cause comes from a lower layer, so it is an argument and the
/// sentence around it is still localized.
inline constexpr known_message command_action_failed{
    .key = "refrain.command.action_failed",
    .fallback = "Could not %s because %s"};
/// The world clock read back: the daylight time and the absolute tick count.
inline constexpr known_message clock_query{
    .key = "refrain.command.clock.query",
    .fallback = "The game time is %s and the world clock is at %s ticks"};
inline constexpr known_message clock_set{.key = "refrain.command.clock.set",
                                         .fallback =
                                             "Set the world clock to %s ticks"};
inline constexpr known_message clock_paused{
    .key = "refrain.command.clock.paused",
    .fallback = "Paused the world clock"};
inline constexpr known_message clock_resumed{
    .key = "refrain.command.clock.resumed",
    .fallback = "Resumed the world clock"};
/// The level weather changed; the argument names the weather.
inline constexpr known_message weather_set{.key = "refrain.command.weather.set",
                                           .fallback = "Set the weather to %s"};
inline constexpr known_message teleport_success{
    .key = "commands.teleport.success.entity.single",
    .fallback = "Teleported %s to %s"};
inline constexpr known_message teleport_success_multiple{
    .key = "commands.teleport.success.entity.multiple",
    .fallback = "Teleported %s entities to %s"};
inline constexpr known_message give_success{
    .key = "commands.give.success.single", .fallback = "Gave %s %s to %s"};
inline constexpr known_message give_success_multiple{
    .key = "commands.give.success.multiple",
    .fallback = "Gave %s %s to %s players"};
/// A block was placed; the arguments name the block and the coordinate.
inline constexpr known_message place_success{
    .key = "refrain.command.place.success", .fallback = "Placed %s at %s"};
/// An area was filled; the argument counts the blocks changed.
inline constexpr known_message fill_success{
    .key = "commands.fill.success",
    .fallback = "Successfully filled %s block(s)"};
/// An area was cloned; the argument counts the blocks copied.
inline constexpr known_message clone_success{
    .key = "commands.clone.success",
    .fallback = "Successfully cloned %s block(s)"};
/// A player action line from `/me`. Vanilla key.
inline constexpr known_message chat_emote{.key = "chat.type.emote",
                                          .fallback = "* %s %s"};
/// The world could not be saved. The cause comes from the storage layer and is
/// carried as an argument; the vanilla save-failure message has no room for
/// one, so this is a first-party key.
inline constexpr known_message save_failed{
    .key = "refrain.command.save_failed",
    .fallback = "Unable to save the world because %s"};
/// A block change failed; the arguments name the coordinate and the cause.
inline constexpr known_message block_change_failed{
    .key = "refrain.command.block.failed",
    .fallback = "Could not change the block at %s because %s"};
/// A fill changed nothing. Vanilla key.
inline constexpr known_message fill_failed{.key = "commands.fill.failed",
                                           .fallback = "No blocks were filled"};
/// A clone copied nothing. Vanilla key.
inline constexpr known_message clone_failed{
    .key = "commands.clone.failed", .fallback = "No blocks were cloned"};
/// The item identifier named no item; the argument is the name the player
/// typed. Vanilla key.
inline constexpr known_message item_unknown{.key = "argument.item.id.invalid",
                                            .fallback = "Unknown item '%s'"};
/// `setblock keep` refused a position that already holds a block; the arguments
/// name the block and the coordinate.
inline constexpr known_message place_not_empty{
    .key = "refrain.command.place.not_empty",
    .fallback = "Could not place %s at %s because the position is not empty"};
/// The message target was missing or unresolvable.
inline constexpr known_message message_target_missing{
    .key = "refrain.command.message.target_missing",
    .fallback = "The message target is missing"};
/// A required argument of a world or player command was absent. Each is a
/// first-party message because the reference reports an absent argument as a
/// parser error rather than as translated text.
inline constexpr known_message teleport_position_missing{
    .key = "refrain.command.teleport.position_missing",
    .fallback = "The teleport position is missing"};
inline constexpr known_message teleport_target_missing{
    .key = "refrain.command.teleport.target_missing",
    .fallback = "The teleport target is missing"};
inline constexpr known_message block_position_missing{
    .key = "refrain.command.block.position_missing",
    .fallback = "The block position is missing"};
inline constexpr known_message fill_area_incomplete{
    .key = "refrain.command.fill.area_incomplete",
    .fallback = "The fill area is incomplete"};
inline constexpr known_message clone_area_incomplete{
    .key = "refrain.command.clone.area_incomplete",
    .fallback = "The clone area is incomplete"};
inline constexpr known_message give_target_missing{
    .key = "refrain.command.give.target_missing",
    .fallback = "The give target is missing"};
inline constexpr known_message item_id_missing{
    .key = "refrain.command.item.id_missing",
    .fallback = "The item id is missing"};
/// A stack larger than the command accepts; the argument is the limit.
inline constexpr known_message give_too_many{
    .key = "refrain.command.give.too_many",
    .fallback = "Cannot give more than %s items"};

} // namespace messages

/// A validated message key: at least two dot-separated segments of ASCII
/// letters, digits, `_` and `-`. This is the grammar observed across the whole
/// shipped vanilla translation table, which mixes lowercase dotted segments
/// with camel-case ones.
class message_key {
  public:
    message_key() = default;
    message_key(const message_key &) = default;
    message_key(message_key &&) noexcept = default;
    auto operator=(const message_key &) -> message_key & = default;
    auto operator=(message_key &&) noexcept -> message_key & = default;
    ~message_key() = default;

    /// Grammar check only, with no namespace rule: a caller can test a key a
    /// client supplied before deciding what to do with it.
    [[nodiscard]] static auto is_valid(std::string_view text) noexcept -> bool;

    /// Parse a key. Fails with `invalid_argument` on malformed syntax or an
    /// oversized key, which is what stops text this server did not originate
    /// from being sent back out as a message key.
    [[nodiscard]] static auto parse(std::string_view text)
        -> result<message_key>;

    /// Canonical dotted form.
    [[nodiscard]] auto text() const noexcept -> std::string_view {
        return text_;
    }

    /// First segment: `refrain`, `minecraft` or a mod id.
    [[nodiscard]] auto namespace_part() const noexcept -> std::string_view;
    /// Remaining segments, dot-separated; empty when the key has one segment.
    [[nodiscard]] auto path_part() const noexcept -> std::string_view;

    friend auto operator==(const message_key &, const message_key &)
        -> bool = default;

  private:
    explicit message_key(std::string text) : text_{std::move(text)} {}

    std::string text_{};
};

/// One dynamic argument of a message. A string carries player-authored text or
/// a value the server already holds as display text; `text_component` carries a
/// nested translatable value such as an item display name; the numeric and
/// boolean forms render as the same text a client shows for that primitive.
struct message_argument {
    using value_type = std::variant<std::string, bool, std::int32_t,
                                    std::int64_t, double, text_component>;

    value_type value{};

    message_argument() = default;
    message_argument(std::string text) : value{std::move(text)} {}
    message_argument(const char *text)
        : value{std::string{text == nullptr ? std::string_view{}
                                            : std::string_view{text}}} {}
    message_argument(bool flag) : value{flag} {}
    message_argument(std::int32_t number) : value{number} {}
    message_argument(std::int64_t number) : value{number} {}
    message_argument(double number) : value{number} {}
    message_argument(text_component component) : value{std::move(component)} {}

    friend auto operator==(const message_argument &, const message_argument &)
        -> bool = default;

    /// The wire form of this argument inside a translatable component.
    [[nodiscard]] auto to_text_argument() const -> text_argument;
};

/// A message key, its English fallback template, and its dynamic arguments.
///
/// An empty `key` means the text is already final and travels as a literal
/// component: a client shows it verbatim and never interprets it as a template,
/// which keeps a percent sign in a downstream error message or a line a mod
/// composed from being substituted. That is the right form for text this server
/// only passes through.
///
/// A non-empty `key` travels as a translatable component and always carries its
/// fallback, so a client without the translation still shows English text.
struct player_message {
    message_key key{};
    std::string fallback{};
    std::vector<message_argument> arguments{};

    friend auto operator==(const player_message &, const player_message &)
        -> bool = default;

    /// Validate parts a caller may not have checked (config values, mod input,
    /// decoded wire data). Fails with `invalid_argument` on an unusable key, an
    /// empty or oversized fallback, too many arguments, or an assembled
    /// component the text-component codec would reject, so a message that
    /// builds is always one the transport can encode.
    [[nodiscard]] static auto make(std::string_view key, std::string fallback,
                                   std::vector<message_argument> arguments = {})
        -> result<player_message>;

    /// True when the message carries neither a key nor a template: the sender
    /// had nothing to say, so no packet is built from it.
    [[nodiscard]] auto empty() const noexcept -> bool {
        return key.text().empty() && fallback.empty();
    }

    /// The translatable component form to send to a client.
    [[nodiscard]] auto to_text_component() const -> text_component;

    /// Rebuild from a decoded component, which a client or a mod supplied.
    ///
    /// A plain string component becomes final text with no key, since that is
    /// what a literal component means. A translatable component must carry a
    /// key that passes `message_key::parse` and a present, usable fallback, so
    /// an untrusted component cannot introduce a key this server never defined
    /// or a message with no English text behind it. Anything else, including a
    /// keybind, score, selector or NBT component whose text only a client can
    /// resolve, fails with `invalid_argument`.
    [[nodiscard]] static auto
    from_text_component(const text_component &component)
        -> result<player_message>;
};

/// True when `text` is a string the component codec accepts: valid UTF-8, no
/// NUL, no supplementary code point, and within the u16 length field.
[[nodiscard]] auto component_text_is_valid(std::string_view text) noexcept
    -> bool;

/// Drop what a component string field cannot carry: invalid UTF-8, NUL and
/// supplementary code points, then cut to `max_message_argument_chars` UTF-16
/// code units. Player-authored text goes through this so one unsupported glyph
/// cannot make a whole chat message undeliverable.
[[nodiscard]] auto sanitize_component_text(std::string_view text)
    -> std::string;

/// Best-effort final text: sanitize, then cut to `max_message_fallback_bytes`
/// on a character boundary. Pass-through text from another layer uses this so
/// an over-long error message reaches the player shortened instead of being
/// replaced by a generic one.
[[nodiscard]] auto clamp_component_text(std::string_view text) -> std::string;

/// Wrap text that is already final display text as a literal message, so a
/// handler that carries messages uniformly keeps working without inventing a
/// translation key for it. The component is a plain string, so nothing in the
/// text is substituted. Empty or oversized text fails with `invalid_argument`.
[[nodiscard]] auto literal_message(std::string text) -> result<player_message>;

/// Every reviewed message, so a check can walk the whole surface instead of
/// repeating a list that goes stale when an entry is added.
inline constexpr std::array<known_message, 74> all_messages{
    messages::login_invalid_username,
    messages::login_entropy_unavailable,
    messages::login_authentication_unavailable,
    messages::login_encryption_unavailable,
    messages::login_verification_in_progress,
    messages::login_rate_limited,
    messages::login_verify_backlog,
    messages::login_connection_backlog,
    messages::disconnect_unverified_username,
    messages::disconnect_server_full,
    messages::disconnect_required_resource_pack,
    messages::login_protocol_error,
    messages::disconnect_duplicate_login,
    messages::disconnect_invalid_movement,
    messages::disconnect_protocol_mismatch,
    messages::chat_text,
    messages::chat_announcement,
    messages::message_incoming,
    messages::message_outgoing,
    messages::death_fall,
    messages::death_drown,
    messages::death_starve,
    messages::death_out_of_world,
    messages::death_in_wall,
    messages::death_slayer,
    messages::death_mob,
    messages::death_generic,
    messages::death_unattributed,
    messages::command_help,
    messages::command_list,
    messages::command_permission_denied,
    messages::command_service_unavailable,
    messages::command_no_world,
    messages::command_player_not_in_play,
    messages::command_settings_unreadable,
    messages::command_settings_unwritable,
    messages::hardcore_enabled,
    messages::hardcore_disabled,
    messages::gamemode_failed,
    messages::command_unavailable,
    messages::gamemode_invalid,
    messages::gamemode_success_self,
    messages::default_gamemode_success,
    messages::difficulty_success,
    messages::save_success,
    messages::command_action_failed,
    messages::clock_query,
    messages::clock_set,
    messages::clock_paused,
    messages::clock_resumed,
    messages::weather_set,
    messages::teleport_success,
    messages::teleport_success_multiple,
    messages::give_success,
    messages::give_success_multiple,
    messages::place_success,
    messages::fill_success,
    messages::clone_success,
    messages::chat_emote,
    messages::save_failed,
    messages::block_change_failed,
    messages::fill_failed,
    messages::clone_failed,
    messages::item_unknown,
    messages::place_not_empty,
    messages::message_target_missing,
    messages::teleport_position_missing,
    messages::teleport_target_missing,
    messages::block_position_missing,
    messages::fill_area_incomplete,
    messages::clone_area_incomplete,
    messages::give_target_missing,
    messages::item_id_missing,
    messages::give_too_many,
};

/// Build a message from a reviewed entry and its dynamic values. Fails with
/// `invalid_argument` on an argument the transport would reject, so a mistake
/// in the values shows up where the message is built.
[[nodiscard]] auto make_message(const known_message &text,
                                std::vector<message_argument> arguments = {})
    -> result<player_message>;

/// Build a reviewed message that takes no arguments. A message built from a
/// `messages` constant cannot fail validation in normal use, and a caller that
/// has to send something regardless has no useful way to react to a failure, so
/// an invalid entry degrades to sending its English text untranslated rather
/// than dropping the message: a player still learns what happened.
[[nodiscard]] auto static_message(const known_message &text) -> player_message;

/// Build a message from a reviewed entry, replacing its template text. Used
/// when a vanilla key applies but a value this server adds to the sentence must
/// be shown, such as a coordinate form a vanilla template does not carry.
[[nodiscard]] auto make_message(std::string_view key, std::string fallback,
                                std::vector<message_argument> arguments = {})
    -> result<player_message>;

/// Substitute a template's placeholders with the text a client shows for each
/// argument: the same rendering `render_english` produces for one component.
[[nodiscard]] auto format_english(std::string_view fallback,
                                  std::span<const message_argument> arguments)
    -> std::string;

/// Substitute the `%s` and `%1$s` placeholders of `fallback` with `arguments`.
/// A template that does not follow the supported form is returned unchanged,
/// which is what a client shows for it too: `%%` yields one percent sign, a
/// format flag other than `s`, a lone `%`, a malformed index, an index of zero
/// or an index past the argument list keep the raw template.
[[nodiscard]] auto format_english(std::string_view fallback,
                                  std::span<const std::string> arguments)
    -> std::string;

/// Render a component the way an English client would: literal text, a fallback
/// template with placeholders substituted, and `extra` siblings concatenated.
///
/// A key with no fallback renders as the key. `keybind`, `score`, `selector`
/// and `nbt` contents resolve only on the client, so they render as their own
/// identifying text rather than an invented value.
///
/// Output is bounded by `max_rendered_message_bytes` and by the component
/// bounds `component_is_valid` enforces; a tree beyond them fails with
/// `invalid_argument` rather than returning a truncated rendering, so a
/// malformed component is reported instead of silently rendered.
[[nodiscard]] auto render_english(const text_component &component)
    -> result<std::string>;

/// Render one message to its English text.
[[nodiscard]] auto render_english(const player_message &message)
    -> result<std::string>;

/// Check a component built from caller-supplied or decoded parts before it
/// reaches the wire. An over-limit tree, a supplementary-plane or NUL string,
/// or output beyond the component byte bound fails with `invalid_argument`
/// instead of yielding a packet that fails later at encode time, where the
/// transport would drop the message and close the connection. On success the
/// component is encodable by `encode_text_component`.
[[nodiscard]] auto component_is_valid(const text_component &component)
    -> status;

/// Serialize a component in the JSON text-component form, which the
/// `login_disconnect` reason field carries instead of network NBT. Only the
/// shapes this module builds are emitted (literal, translatable with
/// `translate`/`fallback`/`with`, keybind, score, selector and `extra`
/// siblings); NBT contents, object contents, inline dialogs and item component
/// patches are rejected with `unsupported`. Strings are JSON-escaped and
/// control characters are filtered, so a player name or a mod-supplied reason
/// cannot break out of the JSON string it lands in. Output is bounded by
/// `max_rendered_message_bytes`.
[[nodiscard]] auto component_to_json(const text_component &component)
    -> result<std::string>;

} // namespace refrain::net
