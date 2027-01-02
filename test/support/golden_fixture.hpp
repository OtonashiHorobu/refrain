// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include "test_paths.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace refrain::test {

[[nodiscard]] inline auto golden_update_mode() -> bool {
    return std::getenv("REFRAIN_UPDATE_GOLDEN") != nullptr;
}

/// Compare `actual` with `test/fixtures/golden/<file>`; in update mode write
/// the file instead. Returns false on drift and fills `message`.
[[nodiscard]] inline auto freeze_golden(std::string_view file,
                                        const std::string &actual,
                                        std::string &message) -> bool {
    const std::filesystem::path path{std::filesystem::path{REFRAIN_SOURCE_DIR} /
                                     "test/fixtures/golden" /
                                     std::string{file}};
    if (golden_update_mode()) {
        std::ofstream out{path, std::ios::binary | std::ios::trunc};
        out << actual;
        return static_cast<bool>(out);
    }
    std::ifstream in{path, std::ios::binary};
    const std::string expected{std::istreambuf_iterator<char>{in},
                               std::istreambuf_iterator<char>{}};
    if (expected == actual) {
        return true;
    }
    message = "golden '" + path.string() +
              "' drifted; re-run with REFRAIN_UPDATE_GOLDEN=1 and review "
              "the diff";
    return false;
}

} // namespace refrain::test
