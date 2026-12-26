// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <filesystem>
#include <string>

// Test roots and module fixtures are resolved at runtime instead of being
// quoted into compile definitions. A definition carrying a checkout path
// differs between linked worktrees and prevents ccache from reusing test
// objects. CTest supplies the environment variables; direct runs resolve the
// same paths from the running executable or the working directory.
namespace refrain::test::paths {

[[nodiscard]] auto
is_source_root(const std::filesystem::path &candidate) noexcept -> bool;
[[nodiscard]] auto find_source_root(const std::filesystem::path &start) noexcept
    -> std::string;
[[nodiscard]] auto derive_build_root(const std::filesystem::path &executable,
                                     const std::filesystem::path &cwd) noexcept
    -> std::string;
[[nodiscard]] auto source_root() -> const std::string &;
[[nodiscard]] auto build_root() -> const std::string &;
[[nodiscard]] auto dynamic_module() -> const std::string &;
[[nodiscard]] auto external_module() -> const std::string &;

} // namespace refrain::test::paths

#define REFRAIN_SOURCE_DIR ::refrain::test::paths::source_root()
#define REFRAIN_TEST_DYNAMIC_MOD ::refrain::test::paths::dynamic_module()
#define REFRAIN_TEST_EXTERNAL_MOD ::refrain::test::paths::external_module()
