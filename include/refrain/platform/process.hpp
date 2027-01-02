// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/error.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace refrain::platform {

// Process-level primitives: identity, fatal-fault capture and crash markers.
//
// This is the only layer allowed to call signal/exception/fd APIs
// (`sigaction`, `raise`, `SetUnhandledExceptionFilter`, `open`/`write`, ...).
// Kernel code (e.g. the crash reporter) depends on these abstractions only.

enum class fault_kind : unsigned char {
    segmentation = 0,
    abort,
    floating_point,
    illegal_instruction,
    bus,
    trap,
    unknown,
};

struct fault_info {
    fault_kind kind{fault_kind::unknown};
    /// Raw native signal/exception code (POSIX signal number; Windows
    /// NTSTATUS). Diagnostics only: never branch on it portably.
    int native_code{0};
};

/// Fatal-fault callback. **Must be async-signal-safe**: no allocation, no
/// locks, no logging, only plain writes/atomics. After the callback returns the
/// platform re-executes the fault under the restored default disposition (POSIX
/// `SA_RESETHAND`), so the process terminates *by signal* and still produces a
/// core dump / Crashpad minidump.
using fault_callback = void (*)(const fault_info &info, void *context) noexcept;

/// Install the callback for fatal faults (SIGSEGV/SIGABRT/SIGFPE/SIGILL/SIGBUS/
/// SIGTRAP on POSIX; unhandled SEH exceptions on Windows). On Windows this is
/// the fallback when Crashpad is not installed and chains to the previous
/// top-level filter, so Crashpad still receives the fault.
[[nodiscard]] auto install_fault_handler(fault_callback callback,
                                         void *context) noexcept -> status;

/// Restore the previous fault disposition (idempotent).
void restore_fault_handlers() noexcept;

/// Async-signal-safe: append one human-readable crash line to `path`
/// (`refrain crash pid=<n> signal=<n>`). `path` must be null-terminated and
/// stable for the lifetime of the handler (callers keep a static buffer).
/// Returns false when the marker is unavailable for this platform or the fault
/// is not one of the armed ones. Windows writes the same line through a
/// stack buffer + `WriteFile` in the unhandled-exception filter.
[[nodiscard]] auto write_fault_marker(const char *path,
                                      const fault_info &info) noexcept -> bool;

/// Directory for the platform-native dump written by the fallback crash
/// handler when no out-of-process reporter is attached.
///
/// Windows: the unhandled-exception filter writes one `.dmp` minidump per fatal
/// fault into `utf8_directory` through dbghelp (loaded at configuration time),
/// in addition to whatever the marker callback writes. The directory must
/// already exist; a path that is empty or does not fit the fixed static buffer
/// disables the minidump fallback and returns false.
///
/// POSIX: no native minidump writer exists, so the function records nothing and
/// returns false; the async-signal-safe marker callback remains the fallback.
///
/// The call is made during startup, never from the fault handler itself, so
/// it may allocate internally; the fault handler only reads the prepared state.
[[nodiscard]] auto
set_fallback_dump_directory(std::string_view utf8_directory) noexcept -> bool;

/// Native signal/exception code for a portable fault kind (diagnostics/tests;
/// 0 when the platform has no mapping).
[[nodiscard]] auto native_signal_for(fault_kind kind) noexcept -> int;

[[nodiscard]] auto process_id() noexcept -> std::uint64_t;

/// Kernel start identity of this process for diagnostics alongside its PID.
/// Linux counts ticks since boot; Windows uses the creation FILETIME. Neither
/// is a lease: a held native lock, not the record, decides ownership.
[[nodiscard]] auto process_start_id() -> result<std::uint64_t>;

/// Resident set size of this process in bytes, or 0 when the host cannot
/// report it.
///
/// Linux reads `VmRSS` from `/proc/self/status` under an 8 KiB read cap and
/// validates the parsed value. Windows queries the current process's working
/// set through `GetProcessMemoryInfo`. Other POSIX hosts report 0. A zero
/// result always means no reading is available, never a zero-byte process, so
/// callers treat it as an unknown memory sample.
[[nodiscard]] auto process_resident_bytes() noexcept -> std::uint64_t;

/// Parse `VmRSS` from a bounded procfs status snapshot into bytes, or 0 when
/// the field is absent, malformed or overflows.
///
/// Linux uses this parser on the buffer read by `process_resident_bytes`.
/// Windows and POSIX hosts without procfs have no status text to parse and
/// return 0. Exposed so the bounded parser can be tested with synthetic input.
[[nodiscard]] auto parse_procfs_resident_bytes(std::string_view status) noexcept
    -> std::uint64_t;

