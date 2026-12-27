// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace refrain::command {

// Command feedback is a message rather than a finished sentence: a stable key,
// a fixed English fallback template, and the dynamic values as separate
// arguments. The layer that delivers feedback to a client converts the message
// into its transport representation and a client localizes the key, so the
// command layer never formats text for a recipient and never reads a language
// table.
//
// This type deliberately names no protocol, component or network concept: the
// command layer stays independent of those layers, so a caller can implement a
// console, player, command-block or test source without linking them.
//
// The key namespaces follow the message convention the transport uses:
// `minecraft.*` only where the key, fallback and arguments carry exactly the
// vanilla meaning, `refrain.*` for messages this server defines, and
// `<mod_id>.*` for a mod's own messages.
//
// Text a player wrote is an argument, never part of a key or a template, so it
// travels unchanged and is never localized.

/// Maximum number of arguments one message may carry.
inline constexpr std::size_t max_message_arguments = 64U;

/// One dynamic argument of a feedback message. The forms are the values a
/// template interpolates: a name, a count, a coordinate, a flag.
struct message_argument {
    using value_type =
        std::variant<std::string, bool, std::int32_t, std::int64_t, double>;

    value_type value{};

    message_argument() = default;
    message_argument(std::string text) : value{std::move(text)} {}
    message_argument(std::string_view text) : value{std::string{text}} {}
    /// A string literal argument. Without this overload a braced literal would
    /// reach the `bool` form instead of the text form.
    message_argument(const char *text)
        : value{std::string{text == nullptr ? std::string_view{}
                                            : std::string_view{text}}} {}
    message_argument(bool flag) : value{flag} {}
    message_argument(std::int32_t number) : value{number} {}
    message_argument(std::int64_t number) : value{number} {}
    message_argument(double number) : value{number} {}

    friend auto operator==(const message_argument &, const message_argument &)
        -> bool = default;
};

/// A feedback message: a key, the English fallback template and the ordered
/// arguments that fill it.
///
/// An empty `key` means the text is already final and must not be resolved as a
/// translation, which is how pass-through output keeps working: the message of
/// an error produced by another layer, or a line a mod composed itself.
/// A default-constructed message is the absence of a message.
struct message {
    std::string key{};
    std::string fallback{};
    std::vector<message_argument> arguments{};

    message() = default;
    message(std::string message_key, std::string message_fallback,
            std::vector<message_argument> message_arguments = {})
        : key{std::move(message_key)}, fallback{std::move(message_fallback)},
          arguments{std::move(message_arguments)} {}

    /// Wrap text that is already final display text, so a player-supplied name
    /// or a downstream error message is never mistaken for a translation key.
    [[nodiscard]] static auto literal(std::string_view text) -> message {
        return message{{}, std::string{text}, {}};
    }

    /// True when the message carries neither a key nor a template.
    [[nodiscard]] auto empty() const noexcept -> bool {
        return key.empty() && fallback.empty();
    }

    /// True once the argument bound is reached, so an executor that appends
    /// arguments in a loop stops instead of producing a message a transport
    /// will reject.
    [[nodiscard]] auto full() const noexcept -> bool {
        return arguments.size() >= max_message_arguments;
    }

    friend auto operator==(const message &, const message &) -> bool = default;
};

/// Approximate bytes of one message's transport payload: the key, the fallback
/// template and the text form of every argument. Feedback recording bounds
/// output with it, so a runaway executor cannot grow a command result without
/// limit.
[[nodiscard]] inline auto message_size(const message &text) noexcept
    -> std::size_t {
    std::size_t bytes{text.key.size() + text.fallback.size()};
    for (const auto &argument : text.arguments) {
        bytes += std::visit(
            [](const auto &alternative) -> std::size_t {
                using stored = std::remove_cvref_t<decltype(alternative)>;
                if constexpr (std::is_same_v<stored, std::string>) {
                    return alternative.size();
                } else {
                    // A scalar renders as at most a few dozen characters.
                    return 32U;
                }
            },
            argument.value);
    }
    return bytes;
}

} // namespace refrain::command
