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
        expect(refrain::core::banner::body_width() <= 64U);
        expect(refrain::core::banner::line_columns(
                   refrain::core::banner::tracked_name) > 7U);
    };

    "wide UTF-8 banner centers the wordmark, tracked name and version"_test =
        [] {
            const auto version{refrain::version::string()};
            const auto rendered{refrain::core::banner::render(
                {.terminal_width = 100, .utf8 = true, .version = version})};
            expect(!contains_ansi(rendered));
            expect(rendered.find("▀") != std::string::npos ||
                   rendered.find("█") != std::string::npos);
            expect(rendered.find(refrain::core::banner::tracked_name) !=
                   std::string::npos);
            expect(rendered.find(version) != std::string::npos);

            const auto lines{split_lines(rendered)};
            expect(lines.size() == 10U);
            for (const auto line : lines) {
                const auto columns{refrain::core::banner::line_columns(line)};
                expect(columns <= 100U);
                const auto leading{line.find_first_not_of(' ')};
                if (line.find(refrain::core::banner::tracked_name) !=
                    std::string_view::npos) {
                    const auto width{refrain::core::banner::line_columns(
                        refrain::core::banner::tracked_name)};
                    expect(leading == (100U - width) / 2U);
                    expect(columns == (100U - width) / 2U + width);
                } else if (line.find(version) != std::string_view::npos) {
                    expect(
                        leading ==
                        (100U - refrain::core::banner::line_columns(version)) /
                            2U);
                } else {
                    // Art rows are padded to the common body width before
                    // centering; their glyphs may begin with internal blanks.
                    const auto body{refrain::core::banner::body_width()};
                    const auto pad{(100U - body) / 2U};
                    expect(columns == pad + body);
                    expect(leading >= pad);
                }
            }
        };

    "ASCII fallback is pure ASCII and renders the wordmark"_test = [] {
        const auto version{refrain::version::string()};
        const auto rendered{refrain::core::banner::render(
            {.terminal_width = 100, .utf8 = false, .version = version})};
        expect(!contains_ansi(rendered));
        expect(!contains_non_ascii(rendered));
        expect(rendered.find('#') != std::string::npos);
        expect(rendered.find(refrain::core::banner::tracked_name) !=
               std::string::npos);
        expect(rendered.find(version) != std::string::npos);
    };

    "narrow terminal uses a compact non-wrapping form"_test = [] {
        const auto version{refrain::version::string()};
        for (const std::size_t width : {20U, 32U, 40U}) {
            const auto rendered{refrain::core::banner::render(
                {.terminal_width = width, .utf8 = true, .version = version})};
            expect(!contains_ansi(rendered));
            const auto lines{split_lines(rendered)};
            expect(lines.size() == 1U);
            expect(!lines.empty());
            for (const auto line : lines) {
                expect(refrain::core::banner::line_columns(line) <= width);
            }
            expect(lines.front().find("REFRAIN") != std::string_view::npos ||
                   lines.front().find(version) != std::string_view::npos);
        }
    };

    "unknown width renders one compact line without padding"_test = [] {
        const auto rendered{
            refrain::core::banner::render({.terminal_width = 0,
                                           .utf8 = false,
                                           .version = "Refrain 0.1.0-alpha"})};
        expect(rendered == "REFRAIN 0.1.0-alpha\n");
        expect(!contains_ansi(rendered));
    };
};

} // namespace
