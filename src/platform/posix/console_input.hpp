// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <poll.h>
#include <span>
#include <string_view>
#include <sys/ioctl.h>
#include <unistd.h>

namespace refrain::platform {

/// Wait up to `timeout` for standard input to become readable and read one
/// chunk. A timeout returns `pending` so the caller can check its stop flags;
/// end-of-file reports `end`; an OS error reports `error`.
[[nodiscard]] inline auto
read_console_stdin(std::span<char> buffer,
                   std::chrono::milliseconds timeout) noexcept
    -> console_read_result {
    if (buffer.empty()) {
        return {console_read_status::data, 0};
    }
    const auto deadline{std::chrono::steady_clock::now() + timeout};
    for (;;) {
        const auto remaining{
            std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now())
                .count()};
        const auto waiting_ms{static_cast<int>(
            std::min<std::int64_t>(std::max<std::int64_t>(remaining, 0),
                                   std::numeric_limits<int>::max()))};
        pollfd entry{};
        entry.fd = STDIN_FILENO;
        entry.events = POLLIN;
        const int ready{::poll(&entry, 1, waiting_ms)};
        if (ready < 0) {
            if (errno == EINTR) {
                if (std::chrono::steady_clock::now() >= deadline) {
                    return {console_read_status::pending, 0};
                }
                continue;
            }
            return {console_read_status::error, 0};
        }
        if (ready == 0) {
            return {console_read_status::pending, 0};
        }
        if ((entry.revents & (POLLIN | POLLHUP | POLLERR)) == 0) {
            if ((entry.revents & POLLNVAL) != 0) {
                return {console_read_status::error, 0};
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                return {console_read_status::pending, 0};
            }
            continue;
        }
        const auto got{::read(STDIN_FILENO, buffer.data(), buffer.size())};
        if (got > 0) {
            return {console_read_status::data, static_cast<std::size_t>(got)};
        }
        if (got == 0) {
            return {console_read_status::end, 0};
        }
        if (errno == EINTR) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return {console_read_status::pending, 0};
            }
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return {console_read_status::pending, 0};
            }
            continue;
        }
        return {console_read_status::error, 0};
    }
}

inline console_stdin_pipe::~console_stdin_pipe() { restore(); }

inline auto console_stdin_pipe::open() noexcept -> bool {
    restore();
    int fds[2]{-1, -1};
    if (::pipe(fds) != 0) {
        return false;
    }
    const int previous{::dup(STDIN_FILENO)};
    if (previous < 0 && errno != EBADF) {
        ::close(fds[0]);
        ::close(fds[1]);
        return false;
    }
    if (::dup2(fds[0], STDIN_FILENO) < 0) {
        if (previous >= 0) {
            ::close(previous);
        }
        ::close(fds[0]);
        ::close(fds[1]);
        return false;
    }
    if (fds[0] != STDIN_FILENO) {
        ::close(fds[0]);
    }
    previous_fd_ = previous;
    write_fd_ = fds[1];
    active_ = true;
    return true;
}

inline auto console_stdin_pipe::write(std::string_view bytes) noexcept -> bool {
    if (write_fd_ < 0) {
        return false;
    }
    std::size_t written{0};
    while (written < bytes.size()) {
        const auto count{
            ::write(write_fd_, bytes.data() + written, bytes.size() - written)};
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (count == 0) {
            return false;
        }
        written += static_cast<std::size_t>(count);
    }
    return true;
}

inline void console_stdin_pipe::close_write() noexcept {
    if (write_fd_ >= 0) {
        ::close(write_fd_);
        write_fd_ = -1;
    }
}

inline auto console_stdin_pipe::unread_bytes() const noexcept -> std::size_t {
    if (!active_) {
        return 0;
    }
    int available{0};
    if (::ioctl(STDIN_FILENO, FIONREAD, &available) != 0 || available < 0) {
        return 0;
    }
    return static_cast<std::size_t>(available);
}

inline void console_stdin_pipe::restore() noexcept {
    if (!active_) {
        return;
    }
    close_write();
    if (previous_fd_ >= 0) {
        static_cast<void>(::dup2(previous_fd_, STDIN_FILENO));
        ::close(previous_fd_);
    } else {
        // stdin was closed before the redirect; keep the same state on
        // destruction so the pipe read descriptor does not leak.
        ::close(STDIN_FILENO);
    }
    previous_fd_ = -1;
    active_ = false;
}

} // namespace refrain::platform
