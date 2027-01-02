// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/platform/process.hpp>

#if !defined(_WIN32)

#include <refrain/platform/file.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cstddef>
#include <cstdlib>
#include <format>
#include <limits>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include <fcntl.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <unistd.h>

namespace refrain::platform {
namespace {

constexpr std::array<int, 6> fallback_signals{SIGSEGV, SIGABRT, SIGFPE,
                                              SIGILL,  SIGBUS,  SIGTRAP};

/// One crash-marker line, formatted at install time (normal execution context)
/// so the signal handler itself performs no formatting at all — it only does a
/// raw `write()` of immutable bytes. This keeps the handler async-signal-safe
/// while still using std::format instead of a hand-rolled integer formatter.
struct marker_line {
    int native_code{0};
    std::size_t size{0};
    std::array<char, 192> bytes{};
};

struct handler_state {
    fault_callback callback{nullptr};
    void *context{nullptr};
    std::array<struct sigaction, fallback_signals.size()> previous{};
    /// PID is captured at install time; it cannot change while the handler is
    /// armed, so the current process id is baked into the preformatted lines.
    std::array<marker_line, fallback_signals.size()> marker_lines{};
    std::size_t installed{0};
};

handler_state &state() noexcept {
    static handler_state instance{};
    return instance;
}

/// Parse a positive `COLUMNS` override, capped to a sane terminal width.
[[nodiscard]] auto env_columns() noexcept -> std::size_t {
    const char *value{std::getenv("COLUMNS")};
    if (value == nullptr || *value == '\0') {
        return 0;
    }
    std::size_t columns{0};
    for (const char *cursor{value}; *cursor != '\0'; ++cursor) {
        if (*cursor < '0' || *cursor > '9') {
            return 0;
        }
        const auto digit{static_cast<std::size_t>(*cursor - '0')};
        if (columns > (1000U - digit) / 10U) {
            return 0;
        }
        columns = columns * 10U + digit;
    }
    return columns;
}

[[nodiscard]] auto locale_is_utf8(std::string_view value) noexcept -> bool {
    std::string lowered{value};
    std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    return lowered.find("utf-8") != std::string::npos ||
           lowered.find("utf8") != std::string::npos;
}

/// The first set locale variable wins, matching the C library's precedence.
/// The process locale is never changed, so this only reports what the caller's
/// environment declares.
[[nodiscard]] auto env_utf8_locale() noexcept -> bool {
    for (const char *name : {"LC_ALL", "LC_CTYPE", "LANG"}) {
        const char *value{std::getenv(name)};
        if (value != nullptr && *value != '\0') {
            return locale_is_utf8(value);
        }
    }
    return false;
}

[[nodiscard]] auto to_kind(int signal_number) noexcept -> fault_kind {
    switch (signal_number) {
    case SIGSEGV:
        return fault_kind::segmentation;
    case SIGABRT:
        return fault_kind::abort;
    case SIGFPE:
        return fault_kind::floating_point;
    case SIGILL:
        return fault_kind::illegal_instruction;
    case SIGBUS:
        return fault_kind::bus;
    case SIGTRAP:
        return fault_kind::trap;
    default:
        return fault_kind::unknown;
    }
}

/// Format all marker lines up-front with std::format. Allocation and formatting
/// happen here, never inside the signal handler. OOM (or any format failure)
/// degrades to "marker unavailable" instead of calling std::terminate from a
/// noexcept install path.
void build_marker_lines(handler_state &current) noexcept {
    const auto pid = static_cast<unsigned long>(::getpid());
    for (std::size_t index = 0; index < fallback_signals.size(); ++index) {
        auto &line = current.marker_lines[index];
        line.native_code = fallback_signals[index];
        line.size = 0;
        try {
            const std::string text =
                std::format("refrain crash pid={} signal={}\n", pid,
                            fallback_signals[index]);
            line.size = text.size() < line.bytes.size() ? text.size()
                                                        : line.bytes.size();
            std::copy_n(text.begin(), static_cast<std::ptrdiff_t>(line.size),
                        line.bytes.begin());
        } catch (...) {
            // cleanup-only: disable the crash marker and keep signal handling
            // running; formatting a diagnostic inside the signal path is
            // unsafe.
            line.size = 0;
        }
    }
}

extern "C" void fault_trampoline(int signal_number, siginfo_t * /*info*/,
                                 void * /*context*/) {
    auto &current = state();
    const fault_info info{to_kind(signal_number), signal_number};
    if (current.callback != nullptr) {
        current.callback(info, current.context);
    }
    // SA_RESETHAND already restored the default disposition before this handler
    // ran. Returning (instead of raise()+_exit(), which exited normally while
    // the signal was still blocked) lets the faulting instruction re-execute
    // under the default disposition, so the process dies *by signal* and the
    // platform still produces a core dump / minidump.
    //
    // For asynchronous signals the re-raise is unnecessary but harmless: the
    // default disposition is in force again, so a subsequent occurrence of the
    // same fault terminates the process.
}

} // namespace

namespace {

/// Body of `install_fault_handler()`. Deliberately not `noexcept`: the
/// `sigaction` failure path builds a contextual message (`std::string` +
/// `std::error_code::message()`), which allocates. The public entry point is
/// the exception barrier that preserves the platform layer's "returns status,
/// never throws" contract.
[[nodiscard]] auto install_fault_handler_impl(fault_callback callback,
                                              void *context) -> status {
    if (callback == nullptr) {
        return std::unexpected{
            make_error(error_code::invalid_argument, "null fault callback")};
    }
    auto &current = state();
    if (current.installed != 0) {
        current.callback = callback;
        current.context = context;
        return status_ok();
    }

    build_marker_lines(current);

    struct sigaction action{};
    action.sa_sigaction = &fault_trampoline;
    action.sa_flags = SA_SIGINFO | SA_RESETHAND;
    (void)::sigemptyset(&action.sa_mask);

    std::size_t index{0};
    for (; index < fallback_signals.size(); ++index) {
        if (::sigaction(fallback_signals[index], &action,
                        &current.previous[index]) != 0) {
            for (std::size_t rollback = 0; rollback < index; ++rollback) {
                (void)::sigaction(fallback_signals[rollback],
                                  &current.previous[rollback], nullptr);
            }
            return std::unexpected{make_error(
                error_code::mod_error,
                std::string{"sigaction failed: "} +
                    std::error_code{errno, std::generic_category()}.message())};
        }
    }
    current.installed = index;
    current.callback = callback;
    current.context = context;
    return status_ok();
}

} // namespace

auto install_fault_handler(fault_callback callback, void *context) noexcept
    -> status {
    // Exception barrier: keep the platform contract ("no exception escapes")
    // literal even when the OOM hits the error message itself.
    try {
        return install_fault_handler_impl(callback, context);
    } catch (const std::bad_alloc &) {
        return std::unexpected{
            make_error(error_code::out_of_memory, "out of memory")};
    } catch (...) {
        return std::unexpected{
            make_error(error_code::unknown, "unknown error")};
    }
}

void restore_fault_handlers() noexcept {
    auto &current = state();
    for (std::size_t index = 0; index < current.installed; ++index) {
        (void)::sigaction(fallback_signals[index], &current.previous[index],
                          nullptr);
    }
    current.installed = 0;
    current.callback = nullptr;
    current.context = nullptr;
}

auto write_fault_marker(const char *path, const fault_info &info) noexcept
    -> bool {
    if (path == nullptr || *path == '\0') {
        return false;
    }
    const auto &current = state();
    const marker_line *selected = nullptr;
    for (const auto &line : current.marker_lines) {
        if (line.native_code == info.native_code && line.size > 0) {
            selected = &line;
            break;
        }
    }
    if (selected == nullptr) {
        return false; // not one of the armed fatal faults
    }

    int descriptor{-1};
    while ((descriptor = ::open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC,
                                0600)) < 0) {
        if (errno != EINTR) {
            return false; // retry EINTR like the write loop below
        }
    }
    std::size_t written{0};
    while (written < selected->size) {
        const auto chunk = ::write(descriptor, selected->bytes.data() + written,
                                   selected->size - written);
        if (chunk <= 0) {
            if (chunk < 0 && errno == EINTR) {
                continue;
            }
            (void)::close(descriptor);
            return false;
        }
        written += static_cast<std::size_t>(chunk);
    }
    (void)::close(descriptor);
    return true;
}

