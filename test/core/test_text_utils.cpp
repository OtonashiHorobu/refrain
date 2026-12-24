// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/math.hpp>
#include <refrain/core/text.hpp>
#include <refrain/core/utf8.hpp>
#include <refrain/data/path.hpp>
#include <refrain/net/base.hpp>

#include <boost/ut.hpp>

#include <cstdint>
#include <limits>
#include <string_view>

namespace {

using namespace boost::ut;
using refrain::core::floor_div;
using refrain::core::floor_mod;
using refrain::core::is_valid_utf8;
using refrain::core::trim_ascii;

const suite text_utils_tests = [] {
    "trim_ascii strips only the listed bytes"_test = [] {
        // Parser whitespace sets differ by design: a SemVer or TOML key must
        // not absorb CR or LF, while an acceptance document may span lines.
        constexpr std::string_view tab_space{" \t"};
        constexpr std::string_view tab_space_cr{" \t\r"};
        constexpr std::string_view all_ascii{" \t\r\n"};

        expect(trim_ascii("", tab_space).empty());
        expect(trim_ascii(" \t\r\n", tab_space) == "\r\n");
        expect(trim_ascii(" \t\r\n", tab_space_cr) == "\n");
        expect(trim_ascii(" \t\r\n", all_ascii).empty());

        expect(trim_ascii(" \t1.2.3 \t", tab_space) == "1.2.3");
        expect(trim_ascii("\r1.2.3\r", tab_space) == "\r1.2.3\r");
        expect(trim_ascii("\r1.2.3\r", tab_space_cr) == "1.2.3");
        expect(trim_ascii("\ntrue\n", tab_space_cr) == "\ntrue\n");
        expect(trim_ascii("\ntrue\n", all_ascii) == "true");
        expect(trim_ascii(" \r\n  accepted \t\r\n", all_ascii) == "accepted");

        expect(trim_ascii("a b\tc", tab_space) == "a b\tc");
        expect(trim_ascii("\xC2\xA0"
                          "abc"
                          "\xC2\xA0",
                          all_ascii) == "\xC2\xA0"
                                        "abc"
                                        "\xC2\xA0");
        expect(trim_ascii("  \xC3\xA9  ", tab_space) == "\xC3\xA9");
    };

    "floor_div rounds towards negative infinity"_test = [] {
        expect(floor_div(7, 3) == 2);
        expect(floor_div(-7, 3) == -3);
        expect(floor_div(7, -3) == -3);
        expect(floor_div(-7, -3) == 2);
        expect(floor_div(-1, 16) == -1);
        expect(floor_div(-16, 16) == -1);
        expect(floor_div(-17, 16) == -2);
        expect(floor_div(0, -16) == 0);
        expect(floor_div(-15, -16) == 0);

        // Untrusted coordinates must never trigger signed overflow.
        constexpr auto min32{std::numeric_limits<std::int32_t>::min()};
        expect(floor_div(min32, -1) == min32);
        expect(floor_div(7, 0) == 0);
        expect(floor_div(-7, 0) == 0);
        expect(floor_div(min32, 16) == -134217728);

        constexpr auto min64{std::numeric_limits<std::int64_t>::min()};
        expect(floor_div(std::int64_t{-7}, std::int64_t{3}) ==
               std::int64_t{-3});
        expect(floor_div(min64, std::int64_t{-1}) == min64);
        expect(floor_div(std::int64_t{-17}, std::int64_t{16}) ==
               std::int64_t{-2});
        expect(floor_div(std::int64_t{-7}, std::int64_t{0}) == std::int64_t{0});
    };

    "floor_mod keeps the sign of the divisor"_test = [] {
        expect(floor_mod(-1, 16) == 15);
        expect(floor_mod(-17, 16) == 15);
        expect(floor_mod(7, 3) == 1);
        expect(floor_mod(-7, 3) == 2);
        expect(floor_mod(-1, -16) == -1);
        expect(floor_mod(7, 0) == 7);
    };

    "floor_mod stays defined at signed limits"_test = [] {
        // Constant evaluation rejects signed overflow and division by min/-1,
        // so these assertions pin the absence of undefined behaviour as well
        // as the Java-compatible results.
        static_assert(floor_div(std::numeric_limits<std::int32_t>::min(),
                                std::int32_t{-1}) ==
                      std::numeric_limits<std::int32_t>::min());
        static_assert(floor_mod(std::numeric_limits<std::int32_t>::min(),
                                std::int32_t{-1}) == 0);
        static_assert(floor_mod(std::numeric_limits<std::int32_t>::min(),
                                std::int32_t{3}) == 1);
        static_assert(floor_mod(std::numeric_limits<std::int32_t>::max(),
                                std::int32_t{-2}) == -1);
        static_assert(floor_mod(std::numeric_limits<std::int32_t>::min(),
                                std::int32_t{0}) ==
                      std::numeric_limits<std::int32_t>::min());
        static_assert(floor_mod(std::numeric_limits<std::int64_t>::min(),
                                std::int64_t{-1}) == 0);
        static_assert(floor_mod(std::numeric_limits<std::int64_t>::min(),
                                std::int64_t{3}) == 1);
        static_assert(floor_mod(std::numeric_limits<std::int64_t>::max(),
                                std::int64_t{-2}) == -1);

        constexpr auto min32{std::numeric_limits<std::int32_t>::min()};
        constexpr auto max32{std::numeric_limits<std::int32_t>::max()};
        expect(floor_mod(min32, std::int32_t{-1}) == 0);
        expect(floor_mod(min32, std::int32_t{3}) == 1);
        expect(floor_mod(max32, std::int32_t{-2}) == -1);
        expect(floor_mod(min32, std::int32_t{0}) == min32);

        constexpr auto min64{std::numeric_limits<std::int64_t>::min()};
        constexpr auto max64{std::numeric_limits<std::int64_t>::max()};
        expect(floor_mod(min64, std::int64_t{-1}) == 0);
        expect(floor_mod(min64, std::int64_t{3}) == 1);
        expect(floor_mod(max64, std::int64_t{-2}) == -1);
    };

    "is_valid_utf8 rejects malformed sequences"_test = [] {
        // Valid: ASCII, embedded NUL, 2/3/4-byte boundaries and maximal code
        // point.
        expect(is_valid_utf8(""));
        expect(is_valid_utf8("plain ascii"));
        expect(is_valid_utf8(std::string_view{"a\0b", 3}));
        expect(is_valid_utf8("\xC2\x80"));
        expect(is_valid_utf8("\xDF\xBF"));
        expect(is_valid_utf8("\xE0\xA0\x80"));
        expect(is_valid_utf8("\xED\x9F\xBF"));
        expect(is_valid_utf8("\xEE\x80\x80"));
        expect(is_valid_utf8("\xEF\xBF\xBF"));
        expect(is_valid_utf8("\xF0\x90\x80\x80"));
        expect(is_valid_utf8("\xF4\x8F\xBF\xBF"));

        // Invalid: stray or invalid continuation bytes.
        expect(!is_valid_utf8("\x80"));
        expect(!is_valid_utf8("\xBF"));
        expect(!is_valid_utf8("\xC2\x41"));
        expect(!is_valid_utf8("\xE2\x82\x41"));
        expect(!is_valid_utf8("\xC2\x80\x80"));

        // Invalid: overlong encodings, surrogates, out of range, truncation.
        expect(!is_valid_utf8("\xC0\x80"));
        expect(!is_valid_utf8("\xC1\xBF"));
        expect(!is_valid_utf8("\xE0\x80\xAF"));
        expect(!is_valid_utf8("\xF0\x80\x80\xAF"));
        expect(!is_valid_utf8("\xED\xA0\x80"));
        expect(!is_valid_utf8("\xED\xBF\xBF"));
        expect(!is_valid_utf8("\xF4\x90\x80\x80"));
        expect(!is_valid_utf8("\xF5\x80\x80\x80"));
        expect(!is_valid_utf8("\xF8\x88\x80\x80\x80"));
        expect(!is_valid_utf8("\xFF"));
        expect(!is_valid_utf8("\xC2"));
        expect(!is_valid_utf8("\xE2\x82"));
        expect(!is_valid_utf8("\xF0\x9F\x98"));
    };

    "is_valid_utf8 matches the data and net predicates"_test = [] {
        const std::string_view samples[]{
            "",
            "hello",
            "\xC3\xA9",
            "\xF0\x9F\x98\x80",
            "\xED\xA0\x80",
            "\xC0\x80",
            "\xF4\x90\x80\x80",
            "\xC2",
            "\x80",
        };
        for (const auto sample : samples) {
            expect(refrain::data::is_valid_utf8(sample) ==
                   is_valid_utf8(sample));
            expect(refrain::net::is_valid_utf8(sample) ==
                   is_valid_utf8(sample));
        }
    };
};

} // namespace
