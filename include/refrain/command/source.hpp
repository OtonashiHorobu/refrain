// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/command/message.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::command {

/// Vanilla permission ladder. The order is meaningful: `has_permission()`
/// compares the source's level with the requested one.
enum class permission_level : std::uint8_t {
    everyone = 0,
    moderator = 1,
    gamemode = 2,
    admin = 3,
    owner = 4,
};

/// Named constants so registration reads as `.require(level::gamemode)`.
namespace level {

inline constexpr permission_level everyone = permission_level::everyone;
inline constexpr permission_level moderator = permission_level::moderator;
inline constexpr permission_level gamemode = permission_level::gamemode;
inline constexpr permission_level admin = permission_level::admin;
inline constexpr permission_level owner = permission_level::owner;

} // namespace level

/// Answer of one permission node check, mirroring the tri-state of the
/// `refrain:permissions` chain: a provider that owns only some nodes answers
/// `not_handled` for the rest, and the caller then applies its own fallback.
enum class permission_decision : std::uint8_t {
    allowed = 0,
    denied = 1,
    not_handled = 2,
};

/// Identity hook that is independent of the protocol and the world layer. The
/// key is opaque to the command module: a server stores whatever stable value
/// it uses for the player (a hash of the profile id, a session id, ...). The
/// name is only display text and must not be used as an identity key.
struct source_identity {
    std::string_view name{};
    std::uint64_t key{0};
    bool player{false};
};

/// A command source: who runs a command, what they may use, where feedback
/// goes, and which player names completions may offer. The interface
/// deliberately mentions no network or world types so a caller can implement
/// console, player, command-block or test sources without linking those
/// layers.
class source {
  public:
    source() = default;
    virtual ~source() = default;
    source(const source &) = delete;
    source &operator=(const source &) = delete;

    [[nodiscard]] virtual auto identity() const noexcept -> source_identity = 0;
    [[nodiscard]] virtual auto permission() const noexcept
        -> permission_level = 0;

    /// Permission predicate used by `.require(level)` and by tree/suggestion
    /// filtering. Override for non-ladder permission models.
    [[nodiscard]] virtual auto
    has_permission(permission_level required) const noexcept -> bool {
        return permission() >= required;
    }

    /// Deliver one feedback line. Implementations must not throw.
    ///
    /// The argument is a message rather than a formatted sentence: a sink that
    /// reaches a player converts it to its transport representation, and a
    /// console sink prints the English text. A message with an empty key
    /// carries text that is already final.
    virtual void reply(const message &feedback) = 0;

    /// Names offered for player-name completion. The default is empty; a
    /// server source returns its live player list. The command module never
    /// reads a player table directly, so the list is a snapshot per call.
    [[nodiscard]] virtual auto online_players() const
        -> std::vector<std::string> {
        return {};
    }

    [[nodiscard]] auto name() const noexcept -> std::string_view {
        return identity().name;
    }
};

using reply_sink = std::function<void(const message &)>;

/// Supplies the current player names for completion; called once per
/// suggestion request.
using player_name_source = std::function<std::vector<std::string>()>;

/// Console source. Console commands traditionally run at the highest level.
class console_source final : public source {
  public:
    explicit console_source(permission_level required = level::owner,
                            reply_sink sink = {});
    explicit console_source(permission_level required,
                            player_name_source online, reply_sink sink = {});

    [[nodiscard]] auto identity() const noexcept -> source_identity override;
    [[nodiscard]] auto permission() const noexcept -> permission_level override;
    void reply(const message &feedback) override;
    [[nodiscard]] auto online_players() const
        -> std::vector<std::string> override;

  private:
    permission_level permission_;
    player_name_source online_{};
    reply_sink sink_;
};

/// Player source implemented without the network or world layers. The caller
/// supplies the already-resolved permission level, an opaque identity key and
/// optionally the live player list used by name completion.
class player_source final : public source {
  public:
    player_source(std::string name, std::uint64_t identity_key,
                  permission_level required = level::everyone,
                  reply_sink sink = {}, player_name_source online = {});

    [[nodiscard]] auto identity() const noexcept -> source_identity override;
    [[nodiscard]] auto permission() const noexcept -> permission_level override;
    void reply(const message &feedback) override;
    [[nodiscard]] auto online_players() const
        -> std::vector<std::string> override;

  private:
    std::string name_;
    std::uint64_t identity_key_;
    permission_level permission_;
    reply_sink sink_;
    player_name_source online_{};
};

} // namespace refrain::command
