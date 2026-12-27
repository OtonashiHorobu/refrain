// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include "test_paths.hpp"
#include "scratch_directory.hpp"

#include <refrain/core/io.hpp>
#include <refrain/platform/file.hpp>
#include <refrain/platform/process.hpp>

#include <boost/ut.hpp>

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace refrain::test::paths {
namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

[[nodiscard]] auto to_utf8(const std::filesystem::path &path) -> std::string {
    const auto utf8 = path.u8string();
    return std::string{utf8.begin(), utf8.end()};
}

[[nodiscard]] auto from_utf8(std::string_view path) -> std::filesystem::path {
    return platform::file::native_path(path);
}

[[nodiscard]] auto is_dir(const std::filesystem::path &path) -> bool {
    std::error_code ec{};
    return std::filesystem::is_directory(path, ec) && !ec;
}

[[nodiscard]] auto is_file(const std::filesystem::path &path) -> bool {
    std::error_code ec{};
    return std::filesystem::is_regular_file(path, ec) && !ec;
}

[[nodiscard]] auto absolute_or_empty(const std::filesystem::path &path)
    -> std::string {
    if (path.empty()) {
        return {};
    }
    std::error_code ec{};
    const auto resolved = std::filesystem::absolute(path, ec);
    return ec ? std::string{} : to_utf8(resolved);
}

[[nodiscard]] auto runtime_executable() -> std::filesystem::path {
    const auto result = platform::executable_path();
    return result ? from_utf8(*result) : std::filesystem::path{};
}

[[nodiscard]] auto runtime_cwd() -> std::filesystem::path {
    std::error_code ec{};
    const auto result = std::filesystem::current_path(ec);
    return ec ? std::filesystem::path{} : result;
}

// Match the exact library filename CMake produces for any supported platform
// instead of enumerating a directory in unspecified order, where sidecars such
// as .pdb or .ilk could win.
[[nodiscard]] auto find_module(const std::filesystem::path &directory,
                               std::string_view stem) -> std::string {
    constexpr std::array<std::string_view, 3> extensions{".so", ".dll",
                                                         ".dylib"};
    const auto plain = std::string{stem};
    const auto prefixed = "lib" + plain;
    for (const auto extension : extensions) {
        const auto suffix = std::string{extension};
        for (const auto &name : {plain + suffix, prefixed + suffix}) {
            const auto path = directory / name;
            if (is_file(path)) {
                return to_utf8(path);
            }
        }
    }
    return {};
}

[[nodiscard]] auto dynamic_module_path(const std::string &root) -> std::string {
    if (root.empty()) {
        return {};
    }
    return find_module(from_utf8(root) / "bin" / "modules",
                       "refrain-test-dynamic-mod");
}

[[nodiscard]] auto external_module_path(const std::string &root)
    -> std::string {
    if (root.empty()) {
        return {};
    }
    const auto base = from_utf8(root);
    for (const auto *subdir : {"lib", "bin"}) {
        if (const auto found =
                find_module(base / subdir, "refrain-test-external-mod");
            !found.empty()) {
            return found;
        }
    }
    return {};
}

} // namespace

auto is_source_root(const std::filesystem::path &candidate) -> bool {
    return is_dir(candidate) && is_file(candidate / "CMakeLists.txt") &&
           is_file(candidate / "test" / "support" / "test_paths.hpp") &&
           is_dir(candidate / "content" / "vanilla");
}

auto find_source_root(const std::filesystem::path &start) -> std::string {
    const auto resolved = absolute_or_empty(start);
    if (resolved.empty()) {
        return {};
    }
    auto dir = from_utf8(resolved);
    for (;;) {
        if (is_source_root(dir)) {
            return to_utf8(dir);
        }
        const auto parent = dir.parent_path();
        if (parent == dir || parent.empty()) {
            return {};
        }
        dir = parent;
    }
}

auto derive_build_root(const std::filesystem::path &executable,
                       const std::filesystem::path &cwd) -> std::string {
    if (!executable.empty()) {
        const auto candidate = executable.parent_path().parent_path();
        if (!candidate.empty() &&
            (is_dir(candidate / "bin") || is_dir(candidate / "lib"))) {
            return to_utf8(candidate);
        }
    }
    if (!cwd.empty()) {
        const auto release{cwd / "build" / "Release"};
        if (is_dir(release / "bin")) {
            return to_utf8(release);
        }
        const auto plain{cwd / "build"};
        if (is_dir(plain / "bin")) {
            return to_utf8(plain);
        }
    }
    return {};
}

