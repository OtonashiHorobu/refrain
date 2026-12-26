// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include "test_paths.hpp"

#include <boost/ut.hpp>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::test {

// Keep the default reporter behaviour unchanged. When REFRAIN_TEST_PROFILE=1
// is set, each outermost test whose steady-clock duration reaches the threshold
// prints one line to stderr so slow cases can be identified without disturbing
// Boost.UT's captured stdout. The base reporter is constructed lazily so the
// global runner can be constant-initialized before any suite registers.
class profile_reporter {
  public:
    constexpr profile_reporter() = default;

    template <class TEvent> auto on(TEvent &&event) -> void {
        base().on(std::forward<TEvent>(event));
    }

    auto on(boost::ut::events::run_begin run) -> void {
        if (const auto *value = std::getenv("REFRAIN_TEST_PROFILE");
            value != nullptr && std::string_view(value) == "1") {
            enabled_ = true;
            if (const auto *threshold = std::getenv("REFRAIN_TEST_PROFILE_MS");
                threshold != nullptr) {
                threshold_ms_ = std::strtod(threshold, nullptr);
            }
        }
        base().on(run);
    }

    auto on(boost::ut::events::test_begin event) -> void {
        if (enabled_) {
            starts_.push_back({std::chrono::steady_clock::now(), event.name,
                               event.location.file_name(),
                               event.location.line()});
        }
        base().on(event);
    }

    auto on(boost::ut::events::test_end event) -> void {
        const bool outermost = enabled_ && starts_.size() == 1U;
        const auto start = outermost ? starts_.back() : entry{};
        if (enabled_ && !starts_.empty()) {
            starts_.pop_back();
        }
        base().on(event);
        if (!outermost) {
            return;
        }
        const auto elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start.clock);
        if (elapsed.count() >= threshold_ms_) {
            std::cerr << "REFRAIN_TEST_PROFILE " << elapsed.count() << "ms "
                      << start.file << ':' << start.line << ' ' << start.name
                      << '\n';
        }
    }

  private:
    struct entry {
        std::chrono::steady_clock::time_point clock{};
        std::string_view name{};
        std::string_view file{};
        std::uint32_t line{};
    };

    auto base() -> boost::ut::reporter_junit<boost::ut::printer> & {
        if (!base_) {
            base_.emplace();
        }
        return *base_;
    }

    std::optional<boost::ut::reporter_junit<boost::ut::printer>> base_{};
    bool enabled_{};
    double threshold_ms_{50.0};
    std::vector<entry> starts_{};
};

} // namespace refrain::test

namespace boost::ext::ut {
class test_runner : public runner<refrain::test::profile_reporter> {
  public:
    // Boost.UT skips tagged tests unless their tag is enabled. Keep the
    // "slow" tag enabled by default so the full suite runs through CTest,
    // while `refrain-tests '!slow'` still excludes those cases.
    constexpr test_runner() { tag_.emplace_back("slow"); }
};

template <> inline auto cfg<override> = test_runner{};
} // namespace boost::ext::ut
