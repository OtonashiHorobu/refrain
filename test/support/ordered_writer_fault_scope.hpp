// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/data/json.hpp>

namespace refrain::test {

/// Arms a thread-local ordered_writer allocation fault for its lifetime and
/// restores the previous injection on destruction.
class ordered_writer_fault_scope {
  public:
    explicit ordered_writer_fault_scope(
        data::json::detail::ordered_writer_fault_injection injection)
        : injection_{injection} {
        previous_ =
            data::json::detail::set_ordered_writer_fault_injection(&injection_);
    }

    ~ordered_writer_fault_scope() {
        data::json::detail::set_ordered_writer_fault_injection(previous_);
    }

    ordered_writer_fault_scope(const ordered_writer_fault_scope &) = delete;
    auto operator=(const ordered_writer_fault_scope &)
        -> ordered_writer_fault_scope & = delete;
    ordered_writer_fault_scope(ordered_writer_fault_scope &&) = delete;
    auto operator=(ordered_writer_fault_scope &&)
        -> ordered_writer_fault_scope & = delete;

  private:
    data::json::detail::ordered_writer_fault_injection injection_{};
    const data::json::detail::ordered_writer_fault_injection *previous_{
        nullptr};
};

} // namespace refrain::test