auto resolve_source_root(const std::optional<std::string> &env_root,
                         const std::filesystem::path &executable,
                         const std::filesystem::path &cwd) -> std::string {
    if (env_root) {
        const auto candidate = from_utf8(*env_root);
        if (is_source_root(candidate)) {
            return absolute_or_empty(candidate);
        }
    }
    if (!executable.empty()) {
        if (auto found = find_source_root(executable.parent_path());
            !found.empty()) {
            return found;
        }
    }
    return find_source_root(cwd);
}

auto resolve_build_root(const std::optional<std::string> &env_root,
                        const std::filesystem::path &executable,
                        const std::filesystem::path &cwd) -> std::string {
    if (env_root) {
        const auto candidate = from_utf8(*env_root);
        if (is_dir(candidate)) {
            return absolute_or_empty(candidate);
        }
    }
    return derive_build_root(executable, cwd);
}

auto resolve_dynamic_module(const std::optional<std::string> &env_path,
                            const std::string &build_root) -> std::string {
    if (env_path) {
        const auto candidate = from_utf8(*env_path);
        if (is_file(candidate)) {
            return absolute_or_empty(candidate);
        }
    }
    return dynamic_module_path(build_root);
}

auto resolve_external_module(const std::optional<std::string> &env_path,
                             const std::string &build_root) -> std::string {
    if (env_path) {
        const auto candidate = from_utf8(*env_path);
        if (is_file(candidate)) {
            return absolute_or_empty(candidate);
        }
    }
    return external_module_path(build_root);
}

auto source_root() -> const std::string & {
    static const std::string value = resolve_source_root(
        platform::environment_variable("REFRAIN_SOURCE_DIR"),
        runtime_executable(), runtime_cwd());
    return value;
}

auto build_root() -> const std::string & {
    static const std::string value =
        resolve_build_root(platform::environment_variable("REFRAIN_BUILD_DIR"),
                           runtime_executable(), runtime_cwd());
    return value;
}

auto dynamic_module() -> const std::string & {
    static const std::string value = resolve_dynamic_module(
        platform::environment_variable("REFRAIN_TEST_DYNAMIC_MOD"),
        build_root());
    return value;
}

auto external_module() -> const std::string & {
    static const std::string value = resolve_external_module(
        platform::environment_variable("REFRAIN_TEST_EXTERNAL_MOD"),
        build_root());
    return value;
}

namespace {

[[nodiscard]] auto make_source_tree(const std::filesystem::path &root) -> bool {
    std::error_code ec{};
    return std::filesystem::create_directories(root / "test" / "support", ec) &&
           !ec &&
           std::filesystem::create_directories(root / "content" / "vanilla",
                                               ec) &&
           !ec &&
           refrain::core::io::write_text(to_utf8(root / "CMakeLists.txt"),
                                         "project")
               .has_value() &&
           refrain::core::io::write_text(
               to_utf8(root / "test" / "support" / "test_paths.hpp"),
               "// marker")
               .has_value();
}

} // namespace