auto set_fallback_dump_directory(std::string_view /*utf8_directory*/) noexcept
    -> bool {
    // POSIX fault handlers must stay async-signal-safe, and there is no
    // standard native minidump writer. The kernel fallback keeps the
    // async-signal-safe marker; Crashpad is the out-of-process writer on this
    // platform.
    return false;
}

auto native_signal_for(fault_kind kind) noexcept -> int {
    switch (kind) {
    case fault_kind::segmentation:
        return SIGSEGV;
    case fault_kind::abort:
        return SIGABRT;
    case fault_kind::floating_point:
        return SIGFPE;
    case fault_kind::illegal_instruction:
        return SIGILL;
    case fault_kind::bus:
        return SIGBUS;
    case fault_kind::trap:
        return SIGTRAP;
    case fault_kind::unknown:
        return 0;
    }
    return 0;
}

auto process_id() noexcept -> std::uint64_t {
    return static_cast<std::uint64_t>(::getpid());
}

auto process_start_id() -> result<std::uint64_t> {
#if defined(__linux__)
    auto stat{file::read_only_file::open("/proc/self/stat", false)};
    if (!stat) {
        return std::unexpected{stat.error()};
    }
    std::array<char, 4096> buffer{};
    auto count{stat->read(std::as_writable_bytes(std::span{buffer}))};
    if (!count) {
        return std::unexpected{count.error()};
    }
    // comm (field 2) can contain spaces and closing parentheses. The last
    // closing parenthesis precedes state (field 3); starttime is field 22.
    std::string_view fields{buffer.data(), *count};
    auto end{fields.rfind(") ")};
    if (end != std::string_view::npos) {
        fields.remove_prefix(end + 2);
        for (int field{3}; field < 22; ++field) {
            end = fields.find(' ');
            if (end == std::string_view::npos) {
                break;
            }
            fields.remove_prefix(end + 1);
        }
        std::uint64_t ticks{};
        const auto [ptr, ec]{std::from_chars(
            fields.data(), fields.data() + fields.size(), ticks)};
        if (ec == std::errc{} && ptr != fields.data() + fields.size() &&
            *ptr == ' ') {
            return ticks;
        }
    }
    return std::unexpected{
        make_error(error_code::io_error,
                   "cannot read the process start time from /proc/self/stat")};
#else
    return std::unexpected{make_error(error_code::unsupported,
                                      "process start time is unavailable")};
#endif
}

