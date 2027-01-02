// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/error.hpp>
#include <refrain/core/io.hpp>
#include <refrain/platform/random_access_file.hpp>

#include "support/scratch_directory.hpp"

#include <boost/ut.hpp>

#include <array>
#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>

namespace {

using namespace boost::ut;
namespace fs = std::filesystem;
namespace file = refrain::platform::file;

} // namespace

suite random_access_file_locks = [] {
    "lock refuses truncation before opening"_test = [] {
        const refrain::test_support::scratch_directory scratch;
        const auto path{(scratch.path() / "lock").string()};
        auto created{file::random_access_file::open(
            path, file::open_mode::read_write,
            {.create = true, .truncate = true, .lock = true})};
        expect(!created);
        if (!created) {
            expect(created.error().code ==
                   refrain::error_code::invalid_argument);
        }
        expect(!refrain::core::io::exists(path));

        expect(refrain::core::io::write_text(path, "keep").has_value());
        auto existing{file::random_access_file::open(
            path, file::open_mode::read_write,
            {.create = true, .truncate = true, .lock = true})};
        expect(!existing);
        if (!existing) {
            expect(existing.error().code ==
                   refrain::error_code::invalid_argument);
        }
        expect(refrain::core::io::read_text(path).value_or("") == "keep");
    };

    "shared readers coexist while the writer stays exclusive"_test = [] {
        const refrain::test_support::scratch_directory scratch;
        const auto path{(scratch.path() / "lock").string()};
        auto writer{file::random_access_file::open(
            path, file::open_mode::read_write, {.create = true, .lock = true})};
        expect(writer.has_value());
        if (!writer) {
            return;
        }
        auto blocked{file::random_access_file::open(
            path, file::open_mode::read_only, {.create = true, .lock = true})};
        expect(!blocked);
        if (!blocked) {
            expect(blocked.error().code == refrain::error_code::already_exists);
        }
        const std::array<std::byte, 4> payload{std::byte{'o'}, std::byte{'w'},
                                               std::byte{'n'}, std::byte{'r'}};
        expect(writer->write_at(0, payload).has_value());
        writer = {};

        auto first{file::random_access_file::open(
            path, file::open_mode::read_only, {.create = true, .lock = true})};
        auto second{file::random_access_file::open(
            path, file::open_mode::read_only, {.create = true, .lock = true})};
        expect(first.has_value() && second.has_value());
        if (!first || !second) {
            return;
        }
        auto while_readers{file::random_access_file::open(
            path, file::open_mode::read_write, {.create = true, .lock = true})};
        expect(!while_readers);
        if (!while_readers) {
            expect(while_readers.error().code ==
                   refrain::error_code::already_exists);
        }
        second = {};
        auto one_reader{file::random_access_file::open(
            path, file::open_mode::read_write, {.create = true, .lock = true})};
        expect(!one_reader);
        first = {};
        auto reacquired{file::random_access_file::open(
            path, file::open_mode::read_write, {.create = true, .lock = true})};
        expect(reacquired.has_value());
        expect(refrain::core::io::read_text(path).value_or("") == "ownr");
    };

    "lock rejects hard links without touching either name"_test = [] {
        const refrain::test_support::scratch_directory scratch;
        const auto target{(scratch.path() / "target").string()};
        const auto link{(scratch.path() / "link").string()};
        expect(refrain::core::io::write_text(target, "keep").has_value());
        std::error_code error;
        fs::create_hard_link(fs::path{target}, fs::path{link}, error);
        expect(!error);
        if (error) {
            return;
        }
        auto opened{file::random_access_file::open(
            link, file::open_mode::read_write, {.create = true, .lock = true})};
        expect(!opened);
        if (!opened) {
            expect(opened.error().code ==
                   refrain::error_code::permission_denied);
        }
        expect(refrain::core::io::read_text(target).value_or("") == "keep");
        expect(refrain::core::io::read_text(link).value_or("") == "keep");
    };

    "lock rejects symbolic links without touching the target"_test = [] {
        const refrain::test_support::scratch_directory scratch;
        const auto target{(scratch.path() / "target").string()};
        const auto link{(scratch.path() / "link").string()};
        expect(refrain::core::io::write_text(target, "keep").has_value());
        std::error_code error;
        fs::create_symlink(fs::path{target}, fs::path{link}, error);
        if (error) {
            return;
        }
        auto opened{file::random_access_file::open(
            link, file::open_mode::read_write, {.create = true, .lock = true})};
        expect(!opened);
        expect(refrain::core::io::read_text(target).value_or("") == "keep");
        expect(fs::is_symlink(fs::path{link}));
    };

    "lock rejects non-regular files"_test = [] {
#if defined(__unix__) || defined(__APPLE__)
        auto device_opened{file::random_access_file::open(
            "/dev/null", file::open_mode::read_write, {.lock = true})};
        expect(!device_opened);
        if (!device_opened) {
            expect(device_opened.error().code ==
                   refrain::error_code::permission_denied);
        }
#else
        expect(true) << "SKIPPED: POSIX character-device probe";
#endif
        const refrain::test_support::scratch_directory scratch;
        const auto directory{(scratch.path() / "directory").string()};
        std::error_code error;
        fs::create_directories(fs::path{directory}, error);
        expect(!error);
        auto opened{file::random_access_file::open(
            directory, file::open_mode::read_write,
            {.create = true, .lock = true})};
        expect(!opened);
    };
};
