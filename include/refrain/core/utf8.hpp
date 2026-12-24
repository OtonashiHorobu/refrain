// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace refrain::core {

/// True when `text` is well-formed UTF-8 (RFC 3629): ASCII fast path, 2-4
/// byte sequences only, no overlong encodings, no UTF-16 surrogate code points
/// (U+D800..U+DFFF), nothing above U+10FFFF, and no truncated sequence or
/// invalid/stray continuation byte.
[[nodiscard]] inline auto is_valid_utf8(std::string_view text) noexcept
    -> bool {
    std::size_t index{0};
    while (index < text.size()) {
        const auto lead{static_cast<unsigned char>(text[index])};
        if (lead < 0x80U) {
            ++index;
            continue;
        }
        std::size_t length{0};
        std::uint32_t code_point{0};
        if ((lead & 0xE0U) == 0xC0U) {
            length = 2;
            code_point = lead & 0x1FU;
        } else if ((lead & 0xF0U) == 0xE0U) {
            length = 3;
            code_point = lead & 0x0FU;
        } else if ((lead & 0xF8U) == 0xF0U) {
            length = 4;
            code_point = lead & 0x07U;
        } else {
            return false; // stray continuation byte or 0xF8..0xFF lead
        }
        if (text.size() - index < length) {
            return false; // truncated sequence
        }
        for (std::size_t offset{1}; offset < length; ++offset) {
            const auto continuation{
                static_cast<unsigned char>(text[index + offset])};
            if ((continuation & 0xC0U) != 0x80U) {
                return false; // invalid continuation byte
            }
            code_point = (code_point << 6U) | (continuation & 0x3FU);
        }
        // The smallest code point representable in this many bytes; anything
        // below it is an overlong encoding (e.g. C0 80 for U+0000).
        constexpr std::array<std::uint32_t, 5> minimum{
            {0, 0, 0x80, 0x800, 0x10000}};
        if (code_point < minimum[length] ||
            (code_point >= 0xD800U && code_point <= 0xDFFFU) ||
            code_point > 0x10FFFFU) {
            return false;
        }
        index += length;
    }
    return true;
}

} // namespace refrain::core
