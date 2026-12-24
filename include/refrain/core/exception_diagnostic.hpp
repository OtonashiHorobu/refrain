// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/log.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace refrain::core {

/// Bounded diagnostic for unexpected exceptions contained at an internal
/// boundary. Every occurrence is counted; the first and every `report_every`-th
/// occurrence emit one log line, so a hot failure path stays visible without
/// flooding the log. The atomic counter and stack-formatted message add no
/// state to the simulation and do not change output contracts or determinism.
class exception_diagnostic {
  public:
    explicit constexpr exception_diagnostic(
        log::logger logger, std::string_view object,
        std::size_t report_every = 64) noexcept
        : logger_{logger}, object_{object}, report_every_{report_every} {}

    void record() const noexcept {
        const auto count{count_.fetch_add(1, std::memory_order_relaxed) + 1};
        // Logging may be initialized after the first contained exception;
        // report the first observable failure, then every `report_every`-th
        // occurrence, so early failures are not lost before sinks exist.
        if (!log::enabled(log::level::error)) {
            return;
        }
        const auto first_visible{
            !reported_first_.exchange(true, std::memory_order_relaxed)};
        if (!first_visible &&
            (report_every_ == 0 || count % report_every_ != 0)) {
            return;
        }
        // Format into a bounded stack buffer to avoid adding formatting
        // allocations to the exception path; log::write owns sink delivery.
        char buffer[128]{};
        const auto written{
            first_visible
                ? fmt::format_to_n(buffer, sizeof(buffer) - 1,
                                   "contained an unexpected exception in {}",
                                   object_)
                : fmt::format_to_n(buffer, sizeof(buffer) - 1,
                                   "contained {} unexpected exceptions in {}",
                                   count, object_)};
        log::write(log::level::error, logger_.module(),
                   {buffer, static_cast<std::size_t>(written.out - buffer)});
    }

    [[nodiscard]] auto count() const noexcept -> std::uint64_t {
        return count_.load(std::memory_order_relaxed);
    }

  private:
    log::logger logger_;
    std::string_view object_;
    std::size_t report_every_;
    mutable std::atomic<std::uint64_t> count_{0};
    mutable std::atomic<bool> reported_first_{false};
};

} // namespace refrain::core
