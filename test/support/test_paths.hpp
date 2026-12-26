// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// Test roots and module fixtures are resolved at runtime instead of being
// quoted into compile definitions. A definition carrying a checkout path
// differs between linked worktrees and prevents ccache from reusing test
// objects. CTest supplies the environment variables; direct runs resolve the
// same paths from the running executable or the working directory.
//
// All path strings crossing this interface are UTF-8. Environment overrides
// are used only when they resolve to an existing root or fixture file; an
// invalid override falls back to runtime discovery.
namespace refrain::test::paths {

[[nodiscard]] auto is_source_root(const std::filesystem::path &candidate)
    -> bool;
[[nodiscard]] auto find_source_root(const std::filesystem::path &start)
    -> std::string;
[[nodiscard]] auto derive_build_root(const std::filesystem::path &executable,
                                     const std::filesystem::path &cwd)
    -> std::string;
[[nodiscard]] auto
resolve_source_root(const std::optional<std::string> &env_root,
                    const std::filesystem::path &executable,
                    const std::filesystem::path &cwd) -> std::string;
[[nodiscard]] auto
resolve_build_root(const std::optional<std::string> &env_root,
                   const std::filesystem::path &executable,
                   const std::filesystem::path &cwd) -> std::string;
[[nodiscard]] auto
resolve_dynamic_module(const std::optional<std::string> &env_path,
                       const std::string &build_root) -> std::string;
[[nodiscard]] auto
resolve_external_module(const std::optional<std::string> &env_path,
                        const std::string &build_root) -> std::string;
[[nodiscard]] auto source_root() -> const std::string &;
[[nodiscard]] auto build_root() -> const std::string &;
[[nodiscard]] auto dynamic_module() -> const std::string &;
[[nodiscard]] auto external_module() -> const std::string &;

} // namespace refrain::test::paths

#define REFRAIN_SOURCE_DIR ::refrain::test::paths::source_root()
#define REFRAIN_TEST_DYNAMIC_MOD ::refrain::test::paths::dynamic_module()
#define REFRAIN_TEST_EXTERNAL_MOD ::refrain::test::paths::external_module()
