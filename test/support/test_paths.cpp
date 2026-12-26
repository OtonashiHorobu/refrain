// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include "test_paths.hpp"
#include "scratch_directory.hpp"

#include <refrain/core/io.hpp>
#include <refrain/platform/process.hpp>

#include <boost/ut.hpp>

#include <cstdlib>
#include <string_view>

namespace refrain::test::paths {
namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

[[nodiscard]] auto is_dir(const std::filesystem::path &path) noexcept -> bool {
    std::error_code ec{};
    return std::filesystem::is_directory(path, ec) && !ec;
}

[[nodiscard]] auto is_file(const std::filesystem::path &path) noexcept -> bool {
    std::error_code ec{};
    return std::filesystem::is_regular_file(path, ec) && !ec;
}

[[nodiscard]] auto env_value(const char *name) noexcept -> std::string {
    const char *value = std::getenv(name);
    return value != nullptr && value[0] != '\0' ? std::string{value}
                                                : std::string{};
}

[[nodiscard]] auto absolute_or_empty(const std::filesystem::path &path) noexcept
    -> std::string {
    if (path.empty()) {
        return {};
    }
    std::error_code ec{};
    const auto resolved = std::filesystem::absolute(path, ec);
    return ec ? std::string{} : resolved.string();
}

[[nodiscard]] auto runtime_executable() noexcept -> std::filesystem::path {
    const auto result = platform::executable_path();
    return result ? std::filesystem::path{*result} : std::filesystem::path{};
}

[[nodiscard]] auto runtime_cwd() noexcept -> std::filesystem::path {
    std::error_code ec{};
    const auto result = std::filesystem::current_path(ec);
    return ec ? std::filesystem::path{} : result;
}

// The fixture library's prefix and extension are chosen by CMake for the
// target platform, so match its stem instead of encoding platform suffixes in
// test code.
[[nodiscard]] auto find_module(const std::filesystem::path &directory,
                               std::string_view stem) noexcept -> std::string {
    std::error_code ec{};
    if (!is_dir(directory)) {
        return {};
    }
    const auto plain = std::string{stem};
    const auto prefixed = "lib" + plain;
    for (auto entry = std::filesystem::directory_iterator{directory, ec};
         !ec && entry != std::filesystem::directory_iterator{};
         entry.increment(ec)) {
        const auto name = entry->path().filename().string();
        if ((name.starts_with(plain) || name.starts_with(prefixed)) &&
            is_file(entry->path())) {
            return entry->path().string();
        }
    }
    return {};
}

[[nodiscard]] auto dynamic_module_path(const std::string &root) noexcept
    -> std::string {
    if (root.empty()) {
        return {};
    }
    const auto found =
        find_module(std::filesystem::path{root} / "bin" / "modules",
                    "refrain-test-dynamic-mod");
    return !found.empty() ? found
                          : (std::filesystem::path{root} / "bin" / "modules" /
                             "refrain-test-dynamic-mod.so")
                                .string();
}

[[nodiscard]] auto external_module_path(const std::string &root) noexcept
    -> std::string {
    if (root.empty()) {
        return {};
    }
    const std::filesystem::path base{root};
    for (const auto *subdir : {"lib", "bin"}) {
        if (const auto found =
                find_module(base / subdir, "refrain-test-external-mod");
            !found.empty()) {
            return found;
        }
    }
    return (base / "lib" / "librefrain-test-external-mod.so").string();
}

} // namespace

auto is_source_root(const std::filesystem::path &candidate) noexcept -> bool {
    return is_dir(candidate) && is_file(candidate / "CMakeLists.txt") &&
           is_file(candidate / "test/support/test_paths.hpp") &&
           is_dir(candidate / "content/vanilla");
}

auto find_source_root(const std::filesystem::path &start) noexcept
    -> std::string {
    const auto resolved = absolute_or_empty(start);
    if (resolved.empty()) {
        return {};
    }
    auto dir = std::filesystem::path{resolved};
    for (;;) {
        if (is_source_root(dir)) {
            return dir.string();
        }
        const auto parent = dir.parent_path();
        if (parent == dir || parent.empty()) {
            return {};
        }
        dir = parent;
    }
}

auto derive_build_root(const std::filesystem::path &executable,
                       const std::filesystem::path &cwd) noexcept
    -> std::string {
    if (!executable.empty()) {
        const auto candidate = executable.parent_path().parent_path();
        if (!candidate.empty() &&
            (is_dir(candidate / "bin") || is_dir(candidate / "lib"))) {
            return candidate.string();
        }
    }
    if (!cwd.empty()) {
        for (const auto *relative : {"build/Release", "build"}) {
            const auto candidate = cwd / relative;
            if (is_dir(candidate / "bin")) {
                return candidate.string();
            }
        }
    }
    return {};
}

