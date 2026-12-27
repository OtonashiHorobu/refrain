// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/command/context.hpp>

#include <algorithm>
#include <utility>

namespace refrain::command {

context::context(refrain::command::source &src, std::string_view input)
    : source_{&src}, input_{input} {}

auto context::source() const noexcept -> command::source & { return *source_; }

auto context::input() const noexcept -> std::string_view { return input_; }

auto context::arguments() const noexcept -> std::span<const argument_entry> {
    return arguments_;
}

auto context::has(std::string_view name) const noexcept -> bool {
    return find(name) != nullptr;
}

auto context::find(std::string_view name) const noexcept
    -> const argument_entry * {
    const auto match =
        std::ranges::find_if(arguments_, [name](const argument_entry &entry) {
            return entry.name == name;
        });
    return match == arguments_.end() ? nullptr : &*match;
}

auto context::value(std::string_view name) const noexcept
    -> const argument_value * {
    const auto *entry = find(name);
    return entry == nullptr ? nullptr : &entry->value;
}

auto context::string(std::string_view name) const noexcept -> std::string_view {
    const auto *entry = find(name);
    if (entry == nullptr) {
        return {};
    }
    if (const auto *borrowed = std::get_if<std::string_view>(&entry->value)) {
        return *borrowed;
    }
    if (const auto *owned = std::get_if<std::string>(&entry->value)) {
        return *owned;
    }
    return {};
}

auto context::integer(std::string_view name) const noexcept -> std::int64_t {
    const auto *entry = find(name);
    if (entry == nullptr) {
        return 0;
    }
    if (const auto *value = std::get_if<std::int64_t>(&entry->value)) {
        return *value;
    }
    return 0;
}

auto context::number(std::string_view name) const noexcept -> double {
    const auto *entry = find(name);
    if (entry == nullptr) {
        return 0.0;
    }
    if (const auto *value = std::get_if<double>(&entry->value)) {
        return *value;
    }
    if (const auto *integer_value = std::get_if<std::int64_t>(&entry->value)) {
        return static_cast<double>(*integer_value);
    }
    return 0.0;
}

auto context::boolean(std::string_view name) const noexcept -> bool {
    const auto *value = get<bool>(name);
    return value != nullptr && *value;
}

auto context::location(std::string_view name) const noexcept
    -> const data::resource_location * {
    return get<data::resource_location>(name);
}

auto context::position(std::string_view name) const noexcept
    -> const block_position * {
    return get<block_position>(name);
}

auto context::vec3(std::string_view name) const noexcept
    -> const vec3_position * {
    return get<vec3_position>(name);
}

auto context::rotation_value(std::string_view name) const noexcept
    -> const rotation * {
    return get<rotation>(name);
}

auto context::uuid_value(std::string_view name) const noexcept -> const uuid * {
    return get<uuid>(name);
}

auto context::gamemode(std::string_view name) const noexcept
    -> std::optional<game_mode> {
    const auto *value = get<game_mode>(name);
    return value == nullptr ? std::nullopt : std::optional<game_mode>{*value};
}

auto context::selector(std::string_view name) const noexcept
    -> const entity_selector * {
    return get<entity_selector>(name);
}

void context::reply(std::string_view text) { reply(message::literal(text)); }

void context::reply(message feedback) {
    const auto size{message_size(feedback)};
    if (feedback_.size() < max_feedback_messages &&
        size <= max_feedback_bytes - feedback_bytes_) {
        feedback_bytes_ += size;
        feedback_.push_back(std::move(feedback));
        source_->reply(feedback_.back());
        return;
    }
    // Recording stopped, but the source still has to see the line.
    source_->reply(feedback);
}

void context::fail(std::string_view text) { fail(message::literal(text)); }

void context::fail(message feedback) {
    failed_ = true;
    if (feedback.fallback.size() > max_failure_bytes) {
        feedback.fallback.resize(max_failure_bytes);
    }
    failure_ = std::move(feedback);
    source_->reply(failure_);
}

auto context::failed() const noexcept -> bool { return failed_; }

auto context::failure() const noexcept -> const message & { return failure_; }

auto context::feedback() const noexcept -> std::span<const message> {
    return feedback_;
}

} // namespace refrain::command
