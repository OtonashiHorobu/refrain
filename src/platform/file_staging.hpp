// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/error.hpp>

#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace refrain::platform::file::detail {

// Suffix appended to a target path to form a sibling staging file:
// UTF-8 bytes on POSIX, wide characters for Win32 path APIs.
#if defined(_WIN32)
using staging_suffix = std::wstring;
#else
using staging_suffix = std::string;
#endif

using staging_suffix_source = std::function<staging_suffix()>;

/// `atomic_replace` with an injectable staging-name generator. Production
/// callers pass the clock/sequence generator; callers exercising collision
/// handling can supply scripted suffixes without changing production behaviour.
[[nodiscard]] auto atomic_replace_with_suffix(std::string_view path,
                                              std::span<const std::byte> data,
                                              staging_suffix_source next_suffix)
    -> status;

} // namespace refrain::platform::file::detail