auto source_root() -> const std::string & {
    static const std::string value = [] {
        if (const auto from_env = env_value("REFRAIN_SOURCE_DIR");
            is_source_root(from_env)) {
            return absolute_or_empty(from_env);
        }
        const auto exe = runtime_executable();
        if (!exe.empty()) {
            if (auto found = find_source_root(exe.parent_path());
                !found.empty()) {
                return found;
            }
        }
        return find_source_root(runtime_cwd());
    }();
    return value;
}

auto build_root() -> const std::string & {
    static const std::string value = [] {
        const auto from_env = env_value("REFRAIN_BUILD_DIR");
        if (is_dir(from_env)) {
            return absolute_or_empty(from_env);
        }
        return derive_build_root(runtime_executable(), runtime_cwd());
    }();
    return value;
}

auto dynamic_module() -> const std::string & {
    static const std::string value = [] {
        if (const auto from_env = env_value("REFRAIN_TEST_DYNAMIC_MOD");
            !from_env.empty()) {
            return from_env;
        }
        return dynamic_module_path(build_root());
    }();
    return value;
}

auto external_module() -> const std::string & {
    static const std::string value = [] {
        if (const auto from_env = env_value("REFRAIN_TEST_EXTERNAL_MOD");
            !from_env.empty()) {
            return from_env;
        }
        return external_module_path(build_root());
    }();
    return value;
}

suite<"support/test-paths"> test_paths_suite = [] {
    "source root resolves from the running binary"_test = [] {
        const auto root{source_root()};
        expect(!root.empty());
        expect(is_source_root(root));
        expect(std::filesystem::path{root}.is_absolute());
    };

    "module fixtures resolve to built libraries"_test = [] {
        expect(is_file(dynamic_module()));
        expect(is_file(external_module()));
        expect(std::filesystem::path{dynamic_module()}.is_absolute());
        expect(std::filesystem::path{external_module()}.is_absolute());
    };

    "source root discovery walks ancestors and rejects incomplete trees"_test =
        [] {
            const refrain::test_support::scratch_directory scratch;
            expect(!is_source_root(scratch.path()));
            expect(find_source_root(scratch.path()).empty());

            const auto checkout = scratch.path() / "checkout";
            std::error_code ec{};
            expect(std::filesystem::create_directories(
                       checkout / "test/support", ec) &&
                   !ec);
            expect(std::filesystem::create_directories(
                       checkout / "content/vanilla", ec) &&
                   !ec);
            expect(refrain::core::io::write_text(
                       (checkout / "CMakeLists.txt").string(), "project")
                       .has_value());
            expect(!is_source_root(checkout));
            expect(refrain::core::io::write_text(
                       (checkout / "test/support/test_paths.hpp").string(),
                       "// marker")
                       .has_value());
            expect(is_source_root(checkout));

            const auto binary_dir =
                checkout / "build/Release/bin/refrain-tests-mod";
            expect(std::filesystem::create_directories(binary_dir, ec) && !ec);
            expect(find_source_root(binary_dir) == absolute_or_empty(checkout));
        };

    "build root derives from the executable or the working directory"_test =
        [] {
            const refrain::test_support::scratch_directory scratch;
            const auto build = scratch.path() / "build/Release";
            std::error_code ec{};
            expect(std::filesystem::create_directories(build / "bin", ec) &&
                   !ec);
            expect(std::filesystem::create_directories(build / "lib", ec) &&
                   !ec);
            expect(derive_build_root(build / "bin/refrain-tests",
                                     scratch.path()) == build.string());
            expect(derive_build_root({}, {}).empty());
        };

    "module lookup finds fixture libraries without platform suffixes"_test =
        [] {
            expect(dynamic_module_path({}).empty());
            expect(external_module_path({}).empty());
            const refrain::test_support::scratch_directory scratch;
            const auto build = scratch.path() / "build/Release";
            std::error_code ec{};
            expect(std::filesystem::create_directories(build / "bin/modules",
                                                       ec) &&
                   !ec);
            expect(std::filesystem::create_directories(build / "lib", ec) &&
                   !ec);
            const auto dynamic =
                build / "bin/modules/refrain-test-dynamic-mod.so";
            const auto external =
                build / "lib/librefrain-test-external-mod.dylib";
            expect(refrain::core::io::write_text(dynamic.string(), "module")
                       .has_value());
            expect(refrain::core::io::write_text(external.string(), "module")
                       .has_value());
            expect(dynamic_module_path(build.string()) == dynamic.string());
            expect(external_module_path(build.string()) == external.string());
        };
};

} // namespace refrain::test::paths
