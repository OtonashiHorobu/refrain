// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

namespace refrain::platform {
namespace console_input_detail {

[[nodiscard]] inline auto
remaining_milliseconds(std::chrono::steady_clock::time_point deadline) noexcept
    -> DWORD {
    const auto now{std::chrono::steady_clock::now()};
    if (now >= deadline) {
        return 0;
    }
    const auto remaining{
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now)
            .count()};
    const auto capped{std::min<std::int64_t>(
        remaining,
        static_cast<std::int64_t>(std::numeric_limits<DWORD>::max()))};
    return capped <= 0 ? 0 : static_cast<DWORD>(capped);
}

[[nodiscard]] inline auto broken_pipe(DWORD error) noexcept -> bool {
    return error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED ||
           error == ERROR_HANDLE_EOF;
}

[[nodiscard]] inline auto read_pipe(HANDLE handle, std::span<char> buffer,
                                    std::chrono::milliseconds timeout) noexcept
    -> console_read_result {
    const auto deadline{std::chrono::steady_clock::now() + timeout};
    for (;;) {
        DWORD available{0};
        if (::PeekNamedPipe(handle, nullptr, 0, nullptr, &available, nullptr) ==
            0) {
            const DWORD error{::GetLastError()};
            if (broken_pipe(error)) {
                return {console_read_status::end, 0};
            }
            return {console_read_status::error, 0};
        }
        if (available > 0) {
            const auto request{static_cast<DWORD>(std::min<std::size_t>(
                available,
                std::min<std::size_t>(buffer.size(),
                                      std::numeric_limits<DWORD>::max())))};
            DWORD read{0};
            if (::ReadFile(handle, buffer.data(), request, &read, nullptr) ==
                0) {
                const DWORD error{::GetLastError()};
                if (broken_pipe(error)) {
                    return {console_read_status::end, 0};
                }
                return {console_read_status::error, 0};
            }
            if (read == 0) {
                return {console_read_status::end, 0};
            }
            return {console_read_status::data, static_cast<std::size_t>(read)};
        }
        const auto wait{remaining_milliseconds(deadline)};
        if (wait == 0) {
            return {console_read_status::pending, 0};
        }
        ::Sleep(std::min<DWORD>(wait, 10));
    }
}

[[nodiscard]] inline auto
read_console(HANDLE handle, std::span<char> buffer,
             std::chrono::milliseconds timeout) noexcept
    -> console_read_result {
    constexpr std::size_t max_wide_chars{1024};
    const auto wide_capacity{
        std::min<std::size_t>(max_wide_chars, buffer.size() / 3)};
    if (wide_capacity == 0) {
        return {console_read_status::error, 0};
    }
    const auto deadline{std::chrono::steady_clock::now() + timeout};
    for (;;) {
        DWORD event_count{0};
        if (::GetNumberOfConsoleInputEvents(handle, &event_count) == 0) {
            return {console_read_status::error, 0};
        }
        bool line_ready{false};
        if (event_count > 0) {
            bool inspected{false};
            try {
                std::vector<INPUT_RECORD> records(event_count);
                DWORD peeked{0};
                if (::PeekConsoleInputW(handle, records.data(), event_count,
                                        &peeked) == 0) {
                    return {console_read_status::error, 0};
                }
                for (DWORD index{0}; index < peeked; ++index) {
                    if (records[index].EventType == KEY_EVENT &&
                        records[index].Event.KeyEvent.bKeyDown != 0 &&
                        records[index].Event.KeyEvent.wVirtualKeyCode ==
                            VK_RETURN) {
                        line_ready = true;
                        break;
                    }
                }
                inspected = true;
            } catch (...) {
                // cleanup-only: an allocation failure on the console probe
                // must end the reader instead of terminating the server.
            }
            if (!inspected) {
                return {console_read_status::error, 0};
            }
        }
        if (line_ready) {
            std::array<wchar_t, max_wide_chars> wide{};
            DWORD read{0};
            if (::ReadConsoleW(handle, wide.data(),
                               static_cast<DWORD>(wide_capacity), &read,
                               nullptr) == 0) {
                const DWORD error{::GetLastError()};
                if (error == ERROR_HANDLE_EOF) {
                    return {console_read_status::end, 0};
                }
                return {console_read_status::error, 0};
            }
            if (read == 0) {
                return {console_read_status::end, 0};
            }
            const auto converted{::WideCharToMultiByte(
                CP_UTF8, 0, wide.data(), static_cast<int>(read), buffer.data(),
                static_cast<int>(buffer.size()), nullptr, nullptr)};
            if (converted <= 0) {
                return {console_read_status::error, 0};
            }
            return {console_read_status::data,
                    static_cast<std::size_t>(converted)};
        }
        const auto wait{remaining_milliseconds(deadline)};
        if (wait == 0) {
            return {console_read_status::pending, 0};
        }
        if (event_count > 0) {
            ::Sleep(std::min<DWORD>(wait, 10));
        } else if (::WaitForSingleObject(handle, wait) == WAIT_FAILED) {
            return {console_read_status::error, 0};
        }
    }
}

} // namespace console_input_detail

