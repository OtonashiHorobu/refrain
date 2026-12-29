// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/version.hpp>
#include <refrain/server/game_data.hpp>

#include <boost/ut.hpp>
#include <fmt/format.h>

#include <string_view>

namespace {
using namespace boost::ut;

[[maybe_unused]] const suite tests = [] {
    "version constants are populated"_test = [] {
        expect(refrain::version::release_version != nullptr);
        expect(refrain::version::branch_name != nullptr);
        expect(refrain::version::commit_hash != nullptr);
        expect(!std::string_view{refrain::version::release_version}.empty());
    };

    "version string carries release and target game version"_test = [] {
        const std::string_view text{refrain::version::string()};
        expect(refrain::server::game_data_version ==
               refrain::version::game_data_version);
        expect(text.starts_with(
            fmt::format("Refrain {} [mc {}]", refrain::version::release_version,
                        refrain::version::game_data_version)));
    };

    "git segment is complete or omitted"_test = [] {
        const std::string_view text{refrain::version::string()};
        const std::string_view branch{refrain::version::branch_name};
        const std::string_view commit{refrain::version::commit_hash};
        if (!branch.empty() && !commit.empty()) {
            expect(text.find(fmt::format("[git {}:{}]", branch, commit)) !=
                   std::string_view::npos);
        } else {
            expect(text.find("[git") == std::string_view::npos);
            expect(text.find("branch:") == std::string_view::npos);
            expect(text.find(":commit") == std::string_view::npos);
        }
    };

    "compiler segment names the active build toolchain"_test = [] {
        const std::string_view text{refrain::version::string()};
#if defined(__clang__)
        expect(text.find(fmt::format("[clang {}.{}.{}]", __clang_major__,
                                     __clang_minor__, __clang_patchlevel__)) !=
               std::string_view::npos);
#elif defined(__GNUC__)
        expect(text.find(fmt::format("[gcc {}.{}.{}]", __GNUC__, __GNUC_MINOR__,
                                     __GNUC_PATCHLEVEL__)) !=
               std::string_view::npos);
#elif defined(_MSC_VER)
        expect(text.find(fmt::format("[msvc {}.{}.{}]", _MSC_VER / 100,
                                     _MSC_VER % 100, _MSC_BUILD)) !=
               std::string_view::npos);
#endif
    };

    "debug marker follows the build type"_test = [] {
        const std::string_view text{refrain::version::string()};
#if !defined(NDEBUG) || defined(_DEBUG)
        expect(text.find("[debug]") != std::string_view::npos);
#else
        expect(text.find("[debug]") == std::string_view::npos);
#endif
    };
};

} // namespace