auto process_resident_bytes() noexcept -> std::uint64_t {
#if defined(__linux__)
    try {
        auto status{file::read_only_file::open("/proc/self/status", false)};
        if (!status) {
            return 0;
        }
        std::array<char, 8192> buffer{};
        const auto count{
            status->read(std::as_writable_bytes(std::span{buffer}))};
        if (!count) {
            return 0;
        }
        return parse_procfs_resident_bytes(
            std::string_view{buffer.data(), *count});
    } catch (...) {
        // boundary: allocation failure degrades to an unavailable reading
        return 0;
    }
#else
    return 0;
#endif
}

auto parse_procfs_resident_bytes(std::string_view status) noexcept
    -> std::uint64_t {
#if defined(__linux__)
    constexpr std::string_view label{"VmRSS:"};
    constexpr std::uint64_t bytes_per_kib{1024ULL};
    std::size_t from{0};
    while (from < status.size()) {
        const auto at{status.find(label, from)};
        if (at == std::string_view::npos) {
            return 0;
        }
        if (at != 0 && status[at - 1] != '\n') {
            // Ignore a label embedded in another line, such as "NoVmRSS:".
            from = at + label.size();
            continue;
        }
        const auto line_end{status.find('\n', at + label.size())};
        const auto value_start{at + label.size()};
        std::string_view field{
            status.substr(value_start, line_end == std::string_view::npos
                                           ? std::string_view::npos
                                           : line_end - value_start)};
        const auto first{field.find_first_not_of(" \t")};
        if (first == std::string_view::npos) {
            return 0;
        }
        field.remove_prefix(first);
        std::uint64_t kib{0};
        const auto parsed{
            std::from_chars(field.data(), field.data() + field.size(), kib)};
        if (parsed.ec != std::errc{} || parsed.ptr == field.data()) {
            return 0;
        }
        std::string_view tail{
            parsed.ptr,
            static_cast<std::size_t>(field.data() + field.size() - parsed.ptr)};
        const auto unit{tail.find_first_not_of(" \t")};
        if (unit == std::string_view::npos || unit == 0U) {
            return 0;
        }
        tail.remove_prefix(unit);
        if (!tail.starts_with("kB")) {
            return 0;
        }
        tail.remove_prefix(2);
        if (tail.find_first_not_of(" \t") != std::string_view::npos) {
            return 0;
        }
        if (kib > std::numeric_limits<std::uint64_t>::max() / bytes_per_kib) {
            return 0;
        }
        return kib * bytes_per_kib;
    }
    return 0;
#else
    (void)status;
    return 0;
#endif
}

