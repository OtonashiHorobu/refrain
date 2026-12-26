// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <platform/file_staging.hpp>
#include <refrain/core/io.hpp>
#include <refrain/platform/file.hpp>
#include <refrain/platform/process.hpp>

#include <boost/ut.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <windows.h>

#include <aclapi.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

namespace {
using namespace boost::ut;

namespace fs = std::filesystem;

/// Unique scratch file under the platform temp directory.
class scratch_file {
  public:
    explicit scratch_file(std::string name)
        : path_{fs::path{refrain::platform::file::temp_directory()} /
                (std::move(name) + "-pid" +
                 std::to_string(refrain::platform::process_id()))} {
        std::error_code error;
        (void)fs::remove(path_, error);
    }

    scratch_file(const scratch_file &) = delete;
    scratch_file &operator=(const scratch_file &) = delete;

    ~scratch_file() {
        std::error_code error;
        (void)fs::remove(path_, error);
    }

    [[nodiscard]] auto path() const -> const fs::path & { return path_; }

    [[nodiscard]] auto read_text() const -> std::string {
        std::ifstream in{path_, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{in},
                           std::istreambuf_iterator<char>{}};
    }

  private:
    fs::path path_;
};

/// Isolated scratch directory so staging-entry checks never observe files from
/// other processes sharing the platform temp directory.
class scratch_directory {
  public:
    explicit scratch_directory(std::string name)
        : path_{fs::path{refrain::platform::file::temp_directory()} /
                (std::move(name) + "-pid" +
                 std::to_string(refrain::platform::process_id()))} {
        std::error_code error;
        (void)fs::remove_all(path_, error);
        (void)fs::create_directories(path_, error);
    }

    scratch_directory(const scratch_directory &) = delete;
    scratch_directory &operator=(const scratch_directory &) = delete;

    ~scratch_directory() {
        std::error_code error;
        (void)fs::remove_all(path_, error);
    }

    [[nodiscard]] auto path() const -> const fs::path & { return path_; }

    [[nodiscard]] auto read_text(const fs::path &file) const -> std::string {
        std::ifstream in{file, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{in},
                           std::istreambuf_iterator<char>{}};
    }

  private:
    fs::path path_;
};

[[nodiscard]] auto entries_in(const fs::path &directory) -> std::size_t {
    std::error_code error;
    std::size_t count{0};
    for (const auto &entry : fs::directory_iterator{directory, error}) {
        (void)entry;
        ++count;
    }
    expect(!error);
    return count;
}

/// Fixed umask scope for exact mode assertions; no-op on Windows where POSIX
/// umask does not apply. Restores the previous value even when expectations
/// fail.
#if defined(_WIN32)
struct umask_guard {
    explicit umask_guard(int) noexcept {}
};
#else
struct umask_guard {
    explicit umask_guard(mode_t value) noexcept : previous{::umask(value)} {}
    ~umask_guard() { (void)::umask(previous); }