suite<"support/test-paths"> test_paths_suite = [] {
    "source root resolves from the running binary"_test = [] {
        const auto root{source_root()};
        expect(!root.empty());
        expect(is_source_root(from_utf8(root)));
        expect(from_utf8(root).is_absolute());
    };

    "module fixtures resolve to built libraries"_test = [] {
        expect(is_file(from_utf8(dynamic_module())));
        expect(is_file(from_utf8(external_module())));
        expect(from_utf8(dynamic_module()).is_absolute());
        expect(from_utf8(external_module()).is_absolute());
    };

    "source root discovery walks ancestors and rejects incomplete trees"_test =
        [] {
            const refrain::test_support::scratch_directory scratch;
            expect(!is_source_root(scratch.path()));
            expect(find_source_root(scratch.path()).empty());

            const auto checkout =
                scratch.path() / from_utf8("checkout-caf\xC3\xA9");
            expect(make_source_tree(checkout));
            expect(is_source_root(checkout));
            expect(to_utf8(checkout).find("caf\xC3\xA9") != std::string::npos);

            const auto binary_dir =
                checkout / "build" / "Release" / "bin" / "refrain-tests-mod";
            std::error_code ec{};
            expect(std::filesystem::create_directories(binary_dir, ec) && !ec);
            expect(find_source_root(binary_dir) == to_utf8(checkout));
        };

    "build root derives from the executable or the working directory"_test =
        [] {
            const refrain::test_support::scratch_directory scratch;
            const auto build = scratch.path() / "build" / "Release";
            std::error_code ec{};
            expect(std::filesystem::create_directories(build / "bin", ec) &&
                   !ec);
            expect(std::filesystem::create_directories(build / "lib", ec) &&
                   !ec);
            expect(derive_build_root(build / "bin" / "refrain-tests",
                                     scratch.path()) == to_utf8(build));
            expect(derive_build_root({}, scratch.path()) == to_utf8(build));
            expect(derive_build_root({}, {}).empty());
        };

    "module lookup prefers exact library extensions and rejects sidecars"_test =
        [] {
            expect(dynamic_module_path({}).empty());
            expect(external_module_path({}).empty());
            const refrain::test_support::scratch_directory scratch;
            const auto build = scratch.path() / "build" / "Release";
            std::error_code ec{};
            expect(std::filesystem::create_directories(
                       build / "bin" / "modules", ec) &&
                   !ec);
            expect(std::filesystem::create_directories(build / "lib", ec) &&
                   !ec);
            const auto dynamic =
                build / "bin" / "modules" / "refrain-test-dynamic-mod.so";
            const auto dynamic_sidecar =
                build / "bin" / "modules" / "refrain-test-dynamic-mod.pdb";
            const auto external =
                build / "lib" / "librefrain-test-external-mod.dylib";
            const auto external_sidecar =
                build / "lib" / "librefrain-test-external-mod.ilk";
            for (const auto &file :
                 {dynamic, dynamic_sidecar, external, external_sidecar}) {
                expect(refrain::core::io::write_text(to_utf8(file), "module")
                           .has_value());
            }
            expect(dynamic_module_path(to_utf8(build)) == to_utf8(dynamic));
            expect(external_module_path(to_utf8(build)) == to_utf8(external));

            const auto sidecar_only = scratch.path() / "sidecar-only";
            expect(std::filesystem::create_directories(
                       sidecar_only / "bin" / "modules", ec) &&
                   !ec);
            expect(
                std::filesystem::create_directories(sidecar_only / "lib", ec) &&
                !ec);
            expect(refrain::core::io::write_text(
                       to_utf8(sidecar_only / "bin" / "modules" /
                               "refrain-test-dynamic-mod.pdb"),
                       "sidecar")
                       .has_value());
            expect(refrain::core::io::write_text(
                       to_utf8(sidecar_only / "lib" /
                               "librefrain-test-external-mod.ilk"),
                       "sidecar")
                       .has_value());
            expect(dynamic_module_path(to_utf8(sidecar_only)).empty());
            expect(external_module_path(to_utf8(sidecar_only)).empty());
        };

    "environment overrides win when valid and fall back when invalid"_test =
        [] {
            const refrain::test_support::scratch_directory scratch;
            const auto checkout = scratch.path() / "checkout";
            expect(make_source_tree(checkout));
            const auto build = checkout / "build" / "Release";
            std::error_code ec{};
            expect(std::filesystem::create_directories(
                       build / "bin" / "modules", ec) &&
                   !ec);
            expect(std::filesystem::create_directories(build / "lib", ec) &&
                   !ec);
            const auto dynamic =
                build / "bin" / "modules" / "refrain-test-dynamic-mod.so";
            const auto external =
                build / "lib" / "librefrain-test-external-mod.so";
            expect(refrain::core::io::write_text(to_utf8(dynamic), "module")
                       .has_value());
            expect(refrain::core::io::write_text(to_utf8(external), "module")
                       .has_value());

            const auto missing = to_utf8(scratch.path() / "missing");
            const auto executable = build / "bin" / "refrain-tests-mod";
            expect(resolve_source_root(to_utf8(checkout), {}, {}) ==
                   to_utf8(checkout));
            expect(resolve_source_root(missing, executable, {}) ==
                   to_utf8(checkout));
            expect(resolve_source_root(missing, {}, checkout) ==
                   to_utf8(checkout));
            expect(resolve_build_root(to_utf8(build), {}, {}) ==
                   to_utf8(build));
            expect(resolve_build_root(missing, executable, {}) ==
                   to_utf8(build));
            expect(resolve_build_root(missing, {}, checkout) == to_utf8(build));

            const auto custom = scratch.path() / "custom-module.so";
            expect(refrain::core::io::write_text(to_utf8(custom), "module")
                       .has_value());
            expect(resolve_dynamic_module(to_utf8(custom), to_utf8(build)) ==
                   to_utf8(custom));
            expect(resolve_external_module(to_utf8(custom), to_utf8(build)) ==
                   to_utf8(custom));
            expect(resolve_dynamic_module(missing, to_utf8(build)) ==
                   to_utf8(dynamic));
            expect(resolve_external_module(missing, to_utf8(build)) ==
                   to_utf8(external));
        };
};

} // namespace refrain::test::paths