/// Set and clear an environment variable for the current process.
///
/// The platform layer owns the environment API so callers never branch on the
/// operating system. Names and values are UTF-8; an empty value sets an empty
/// variable (use `unset_environment_variable` to remove it). A failure returns
/// `io_error` with the operating-system message.
[[nodiscard]] auto set_environment_variable(std::string_view name,
                                            std::string_view value) -> status;
[[nodiscard]] auto unset_environment_variable(std::string_view name) -> status;

/// Read an environment variable as UTF-8.
///
/// Returns an empty optional when the variable is unset or empty. On Windows
/// the wide environment API is used so non-ASCII values are not mangled by the
/// active ANSI code page.
[[nodiscard]] auto environment_variable(std::string_view name)
    -> std::optional<std::string>;

/// True when standard error is attached to an interactive terminal.
///
/// The console log sink uses this to keep its output plain when stderr is
/// redirected to a file or a pipe, which is how CI and scripts capture it;
/// colour must never leak into those streams by default. The query is a
/// side-effect free probe that never fails: POSIX asks
/// `isatty(STDERR_FILENO)`, Windows asks `_isatty(_fileno(stderr))`.
[[nodiscard]] auto stderr_is_terminal() noexcept -> bool;

/// True when standard output is attached to an interactive terminal.
///
/// The startup banner uses this to keep redirected stdout plain in `auto`
/// mode. POSIX asks `isatty(STDOUT_FILENO)`, Windows asks
/// `_isatty(_fileno(stdout))`.
[[nodiscard]] auto stdout_is_terminal() noexcept -> bool;

/// Usable width of standard output in columns, or 0 when no width is known.
///
/// POSIX asks `ioctl(STDOUT_FILENO, TIOCGWINSZ)` and falls back to `COLUMNS`
/// and 80 on a terminal; Windows asks `GetConsoleScreenBufferInfo` and falls
/// back to `COLUMNS` and 80 on a console. A redirected stream returns 0 so
/// callers pick a non-wrapping fallback instead of assuming a width.
[[nodiscard]] auto stdout_terminal_width() noexcept -> std::size_t;

/// True when standard output can display the UTF-8 half-block banner.
///
/// POSIX checks the UTF-8 locale environment (`LC_ALL`, `LC_CTYPE`, `LANG`)
/// without calling `setlocale`, keeping the process locale untouched. Windows
/// checks the console output code page (CP_UTF8) and, for redirected output,
/// the UTF-8 locale environment. When the capability is unknown the answer is
/// false, so the plain ASCII wordmark is used instead of mojibake.
[[nodiscard]] auto stdout_supports_utf8() noexcept -> bool;

/// Put standard error into byte-exact mode for a redirected ANSI capture.
///
/// Windows runs CRT streams in text mode, which would translate the "\r\n"
/// line ending the formatter already emits into "\r\r\n". The console log
/// sink calls this before it writes escape sequences to a redirected stream.
/// POSIX streams have no text translation, so the function reports success
/// without doing anything. Returns false when the mode cannot be changed; the
/// caller still writes, only without the byte-exact guarantee.
[[nodiscard]] auto set_stderr_binary_mode() noexcept -> bool;

/// Absolute path of the running executable, as a UTF-8 string.
///
/// The path is resolved by the operating system, not from `argv[0]`: a
/// launcher may pass a bare name, a relative path or a symlink. First-run
/// discovery uses it to find the composition and the installed game data next
/// to the binary, so a server started from an arbitrary working directory keeps
/// working. Fails with `io_error` when the OS cannot report the path and with
/// `unsupported` on a POSIX host without `/proc`.
[[nodiscard]] auto executable_path() -> result<std::string>;

/// Best-effort liveness probe for another process id (stale-lock detection).
///
/// POSIX: `kill(pid, 0)` — false when the process does not exist (ESRCH), true
/// when it exists or exists but is owned by another user (EPERM). Windows:
/// `OpenProcess` + `GetExitCodeProcess` — false only when the pid names no
/// process; a process the caller may not open, such as one owned by another
/// account or a protected process, counts as alive. The result is advisory
/// only and never a security decision. A caller that has no usable pid at all
/// falls back to the age of the owner record instead of this probe.
[[nodiscard]] auto process_alive(std::uint64_t pid) noexcept -> bool;

[[noreturn]] void abort_process() noexcept;

/// Cause a genuine segmentation fault to exercise the installed handler
/// (CI crash smoke). Deliberately undefined behaviour, kept inside the platform
/// layer; UBSan builds are expected to flag it.
[[noreturn]] void trigger_segmentation_fault() noexcept;

} // namespace refrain::platform
