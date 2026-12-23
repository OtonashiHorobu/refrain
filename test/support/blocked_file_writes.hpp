// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#if !defined(_WIN32)
#include <csignal>
#include <sys/resource.h>
#endif

namespace refrain::test {

/// While alive, every write to a regular file in this process fails with
/// `EFBIG`; files that are already open are affected as well. It stands in for
/// a full or failing disk and works for a privileged user, whom file
/// permissions do not stop. Windows has no such limit, so a test returns early
/// when `supported` is false.
class blocked_file_writes {
  public:
#if defined(_WIN32)
    static constexpr bool supported{false};

    [[nodiscard]] auto active() const noexcept -> bool { return false; }
#else
    static constexpr bool supported{true};

    blocked_file_writes() {
        if (::getrlimit(RLIMIT_FSIZE, &previous_limit_) != 0) {
            return;
        }
        previous_handler_ = std::signal(SIGXFSZ, SIG_IGN);
        auto limit{previous_limit_};
        limit.rlim_cur = 0;
        active_ = ::setrlimit(RLIMIT_FSIZE, &limit) == 0;
    }

    blocked_file_writes(const blocked_file_writes &) = delete;
    auto operator=(const blocked_file_writes &)
        -> blocked_file_writes & = delete;

    ~blocked_file_writes() {
        if (active_) {
            static_cast<void>(::setrlimit(RLIMIT_FSIZE, &previous_limit_));
        }
        if (previous_handler_ != SIG_ERR) {
            static_cast<void>(std::signal(SIGXFSZ, previous_handler_));
        }
    }

    [[nodiscard]] auto active() const noexcept -> bool { return active_; }

  private:
    struct rlimit previous_limit_{};
    void (*previous_handler_)(int){SIG_ERR};
    bool active_{false};
#endif
};

} // namespace refrain::test
