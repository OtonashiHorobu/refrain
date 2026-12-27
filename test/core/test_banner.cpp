// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/banner.hpp>
#include <refrain/core/version.hpp>

#include <boost/ut.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace boost::ut;

[[nodiscard]] auto split_lines(std::string_view text)
    -> std::vector<std::string_view> {
    std::vector<std::string_view> lines{};
    while (!text.empty()) {
        const auto newline{text.find('\n')};
        if (newline == std::string_view::npos) {
            lines.push_back(text);
            break;
        }
        lines.push_back(text.substr(0, newline));
        text.remove_prefix(newline + 1U);
    }
    return lines;
}

[[nodiscard]] auto contains_ansi(std::string_view text) -> bool {
    return text.find('\x1b') != std::string_view::npos ||
           text.find("\033[") != std::string_view::npos;
}

[[nodiscard]] auto contains_non_ascii(std::string_view text) -> bool {
    for (const char character : text) {
        if (static_cast<unsigned char>(character) >= 0x80U) {
            return true;
        }
    }
    return false;
}

[[maybe_unused]] const suite tests = [] {
    "banner modes parse only the documented values"_test = [] {
        expect(refrain::core::banner::parse_mode("auto") ==
               refrain::core::banner::mode::automatic);
        expect(refrain::core::banner::parse_mode("always") ==
               refrain::core::banner::mode::always);
        expect(refrain::core::banner::parse_mode("never") ==
               refrain::core::banner::mode::never);
        expect(!refrain::core::banner::parse_mode("").has_value());
        expect(!refrain::core::banner::parse_mode("AUTO").has_value());
        expect(!refrain::core::banner::parse_mode("tty").has_value());
    };

    "non-string banner configuration is rejected instead of defaulting"_test =
        [] {
            namespace banner = refrain::core::banner;
            using status = banner::config_status;
            for (const std::string_view text :
                 {"banner = 42", "banner = true", "[banner]",
                  "banner = [\"auto\"]"}) {
                auto document{refrain::core::config::document::parse_text(
                    text, "<test>")};
                expect(document.has_value());
                if (document) {
                    expect(banner::parse_config(*document).status ==
                           status::wrong_type);
                }
            }
            auto missing{refrain::core::config::document::parse_text(
                "[logging]\nlevel = \"info\"\n", "<test>")};
            expect(missing.has_value());
            if (missing) {
                expect(banner::parse_config(*missing).status ==
                       status::missing);
            }
            auto valid{refrain::core::config::document::parse_text(
                "banner = \"always\"\n", "<test>")};
            expect(valid.has_value());
            if (valid) {
                const auto parsed{banner::parse_config(*valid)};
                expect(parsed.status == status::valid);
                expect(parsed.value == banner::mode::always);
            }
            auto invalid{refrain::core::config::document::parse_text(
                "banner = \"bogus\"\n", "<test>")};
            expect(invalid.has_value());
            if (invalid) {
                expect(banner::parse_config(*invalid).status ==
                       status::invalid_value);
            }
        };

    "banner body stays within 64 columns"_test = [] {
        namespace banner = refrain::core::banner;
        expect(banner::body_width() <= 64U);
        expect(banner::line_columns(banner::tracked_name) > 7U);
        for (const auto line : banner::k_wordmark_utf8) {
            expect(banner::line_columns(line) <= banner::body_width());
        }
        for (const auto line : banner::k_wordmark_ascii) {
            expect(banner::line_columns(line) <= banner::body_width());
        }
    };

    "wide UTF-8 banner is left-aligned and omits the version line"_test = [] {
        namespace banner = refrain::core::banner;
        const auto rendered{
            banner::render({.terminal_width = 100, .utf8 = true})};
        expect(!contains_ansi(rendered));
        expect(rendered.find("▀") != std::string::npos ||
               rendered.find("█") != std::string::npos);
        expect(rendered.find(banner::tracked_name) != std::string::npos);
        expect(rendered.find(refrain::version::string()) == std::string::npos);

        const auto lines{split_lines(rendered)};
        expect(lines.size() == 9U);
        for (std::size_t index{0}; index < banner::k_wordmark_utf8.size();
             ++index) {
            expect(lines[index] == banner::k_wordmark_utf8[index]);
            expect(banner::line_columns(lines[index]) <= 64U);
        }
        expect(lines.back() == banner::tracked_name);
    };

    "repaired re glyph completes the lower-right stroke"_test = [] {
        namespace banner = refrain::core::banner;
        const auto utf8_rendered{
            banner::render({.terminal_width = 100, .utf8 = true})};
        const auto utf8_lines{split_lines(utf8_rendered)};
        expect(utf8_lines.size() == 9U);
        if (utf8_lines.size() == 9U) {
            // The `re` glyph starts at display column 25, byte offset 37.
            expect(utf8_lines[5].substr(37U, 19U) == "█████    ");
            expect(utf8_lines[6].substr(37U, 19U) == "████▀    ");
            expect(utf8_lines[7].substr(37U, 19U) == "▀███▀    ");
            expect(banner::line_columns(utf8_lines[5].substr(37U, 19U)) == 9U);
        }

        const auto ascii_rendered{
            banner::render({.terminal_width = 100, .utf8 = false})};
        const auto ascii_lines{split_lines(ascii_rendered)};
        expect(ascii_lines.size() == 9U);
        if (ascii_lines.size() == 9U) {
            expect(ascii_lines[5].substr(16U, 6U) == "###   ");
            expect(ascii_lines[6].substr(16U, 6U) == "###   ");
            expect(banner::line_columns(ascii_lines[5].substr(16U, 6U)) == 6U);
        }
    };

    "ASCII fallback is pure ASCII and left-aligned"_test = [] {
        namespace banner = refrain::core::banner;
        const auto rendered{
            banner::render({.terminal_width = 100, .utf8 = false})};
        expect(!contains_ansi(rendered));
        expect(!contains_non_ascii(rendered));
        expect(rendered.find('#') != std::string::npos);
        expect(rendered.find(banner::tracked_name) != std::string::npos);
        expect(rendered.find(refrain::version::string()) == std::string::npos);

        const auto lines{split_lines(rendered)};
        expect(lines.size() == 9U);
        for (std::size_t index{0}; index < banner::k_wordmark_ascii.size();
             ++index) {
            expect(lines[index] == banner::k_wordmark_ascii[index]);
        }
        expect(lines.back() == banner::tracked_name);
    };

    "banner fits exactly at its body width and compacts below it"_test = [] {
        namespace banner = refrain::core::banner;
        const auto utf8_wide{banner::render(
            {.terminal_width = banner::body_width(), .utf8 = true})};
        expect(split_lines(utf8_wide).size() == 9U);
        for (const auto line : split_lines(utf8_wide)) {
            expect(banner::line_columns(line) <= banner::body_width());
        }

        const auto utf8_narrow{banner::render(
            {.terminal_width = banner::body_width() - 1U, .utf8 = true})};
        expect(utf8_narrow == "REFRAIN\n");
    };

    "narrow terminal uses a compact non-wrapping form"_test = [] {
        namespace banner = refrain::core::banner;
        for (const bool utf8 : {true, false}) {
            for (const std::size_t width : {7U, 20U, 32U, 37U}) {
                const auto rendered{
                    banner::render({.terminal_width = width, .utf8 = utf8})};
                expect(!contains_ansi(rendered));
                const auto lines{split_lines(rendered)};
                expect(lines.size() == 1U);
                expect(!lines.empty());
                if (!lines.empty()) {
                    expect(lines.front() == banner::compact_name);
                    expect(banner::line_columns(lines.front()) <= width);
                }
            }
            expect(
                banner::render({.terminal_width = 6U, .utf8 = utf8}).empty());
        }
    };

    "unknown width renders one compact line without padding"_test = [] {
        const auto rendered{refrain::core::banner::render(
            {.terminal_width = 0, .utf8 = false})};
        expect(rendered == "REFRAIN\n");
        expect(!contains_ansi(rendered));
    };
};

} // namespace
