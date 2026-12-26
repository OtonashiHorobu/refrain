// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace refrain::platform {

// Console input primitives shared by the server console and its tests. The
// platform headers stay private to the console service because the server
// owns the polling policy, while this layer owns the OS input calls.

/// Outcome of one bounded wait for console input.
enum class console_read_status : std::uint8_t {
    /// Bytes were read into the caller's buffer.
    data = 0,
    /// The timeout elapsed with no input available.
    pending = 1,
    /// The input stream reached end-of-file.
    end = 2,
    /// The operating system refused the read.
    error = 3,
};

struct console_read_result {
    console_read_status status{console_read_status::error};
    std::size_t bytes{0};
};

/// Redirect standard input to a private pipe while in scope.
///
/// The write end stays open until `close_write()` or destruction, so a reader
/// tests whether shutdown completes while input can still arrive without an
/// end-of-file event.
class console_stdin_pipe {
  public:
    console_stdin_pipe() noexcept = default;
    ~console_stdin_pipe();

    console_stdin_pipe(const console_stdin_pipe &) = delete;
    auto operator=(const console_stdin_pipe &) -> console_stdin_pipe & = delete;

    /// Create the pipe and redirect standard input to its read end. Replaces
    /// any previous redirection of this object. Returns false on OS failure.
    [[nodiscard]] auto open() noexcept -> bool;

    /// Append bytes to the pipe. Returns false when the pipe is closed or the
    /// write fails.
    [[nodiscard]] auto write(std::string_view bytes) noexcept -> bool;

    /// Close the write end so a blocked reader observes end-of-file.
    void close_write() noexcept;

    /// Bytes buffered in the pipe that no reader has consumed yet.
    [[nodiscard]] auto unread_bytes() const noexcept -> std::size_t;

  private:
    void restore() noexcept;

#if defined(_WIN32)
    void *previous_{nullptr};
    void *read_handle_{nullptr};
    void *write_handle_{nullptr};
    bool have_previous_{false};
#else
    bool active_{false};
    int previous_fd_{-1};
    int write_fd_{-1};
#endif
};

} // namespace refrain::platform

#if defined(_WIN32)
#include "windows/console_input.hpp"
#else
#include "posix/console_input.hpp"
#endif
