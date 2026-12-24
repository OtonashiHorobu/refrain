// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/error.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace montage {

class scope;

/// Registration surface a reversible effect contributes to. Every runtime
/// registration goes through one of these surfaces; none mutates global state
/// directly.
enum class registration_kind : std::uint8_t {
    command,
    listener,
    tick_hook,
    schedule,
    provider_slot,
    registry_entry,
    session_observer,
    script_export,
};

[[nodiscard]] auto to_string(registration_kind kind) noexcept
    -> std::string_view;

/// Ordering and short-circuit semantics of a listener dispatch. The mode is
/// part of the registration contract; generated typed events in the RIDL layer
/// select the matching dispatcher at compile time.
enum class dispatch_mode : std::uint8_t {
    emit,
    decide,
    around,
    pipeline,
    parallel,
};

[[nodiscard]] auto to_string(dispatch_mode mode) noexcept -> std::string_view;

using disposer_fn = std::function<auto()->refrain::status>;

/// Failures collected while unwinding a scope or an activation. A failing
/// disposer is recorded and the remaining disposers still run in LIFO order.
struct disposal_report {
    std::vector<refrain::error> errors{};
    std::size_t executed{0};

    [[nodiscard]] auto ok() const noexcept -> bool { return errors.empty(); }

    /// First failure as a status, or success when every disposer succeeded.
    [[nodiscard]] auto result() const -> refrain::status {
        if (errors.empty()) {
            return refrain::status_ok();
        }
        return std::unexpected{errors.front()};
    }
};

/// Move-only handle to one effect owned by a scope.
///
/// Destroying or calling `release()` runs the disposer once on the scope's
/// affinity thread. A registration never crosses scopes: it stays bound to the
/// scope that created it, and disposal through another scope is refused.
/// Construction failures (wrong thread, failed setup) are carried as error
/// values on the handle instead of being thrown.
class registration {
  public:
    registration() noexcept = default;
    registration(const registration &) = delete;
    auto operator=(const registration &) -> registration & = delete;

    registration(registration &&other) noexcept
        : owner_{std::exchange(other.owner_, nullptr)},
          id_{std::exchange(other.id_, 0)},
          released_{std::exchange(other.released_, false)},
          error_{std::move(other.error_)} {}

    auto operator=(registration &&other) -> registration & {
        if (this != &other) {
            (void)release();
            owner_ = std::exchange(other.owner_, nullptr);
            id_ = std::exchange(other.id_, 0);
            released_ = std::exchange(other.released_, false);
            error_ = std::move(other.error_);
        }
        return *this;
    }

    ~registration() noexcept { release_noexcept(); }

    [[nodiscard]] auto valid() const noexcept -> bool {
        return owner_ != nullptr && id_ != 0;
    }

    [[nodiscard]] auto failed() const noexcept -> bool {
        return error_.has_value();
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return valid() && !failed();
    }

    [[nodiscard]] auto failure() const noexcept
        -> const std::optional<refrain::error> & {
        return error_;
    }

    [[nodiscard]] auto owner() const noexcept -> const scope * {
        return owner_;
    }

    [[nodiscard]] auto id() const noexcept -> std::uint64_t { return id_; }

    /// Dispose the effect early. Returns `stale` when the registration was
    /// already released, `permission_denied` when called off the owning
    /// thread, or the disposer's failure.
    [[nodiscard]] auto release() -> refrain::status;

  private:
    friend class scope;

    registration(scope *owner, std::uint64_t id) noexcept
        : owner_{owner}, id_{id} {}

    static auto failed_registration(refrain::error failure) noexcept
        -> registration;
    void release_noexcept() noexcept;

    scope *owner_{nullptr};
    std::uint64_t id_{0};
    bool released_{false};
    std::optional<refrain::error> error_{};
};

} // namespace montage
