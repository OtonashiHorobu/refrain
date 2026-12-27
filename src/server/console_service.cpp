// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/console_service.hpp>

#include "../platform/console_input.hpp"

#include <refrain/core/log.hpp>

#include <array>
#include <chrono>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <utility>

namespace {

constexpr std::size_t max_console_commands = 1024;
constexpr std::size_t stdin_chunk_bytes = 4096;
constexpr auto stdin_poll_interval = std::chrono::milliseconds{20};

} // namespace

namespace refrain::server {

struct console_service::command_queue {
    std::mutex mutex{};
    std::vector<std::string> commands{};
};

console_service::console_service(command_handler handler)
    : handler_(std::move(handler)), queue_{std::make_shared<command_queue>()} {}

console_service::~console_service() = default;

void console_service::start_stdin(std::shared_ptr<std::atomic<bool>> stop) {
    auto shared{queue_};
    stdin_thread_ =
        std::jthread{[shared = std::move(shared),
                      stop = std::move(stop)](std::stop_token cancel) {
            refrain::log::set_thread_name("console");
            const auto stop_requested = [&stop]() noexcept {
                return stop != nullptr && stop->load(std::memory_order_acquire);
            };
            const auto queue_line = [&shared](std::string line) {
                if (line.empty()) {
                    return;
                }
                const std::lock_guard lock{shared->mutex};
                if (shared->commands.size() < max_console_commands) {
                    shared->commands.push_back(std::move(line));
                }
            };
            const auto queue_lines = [&queue_line](std::string &pending,
                                                   bool end_of_input) {
                std::size_t start{0};
                for (;;) {
                    const auto newline{pending.find('\n', start)};
                    if (newline == std::string::npos) {
                        break;
                    }
                    auto line{pending.substr(start, newline - start)};
                    // Strip the CR of CRLF input so a console line is spelled
                    // the same on every platform, matching push_text.
                    if (!line.empty() && line.back() == '\r') {
                        line.pop_back();
                    }
                    queue_line(std::move(line));
                    start = newline + 1;
                }
                if (start > 0) {
                    pending.erase(0, start);
                }
                if (end_of_input && !pending.empty()) {
                    if (pending.back() == '\r') {
                        pending.pop_back();
                    }
                    queue_line(std::move(pending));
                    pending.clear();
                }
            };
            try {
                std::string pending{};
                std::array<char, stdin_chunk_bytes> chunk{};
                while (!stop_requested() && !cancel.stop_requested()) {
                    const auto read{refrain::platform::read_console_stdin(
                        std::span<char>{chunk.data(), chunk.size()},
                        stdin_poll_interval)};
                    using read_status = refrain::platform::console_read_status;
                    if (read.status == read_status::data) {
                        pending.append(chunk.data(), read.bytes);
                        queue_lines(pending, false);
                        continue;
                    }
                    if (read.status == read_status::end) {
                        queue_lines(pending, true);
                        break;
                    }
                    if (read.status == read_status::error) {
                        break;
                    }
                }
            } catch (...) {
                // cleanup-only: the console is diagnostics: a failed read must
                // not terminate the server; `--ticks` and signals still stop
                // the loop.
            }
        }};
}

void console_service::push_command(std::string line) {
    if (line.empty()) {
        return;
    }
    const std::lock_guard lock{queue_->mutex};
    if (queue_->commands.size() < max_console_commands) {
        queue_->commands.push_back(std::move(line));
    }
}

void console_service::push_text(std::string_view text) {
    std::size_t start{0};
    while (start <= text.size()) {
        const auto newline{text.find('\n', start)};
        const auto end{newline == std::string_view::npos ? text.size()
                                                         : newline};
        auto line{std::string{text.substr(start, end - start)}};
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        push_command(std::move(line));
        if (newline == std::string_view::npos) {
            break;
        }
        start = newline + 1;
    }
}

void console_service::load_replay(
    std::vector<refrain::sim::replay_step> steps) {
    replay_ = std::move(steps);
    replay_index_ = 0;
}

void console_service::tick(const refrain::core::tick_info &tick,
                           std::int64_t ticks_run,
                           const std::atomic<bool> &stop) {
    std::vector<std::string> drained{};
    {
        const std::lock_guard lock{queue_->mutex};
        drained.swap(queue_->commands);
    }
    for (const auto &line : drained) {
        handler_(line, tick);
    }
    while (replay_index_ < replay_.size() &&
           replay_[replay_index_].tick == ticks_run) {
        handler_(replay_[replay_index_].command, tick);
        if (stop.load(std::memory_order_acquire)) {
            break;
        }
        ++replay_index_;
    }
}

} // namespace refrain::server
