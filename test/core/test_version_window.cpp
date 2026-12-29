// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// The version-window grammar is the single declaration form both a protocol
// provider's accepted protocol versions and the data-version migration window
// use. These tests pin the grammar (including every rejection, since an
// unparsable declaration that silently widened or narrowed the accepted set
// would decide handshakes invisibly) and the fail-closed behaviour of an
// absent or empty window.

#include <refrain/core/error.hpp>
#include <refrain/core/version_window.hpp>

#include <boost/ut.hpp>

#include <cstdint>
#include <string>
#include <string_view>

namespace {

using namespace boost::ut;

namespace core = refrain::core;

const suite tests = [] {
    "core/version window accepts a single declared version"_test = [] {
        const auto parsed{core::parse_version_window("777")};
        expect(parsed.has_value());
        if (!parsed) {
            return;
        }
        expect(parsed->accepts(777));
        expect(!parsed->accepts(776));
        expect(!parsed->accepts(778));
        expect(parsed->lowest() == 777);
        expect(parsed->highest() == 777);
    };

    "core/version window accepts both bounds of an inclusive range"_test = [] {
        const auto parsed{core::parse_version_window("5013-5023")};
        expect(parsed.has_value());
        if (!parsed) {
            return;
        }
        expect(parsed->accepts(5013));
        expect(parsed->accepts(5018));
        expect(parsed->accepts(5023));
        expect(!parsed->accepts(5012));
        expect(!parsed->accepts(5024));
        expect(parsed->lowest() == 5013);
        expect(parsed->highest() == 5023);
    };

    "core/version window accepts any listed entry"_test = [] {
        const auto parsed{core::parse_version_window("764,765,770-772")};
        expect(parsed.has_value());
        if (!parsed) {
            return;
        }
        expect(parsed->accepts(764));
        expect(parsed->accepts(765));
        expect(parsed->accepts(771));
        expect(!parsed->accepts(766));
        expect(!parsed->accepts(773));
        expect(parsed->lowest() == 764);
        expect(parsed->highest() == 772);
    };

    "core/version window ignores surrounding blanks"_test = [] {
        const auto parsed{core::parse_version_window(" 777 , 778- 779 \t")};
        expect(parsed.has_value());
        if (!parsed) {
            return;
        }
        expect(parsed->accepts(777));
        expect(parsed->accepts(778));
        expect(parsed->accepts(779));
        expect(!parsed->accepts(780));
    };

    "core/version window rejects malformed declarations"_test = [] {
        for (const std::string_view text :
             {std::string_view{}, std::string_view{"   "},
              std::string_view{","}, std::string_view{"777,"},
              std::string_view{",777"}, std::string_view{"777,,778"},
              std::string_view{"abc"}, std::string_view{"777x"},
              std::string_view{"7 7 7"}, std::string_view{"-777"},
              std::string_view{"777-"}, std::string_view{"5023-5013"},
              std::string_view{"+777"}, std::string_view{"0x777"},
              std::string_view{"777-778-779"}}) {
            const auto parsed{core::parse_version_window(text)};
            expect(!parsed.has_value());
        }
    };

    "core/version window bounds a hostile declaration"_test = [] {
        const std::string huge(4100, '7');
        expect(!core::parse_version_window(huge).has_value());
        std::string many{};
        for (int index = 0; index <= 64; ++index) {
            if (index != 0) {
                many += ',';
            }
            many += std::to_string(index);
        }
        expect(!core::parse_version_window(many).has_value());
        // Exactly at the entry ceiling still parses, so the bound rejects only
        // oversized input rather than a wide-but-legal window.
        std::string at_limit{};
        for (int index = 0; index < 64; ++index) {
            if (index != 0) {
                at_limit += ',';
            }
            at_limit += std::to_string(index);
        }
        expect(core::parse_version_window(at_limit).has_value());
    };

    "core/version error names the rejected declaration"_test = [] {
        const auto parsed{core::parse_version_window("777-776")};
        expect(!parsed.has_value());
        if (parsed) {
            return;
        }
        const std::string_view message{parsed.error().message};
        expect(message.find("777-776") != std::string_view::npos);
        expect(message.find("inverted") != std::string_view::npos);
        expect(parsed.error().code == refrain::error_code::parse_error);
    };

    "core/format window renders the grammar a declaration uses"_test = [] {
        const core::version_window single{
            {core::version_span{777, 777}},
        };
        expect(core::format_version_window(single) == "777");
        const core::version_window range{
            {core::version_span{5013, 5023}},
        };
        expect(core::format_version_window(range) == "5013-5023");
        const core::version_window mixed{
            {core::version_span{764, 764}, core::version_span{770, 772}},
        };
        expect(core::format_version_window(mixed) == "764, 770-772");
    };

    "core/format window round trips through the parser"_test = [] {
        for (const std::string_view text :
             {std::string_view{"777"}, std::string_view{"5013-5023"},
              std::string_view{"764, 770-772"}}) {
            const auto parsed{core::parse_version_window(text)};
            expect(parsed.has_value());
            if (!parsed) {
                continue;
            }
            expect(core::format_version_window(*parsed) == text);
            for (std::int64_t version{600}; version < 800; ++version) {
                expect(parsed->accepts(version) ==
                       core::parse_version_window(
                           core::format_version_window(*parsed))
                           ->accepts(version));
            }
        }
    };

    "core/an empty window accepts nothing and reports no bounds"_test = [] {
        const core::version_window empty{};
        expect(empty.empty());
        expect(!empty.accepts(0));
        expect(!empty.accepts(777));
        expect(!empty.lowest().has_value());
        expect(!empty.highest().has_value());
        expect(core::format_version_window(empty).empty());
    };

    "core/version zero is only accepted when explicitly declared"_test = [] {
        // A sentinel handshake number must not slip through a window that was
        // written for real protocol versions.
        const auto declared{core::parse_version_window("0-777")};
        expect(declared.has_value());
        if (declared) {
            expect(declared->accepts(0));
        }
        const auto normal{core::parse_version_window("777")};
        expect(normal.has_value());
        if (normal) {
            expect(!normal->accepts(0));
        }
    };
};

} // namespace
