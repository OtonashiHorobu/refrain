// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <concepts>
#include <limits>

namespace refrain::core {

/// Floor division for signed integers, matching Java's `Math.floorDiv`.
///
/// Division by zero yields zero and the minimum dividend divided by -1 yields
/// the minimum dividend; callers therefore never trigger undefined behaviour
/// when an untrusted coordinate reaches this helper.
template <typename T>
    requires std::signed_integral<T>
[[nodiscard]] constexpr auto floor_div(T dividend, T divisor) noexcept -> T {
    if (divisor == 0) {
        return 0;
    }
    if (dividend == std::numeric_limits<T>::min() && divisor == -1) {
        return dividend;
    }
    T quotient{dividend / divisor};
    if ((dividend % divisor != 0) && ((dividend < 0) != (divisor < 0))) {
        --quotient;
    }
    return quotient;
}

/// Floor modulus with the sign of `divisor`, matching Java's `Math.floorMod`
/// for non-zero divisors. A zero divisor returns `dividend`, preserving the
/// previous callers' non-throwing contract. The remainder is adjusted directly
/// so no intermediate product can overflow at the signed limits; `divisor ==
/// -1` yields zero before `%` because `min % -1` is undefined in C++.
template <typename T>
    requires std::signed_integral<T>
[[nodiscard]] constexpr auto floor_mod(T dividend, T divisor) noexcept -> T {
    if (divisor == 0) {
        return dividend;
    }
    if (divisor == -1) {
        return 0;
    }
    T remainder{dividend % divisor};
    if (remainder != 0 && ((remainder < 0) != (divisor < 0))) {
        remainder += divisor;
    }
    return remainder;
}

} // namespace refrain::core