/// Wait up to `timeout` for standard input and read one chunk. Pipes are
/// probed without blocking; a console waits for a completed line before
/// reading it so a stop request is observed between key presses.
[[nodiscard]] inline auto
read_console_stdin(std::span<char> buffer,
                   std::chrono::milliseconds timeout) noexcept
    -> console_read_result {
    if (buffer.empty()) {
        return {console_read_status::data, 0};
    }
    const HANDLE handle{::GetStdHandle(STD_INPUT_HANDLE)};
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) {
        return {console_read_status::error, 0};
    }
    const DWORD type{::GetFileType(handle)};
    if (type == FILE_TYPE_PIPE) {
        return console_input_detail::read_pipe(handle, buffer, timeout);
    }
    if (type == FILE_TYPE_CHAR) {
        DWORD mode{0};
        if (::GetConsoleMode(handle, &mode) != 0) {
            return console_input_detail::read_console(handle, buffer, timeout);
        }
    }
    DWORD read{0};
    const auto request{static_cast<DWORD>(std::min<std::size_t>(
        buffer.size(), std::numeric_limits<DWORD>::max()))};
    if (::ReadFile(handle, buffer.data(), request, &read, nullptr) == 0) {
        const DWORD error{::GetLastError()};
        if (console_input_detail::broken_pipe(error)) {
            return {console_read_status::end, 0};
        }
        return {console_read_status::error, 0};
    }
    if (read == 0) {
        return {console_read_status::end, 0};
    }
    return {console_read_status::data, static_cast<std::size_t>(read)};
}

inline console_stdin_pipe::~console_stdin_pipe() { restore(); }

inline auto console_stdin_pipe::open() noexcept -> bool {
    restore();
    HANDLE read_handle{nullptr};
    HANDLE write_handle{nullptr};
    if (::CreatePipe(&read_handle, &write_handle, nullptr, 0) == 0) {
        return false;
    }
    const HANDLE previous{::GetStdHandle(STD_INPUT_HANDLE)};
    if (::SetStdHandle(STD_INPUT_HANDLE, read_handle) == 0) {
        ::CloseHandle(read_handle);
        ::CloseHandle(write_handle);
        return false;
    }
    previous_ = previous;
    have_previous_ = true;
    read_handle_ = read_handle;
    write_handle_ = write_handle;
    return true;
}

inline auto console_stdin_pipe::write(std::string_view bytes) noexcept -> bool {
    if (write_handle_ == nullptr) {
        return false;
    }
    const auto *data{bytes.data()};
    std::size_t remaining{bytes.size()};
    while (remaining > 0) {
        const auto chunk{static_cast<DWORD>(std::min<std::size_t>(
            remaining,
            static_cast<std::size_t>(std::numeric_limits<DWORD>::max())))};
        DWORD written{0};
        if (::WriteFile(write_handle_, data, chunk, &written, nullptr) == 0) {
            return false;
        }
        if (written == 0) {
            return false;
        }
        data += written;
        remaining -= static_cast<std::size_t>(written);
    }
    return true;
}

inline void console_stdin_pipe::close_write() noexcept {
    if (write_handle_ != nullptr) {
        ::CloseHandle(write_handle_);
        write_handle_ = nullptr;
    }
}

inline auto console_stdin_pipe::unread_bytes() const noexcept -> std::size_t {
    HANDLE handle{read_handle_};
    if (handle == nullptr) {
        handle = ::GetStdHandle(STD_INPUT_HANDLE);
    }
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) {
        return 0;
    }
    DWORD available{0};
    if (::PeekNamedPipe(handle, nullptr, 0, nullptr, &available, nullptr) ==
        0) {
        return 0;
    }
    return static_cast<std::size_t>(available);
}

inline void console_stdin_pipe::restore() noexcept {
    close_write();
    if (!have_previous_) {
        if (read_handle_ != nullptr) {
            ::CloseHandle(read_handle_);
            read_handle_ = nullptr;
        }
        return;
    }
    static_cast<void>(::SetStdHandle(STD_INPUT_HANDLE, previous_));
    if (read_handle_ != nullptr) {
        ::CloseHandle(read_handle_);
        read_handle_ = nullptr;
    }
    have_previous_ = false;
    previous_ = nullptr;
}

} // namespace refrain::platform