    mode_t previous;
};
#endif

/// Scripted staging suffixes for deterministic collision coverage. The
/// generator returns the script in order, repeating its last entry once the
/// script is exhausted so tests can force collision exhaustion.
[[nodiscard]] auto scripted_suffixes(std::vector<std::string_view> script,
                                     std::size_t &calls)
    -> refrain::platform::file::detail::staging_suffix_source {
    return
        [script = std::move(script),
         &calls]() mutable -> refrain::platform::file::detail::staging_suffix {
            const auto index = calls++;
            if (!script.empty()) {
                const auto position =
                    index < script.size() ? index : script.size() - 1U;
                return refrain::platform::file::native_string(script[position]);
            }
            return refrain::platform::file::native_string(".tmp.unused");
        };
}

constexpr std::string_view sample_text = "atomic replacement payload";

[[nodiscard]] auto as_bytes(std::string_view text) -> std::vector<std::byte> {
    const auto view =
        std::as_bytes(std::span<const char>{text.data(), text.size()});
    return std::vector<std::byte>{view.begin(), view.end()};
}

suite<"platform/file"> file_tests = [] {
    "platform/file: atomic_replace writes a new file"_test = [] {
        const scratch_file file{"refrain-platform-file-new.txt"};
        const auto bytes = as_bytes(sample_text);
        expect(static_cast<bool>(refrain::platform::file::atomic_replace(
            file.path().string(), bytes)));
        expect(fs::is_regular_file(file.path()));
        expect(file.read_text() == sample_text);
    };

    "platform/file: atomic_replace overwrites existing content"_test = [] {
        const scratch_file file{"refrain-platform-file-overwrite.txt"};
        expect(static_cast<bool>(refrain::platform::file::atomic_replace(
            file.path().string(), as_bytes("old"))));
        expect(static_cast<bool>(refrain::platform::file::atomic_replace(
            file.path().string(), as_bytes("new-and-longer-content"))));
        expect(file.read_text() == "new-and-longer-content");
    };

    "platform/file: empty path is rejected"_test = [] {
        const auto replaced = refrain::platform::file::atomic_replace(
            "", std::span<const std::byte>{});
        expect(!replaced.has_value());
        if (!replaced.has_value()) {
            expect(static_cast<int>(replaced.error().code) ==
                   static_cast<int>(refrain::error_code::invalid_argument));
        }
    };

    "platform/file: missing parent directory is io_error and leaves no temp"_test =
        [] {
            const fs::path directory =
                fs::path{refrain::platform::file::temp_directory()} /
                ("refrain-platform-file-missing-dir-pid" +
                 std::to_string(refrain::platform::process_id()));
            std::error_code error;
            (void)fs::remove_all(directory, error);
            const fs::path target = directory / "file.txt";

            const auto replaced = refrain::platform::file::atomic_replace(
                target.string(), as_bytes("data"));
            expect(!replaced.has_value());
            if (!replaced.has_value()) {
                expect(static_cast<int>(replaced.error().code) ==
                       static_cast<int>(refrain::error_code::io_error));
            }
            expect(!fs::exists(target));
        };

    "platform/file: temp_directory exists and is a directory"_test = [] {
        const auto directory = refrain::platform::file::temp_directory();
        expect(!directory.empty());
        std::error_code error;
        expect(fs::is_directory(fs::path{directory}, error));
    };

    // The temp-name sequence must be safe under concurrency. Concurrent
    // replacements of the same target must all succeed, leave exactly the
    // target file behind and end with one of the written payloads (never
    // interleaved content).
    "platform/file: concurrent atomic_replace stays consistent"_test = [] {
        const fs::path directory =
            fs::path{refrain::platform::file::temp_directory()} /
            ("refrain-platform-file-concurrent-pid" +
             std::to_string(refrain::platform::process_id()));
        std::error_code error;
        (void)fs::remove_all(directory, error);
        (void)fs::create_directories(directory, error);
        const fs::path target = directory / "shared.txt";

        constexpr int thread_count{4};
        constexpr int iterations{50};
        std::atomic<int> failures{0};
        std::vector<std::thread> writers{};
        writers.reserve(thread_count);
        for (int thread = 0; thread < thread_count; ++thread) {
            writers.emplace_back([&target, &failures, thread] {
                for (int iteration = 0; iteration < iterations; ++iteration) {
                    const std::string payload{"payload-" +
                                              std::to_string(thread) + "-" +
                                              std::to_string(iteration)};
                    if (!refrain::platform::file::atomic_replace(
                            target.string(), as_bytes(payload))) {
                        failures.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            });
        }
        for (auto &writer : writers) {
            writer.join();
        }

        expect(failures.load(std::memory_order_relaxed) == 0);
        std::ifstream in{target, std::ios::binary};
        const std::string text{std::istreambuf_iterator<char>{in},
                               std::istreambuf_iterator<char>{}};
        expect(text.starts_with("payload-"));

        // No leftover temp files (a duplicate name would leave one behind).
        std::size_t entries{0};
        for (const auto &entry : fs::directory_iterator{directory, error}) {
            expect(entry.path() == target);
            ++entries;
        }
        expect(entries == 1U);
        (void)fs::remove_all(directory, error);
    };

    // A symlink at the destination is replaced as a directory entry, not
    // followed: the link's target keeps its bytes and its permissions.
    "platform/file: atomic_replace replaces a symlink target without writing through it"_test =
        [] {
            // A fixed umask makes the created mode exact and independent of the
            // ambient test process state; 022 yields 0644 from 0666.
            const umask_guard guard{022};
            const scratch_directory directory{
                "refrain-platform-file-symlink-target"};
            const fs::path victim{directory.path() / "victim.txt"};
            const fs::path link{directory.path() / "link.txt"};
            expect(static_cast<bool>(refrain::platform::file::atomic_replace(
                victim.string(), as_bytes("victim-payload"))));
#if !defined(_WIN32)
            std::error_code chmod_error;
            fs::permissions(victim,
                            fs::perms::owner_read | fs::perms::owner_write,
                            fs::perm_options::replace, chmod_error);
            expect(!chmod_error);
#endif
            std::error_code error;
            fs::create_symlink(victim, link, error);
            if (error) {
                return; // no symlink support/privilege on this host
            }

            expect(static_cast<bool>(refrain::platform::file::atomic_replace(
                link.string(), as_bytes("new-payload"))));
            expect(fs::is_regular_file(link));
            expect(directory.read_text(link) == "new-payload");
            expect(directory.read_text(victim) == "victim-payload");
#if !defined(_WIN32)
            // Only a regular target's mode is preserved. The symlink's own
            // 0777 mode and its 0600 victim mode must not be copied onto the
            // new regular file, which uses 0666 & ~022 = 0644.
            struct stat status{};
            expect(::stat(victim.c_str(), &status) == 0);
            expect((status.st_mode & 0777) == 0600);
            expect(::stat(link.c_str(), &status) == 0);
            expect((status.st_mode & 0777) == 0644);
#endif
            std::size_t entries{0};
            for (const auto &entry :
                 fs::directory_iterator{directory.path(), error}) {
                ++entries;
                expect(!entry.path().filename().string().starts_with(".tmp."));
            }
            expect(entries == 2U);
        };

    // Deterministic collisions: a live symlink, a dangling symlink and a
    // regular file at consecutive staging names must all be skipped, leaving
    // their targets and bytes untouched until a free name is created.
    "platform/file: atomic_replace skips live and dangling staging symlink collisions"_test =
        [] {
            const scratch_directory directory{
                "refrain-platform-file-staging-collisions"};
            const fs::path victim{directory.path() / "victim.txt"};
            const fs::path dangling_target{directory.path() / "absent.txt"};
            const fs::path target{directory.path() / "target.txt"};
            expect(static_cast<bool>(refrain::platform::file::atomic_replace(
                victim.string(), as_bytes("victim-payload"))));

            std::error_code error;
            const fs::path live_link{directory.path() / "target.txt.tmp-live"};
            const fs::path dangling_link{directory.path() /
                                         "target.txt.tmp-dangling"};
            const fs::path existing_staging{directory.path() /
                                            "target.txt.tmp-file"};
            fs::create_symlink(victim, live_link, error);
            fs::create_symlink(dangling_target, dangling_link, error);
            expect(refrain::core::io::write_text(existing_staging.string(),
                                                 "existing-staging")
                       .has_value());
            if (error) {
                return; // no symlink support/privilege on this host
            }

            std::size_t calls{0};
            const auto replaced{
                refrain::platform::file::detail::atomic_replace_with_suffix(
                    target.string(), as_bytes("target-payload"),
                    scripted_suffixes({".tmp-live", ".tmp-dangling",
                                       ".tmp-file", ".tmp-free"},
                                      calls))};
            expect(static_cast<bool>(replaced));
            expect(calls == 4U);
            expect(fs::is_regular_file(target));
            expect(directory.read_text(target) == "target-payload");
            expect(directory.read_text(victim) == "victim-payload");
            expect(directory.read_text(existing_staging) == "existing-staging");
            expect(!fs::exists(dangling_target, error));
            expect(fs::is_symlink(live_link, error) &&
                   fs::read_symlink(live_link, error) == victim);
            expect(fs::is_symlink(dangling_link, error) &&
                   fs::read_symlink(dangling_link, error) == dangling_target);
            expect(
                !fs::exists(directory.path() / "target.txt.tmp-free", error));
            expect(entries_in(directory.path()) == 5U);
        };

    // Exhausting the bounded collision retry must fail closed without writing
    // through the colliding symlink or leaving a staging file behind.
    "platform/file: atomic_replace reports exhausted staging name collisions"_test =
        [] {
            const scratch_directory directory{
                "refrain-platform-file-staging-exhausted"};
            const fs::path victim{directory.path() / "victim.txt"};
            const fs::path target{directory.path() / "target.txt"};
            expect(static_cast<bool>(refrain::platform::file::atomic_replace(
                victim.string(), as_bytes("victim-payload"))));

            std::error_code error;
            const fs::path live_link{directory.path() / "target.txt.tmp-live"};
            fs::create_symlink(victim, live_link, error);
            if (error) {
                return; // no symlink support/privilege on this host
            }

            std::size_t calls{0};
            const auto replaced{
                refrain::platform::file::detail::atomic_replace_with_suffix(
                    target.string(), as_bytes("target-payload"),
                    scripted_suffixes({".tmp-live"}, calls))};
            expect(!replaced);
            if (!replaced) {
                expect(replaced.error().code == refrain::error_code::io_error);
                expect(replaced.error().message.contains(
                    "too many staging name collisions"));
            }
            expect(calls == 32U);
            expect(!fs::exists(target, error));
            expect(directory.read_text(victim) == "victim-payload");
            expect(fs::is_symlink(live_link, error));
            expect(entries_in(directory.path()) == 2U);
        };

#if !defined(_WIN32)
    // ELOOP from a symlink loop in an intermediate parent component is a
    // target-path error, not a staging name collision: fail on the first
    // attempt with the OS diagnostic rather than retrying 32 times.
    "platform/file: atomic_replace does not retry a parent symlink loop"_test =
        [] {
            const scratch_directory directory{
                "refrain-platform-file-parent-loop"};
            const fs::path loop{directory.path() / "loop"};
            std::error_code error;
            fs::create_symlink(loop, loop, error);
            if (error) {
                return; // no symlink support/privilege on this host
            }
            std::size_t calls{0};
            const auto replaced{
                refrain::platform::file::detail::atomic_replace_with_suffix(
                    (loop / "target.txt").string(), as_bytes("payload"),
                    scripted_suffixes({".tmp-first"}, calls))};
            expect(!replaced);
            if (!replaced) {
                expect(replaced.error().code == refrain::error_code::io_error);
                expect(!replaced.error().message.contains(
                    "too many staging name collisions"));
            }
            expect(calls == 1U);
        };
#endif

#if !defined(_WIN32)
    // Replacing an existing file must keep its permissions (a 0600
    // config/token file must not be widened by the default create mode).
    "platform/file: atomic_replace preserves existing permissions"_test = [] {
        const scratch_file file{"refrain-platform-file-perms.txt"};
        expect(static_cast<bool>(refrain::platform::file::atomic_replace(
            file.path().string(), as_bytes("secret"))));
        std::error_code error;
        fs::permissions(file.path(),
                        fs::perms::owner_read | fs::perms::owner_write,
                        fs::perm_options::replace, error);
        expect(!error);

        expect(static_cast<bool>(refrain::platform::file::atomic_replace(
            file.path().string(), as_bytes("secret-v2"))));
        const auto status = fs::status(file.path(), error);
        expect(!error);
        expect((status.permissions() & fs::perms::group_all) ==
               fs::perms::none);
        expect((status.permissions() & fs::perms::others_all) ==
               fs::perms::none);
        expect(file.read_text() == "secret-v2");
    };

    // Umask behaviour: a *new* file must obey the process umask rather than a
    // fixed mode that bypasses it (077 => expected 0600). umask() is
    // process-wide, so save it and restore it from a scope guard; Boost.UT
    // records failures without unwinding, so a plain trailing umask() call
    // would be skipped on an early return.
    "platform/file: atomic_replace honours the umask for a new file"_test = [] {
        const scratch_file file{"refrain-platform-file-umask.txt"};
        const umask_guard guard{077};

        expect(static_cast<bool>(refrain::platform::file::atomic_replace(
            file.path().string(), as_bytes("private"))));
        struct stat status{};
        expect(::stat(file.path().c_str(), &status) == 0);
        expect((status.st_mode & 0777) == 0600);
    };
#endif

    // The read handle performs the open and the type check in one step. These
    // tests cover the observable contract: a symlink is refused atomically by
    // the open (never a status query followed by a path open), and a FIFO is
    // rejected without blocking.
    "platform/file: read handle reads a regular file"_test = [] {
        const scratch_file file{"refrain-platform-read-regular.txt"};
        expect(static_cast<bool>(refrain::platform::file::atomic_replace(
            file.path().string(), as_bytes(sample_text))));

        auto handle{refrain::platform::file::read_only_file::open(
            file.path().string(), /*follow_symlink=*/true)};
        expect(handle.has_value());
        if (!handle) {
            return;
        }
        expect(handle->valid());
        expect(handle->size() ==
               static_cast<std::uint64_t>(sample_text.size()));

        std::vector<std::byte> bytes(sample_text.size());
        expect(handle->read(std::span<std::byte>{bytes}).has_value());
        expect(bytes == as_bytes(sample_text));
        // A read at end of file reports zero bytes.
        const auto tail{handle->read(std::span<std::byte>{bytes})};
        expect(tail.has_value() && *tail == std::size_t{0});

        const auto missing{refrain::platform::file::read_only_file::open(
            (file.path().parent_path() / "refrain-platform-read-missing.txt")
                .string(),
            /*follow_symlink=*/true)};
        expect(!missing.has_value());
        if (!missing) {
            expect(missing.error().code == refrain::error_code::io_error);
        }
        const auto empty{refrain::platform::file::read_only_file::open(
            "", /*follow_symlink=*/true)};
        expect(!empty.has_value());
        if (!empty) {
            expect(empty.error().code == refrain::error_code::invalid_argument);
        }
    };

    "platform/file: read handle refuses a symlink unless following is asked"_test =
        [] {
            const scratch_file target{"refrain-platform-read-target.txt"};
            expect(static_cast<bool>(refrain::platform::file::atomic_replace(
                target.path().string(), as_bytes("target-payload"))));
            const fs::path link{
                target.path().parent_path() /
                ("refrain-platform-read-link-pid" +
                 std::to_string(refrain::platform::process_id()) + ".txt")};
            std::error_code error;
            (void)fs::remove(link, error);
            fs::create_symlink(target.path(), link, error);
            if (error) {
                return; // no symlink support/privilege on this host
            }

            const auto refused{refrain::platform::file::read_only_file::open(
                link.string(), /*follow_symlink=*/false)};
            expect(!refused.has_value());
            if (!refused) {
                expect(refused.error().code ==
                       refrain::error_code::permission_denied);
            }

            auto allowed{refrain::platform::file::read_only_file::open(
                link.string(), /*follow_symlink=*/true)};
            expect(allowed.has_value());
            if (allowed) {
                std::vector<std::byte> bytes(64);
                const auto count{allowed->read(std::span<std::byte>{bytes})};
                expect(count.has_value());
                if (count) {
                    bytes.resize(*count);
                    expect(bytes == as_bytes("target-payload"));
                }
            }
            (void)fs::remove(link, error);
        };

#if !defined(_WIN32)
    // Opening a FIFO read-only blocks until a writer appears unless the open is
    // non-blocking. The handle must reject the FIFO instead of hanging; if this
    // call ever blocks, the test suite itself hangs, which is the failure mode
    // the non-blocking open exists to prevent.
    "platform/file: read handle rejects a FIFO without blocking"_test = [] {
        const fs::path directory{
            fs::path{refrain::platform::file::temp_directory()} /
            ("refrain-platform-read-fifo-pid" +
             std::to_string(refrain::platform::process_id()))};
        std::error_code error;
        (void)fs::remove_all(directory, error);
        fs::create_directories(directory, error);
        const fs::path fifo{directory / "pipe"};
        if (::mkfifo(fifo.c_str(), 0600) != 0) {
            (void)fs::remove_all(directory, error);
            return;
        }
        const auto rejected{refrain::platform::file::read_only_file::open(
            fifo.string(), /*follow_symlink=*/false)};
        expect(!rejected.has_value());
        if (!rejected) {
            expect(rejected.error().code == refrain::error_code::io_error);
        }
        (void)fs::remove_all(directory, error);
    };
#endif

    // The owner-private contract is enforced against the real permission
    // state: a directory that another local account can read is rejected, and
    // create_private_directory() is what makes the same directory private.
    "platform/file: owner-private check rejects a non-private directory"_test =
        [] {
            const fs::path directory{
                fs::path{refrain::platform::file::temp_directory()} /
                ("refrain-platform-private-dir-pid" +
                 std::to_string(refrain::platform::process_id()))};
            std::error_code error;
            (void)fs::remove_all(directory, error);
            fs::create_directories(directory, error);
            expect(!error);
            if (error) {
                return;
            }
            // A directory that does not exist is never owner-private.
            expect(!refrain::platform::file::is_owner_private_directory(
                (directory / "missing").string()));

        // Make the directory readable by group/other accounts. On Windows
        // the equivalent is an explicit Everyone ACE: default ACLs inherit
        // SYSTEM/Administrators (accepted like POSIX root) and may already
        // be owner-only for the creating user.
#if defined(_WIN32)
            {
                PSID everyone{nullptr};
                SID_IDENTIFIER_AUTHORITY world{SECURITY_WORLD_SID_AUTHORITY};
                expect(::AllocateAndInitializeSid(&world, 1, SECURITY_WORLD_RID,
                                                  0, 0, 0, 0, 0, 0, 0,
                                                  &everyone) != 0);
                if (everyone != nullptr) {
                    EXPLICIT_ACCESSW entry{};
                    entry.grfAccessPermissions = FILE_GENERIC_READ;
                    entry.grfAccessMode = GRANT_ACCESS;
                    entry.grfInheritance = NO_INHERITANCE;
                    entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
                    entry.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
                    entry.Trustee.ptstrName =
                        reinterpret_cast<LPWSTR>(everyone);
                    PACL acl{nullptr};
                    expect(::SetEntriesInAclW(1, &entry, nullptr, &acl) ==
                           ERROR_SUCCESS);
                    if (acl != nullptr) {
                        const auto *const path_text{directory.c_str()};
                        expect(::SetNamedSecurityInfoW(
                                   const_cast<LPWSTR>(path_text),
                                   SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                   nullptr, nullptr, acl,
                                   nullptr) == ERROR_SUCCESS);
                        (void)::LocalFree(acl);
                    }
                    ::FreeSid(everyone);
                }
            }
#else
            fs::permissions(directory,
                            fs::perms::owner_all | fs::perms::group_read |
                                fs::perms::group_exec | fs::perms::others_read |
                                fs::perms::others_exec,
                            fs::perm_options::replace, error);
            expect(!error);
#endif
            expect(!refrain::platform::file::is_owner_private_directory(
                directory.string()));

            // create_private_directory() restricts it in place (it exists
            // already), and the check then accepts it.
            expect(static_cast<bool>(
                refrain::platform::file::create_private_directory(
                    directory.string())));
            expect(refrain::platform::file::is_owner_private_directory(
                directory.string()));
            (void)fs::remove_all(directory, error);
        };
};

} // namespace