auto executable_path() -> result<std::string> {
#if defined(__linux__)
    // /proc/self/exe is a symlink to the image the kernel is executing. It
    // resolves symlinks and relative launches for us, and it keeps pointing at
    // the original file when the binary is replaced on disk.
    std::array<char, 4096> buffer{};
    for (;;) {
        const auto length{
            ::readlink("/proc/self/exe", buffer.data(), buffer.size())};
        if (length < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::unexpected{make_error(
                error_code::io_error,
                "failed to read /proc/self/exe for the executable path")};
        }
        if (static_cast<std::size_t>(length) < buffer.size()) {
            return std::string{buffer.data(), static_cast<std::size_t>(length)};
        }
        // The kernel truncates rather than failing when the buffer is too
        // small; a path this long cannot be resolved by growing the buffer, so
        // report it instead of looping forever.
        return std::unexpected{
            make_error(error_code::io_error,
                       "the executable path does not fit in 4096 bytes")};
    }
#else
    return std::unexpected{
        make_error(error_code::unsupported,
                   "the executable path is only resolved on Linux")};
#endif
}

auto process_alive(std::uint64_t pid) noexcept -> bool {
    // kill(pid, 0) performs the permission/existence check without delivering
    // a signal. ESRCH means "no such process"; EPERM means it exists but is
    // owned by another user, which still counts as alive for a stale lock.
    if (pid == 0U ||
        pid > static_cast<std::uint64_t>(std::numeric_limits<pid_t>::max())) {
        return false;
    }
    if (::kill(static_cast<pid_t>(pid), 0) == 0) {
        return true;
    }
    return errno == EPERM;
}

void abort_process() noexcept { std::abort(); }

auto set_environment_variable(std::string_view name, std::string_view value)
    -> status {
    const std::string owned_name{name};
    const std::string owned_value{value};
    if (::setenv(owned_name.c_str(), owned_value.c_str(), 1) != 0) {
        return std::unexpected{make_error(
            error_code::io_error, "failed to set an environment variable")};
    }
    return status_ok();
}

auto unset_environment_variable(std::string_view name) -> status {
    const std::string owned_name{name};
    if (::unsetenv(owned_name.c_str()) != 0) {
        return std::unexpected{make_error(
            error_code::io_error, "failed to unset an environment variable")};
    }
    return status_ok();
}

auto environment_variable(std::string_view name) -> std::optional<std::string> {
    if (name.empty() || name.find('\0') != std::string_view::npos) {
        return std::nullopt;
    }
    const std::string owned_name{name};
    const char *value = std::getenv(owned_name.c_str());
    if (value == nullptr || value[0] == '\0') {
        return std::nullopt;
    }
    return std::string{value};
}

auto stderr_is_terminal() noexcept -> bool {
    return ::isatty(STDERR_FILENO) != 0;
}

auto stdout_is_terminal() noexcept -> bool {
    return ::isatty(STDOUT_FILENO) != 0;
}

auto stdout_terminal_width() noexcept -> std::size_t {
    if (!stdout_is_terminal()) {
        return 0;
    }
    struct winsize window{};
    if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &window) == 0 && window.ws_col > 0) {
        return window.ws_col;
    }
    const auto columns{env_columns()};
    return columns != 0 ? columns : 80U;
}

auto stdout_supports_utf8() noexcept -> bool { return env_utf8_locale(); }

auto set_stderr_binary_mode() noexcept -> bool {
    // POSIX streams do not translate line endings, so a redirected ANSI
    // capture is already byte-exact.
    return true;
}

void trigger_segmentation_fault() noexcept {
    // Genuine null dereference inside the platform layer: the compiler is not
    // allowed to optimize it away, and any installed fault handler sees a real
    // SIGSEGV (which Crashpad needs for a faithful minidump).
    volatile int *invalid_pointer = nullptr;
    *invalid_pointer = 0x5a; // NOLINT
    std::abort();            // defensive: unreachable unless SIGSEGV is blocked
}

} // namespace refrain::platform

#else

// Windows implementation: see src/platform/windows/process.cpp.

#endif // !_WIN32
