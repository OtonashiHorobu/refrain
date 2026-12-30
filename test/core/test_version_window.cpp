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
#include <limits>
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

    "core/version window rejects a bound past any representable version"_test =
        [] {
            // Protocol numbers and save-data versions are 32-bit quantities, so
            // a declaration reaching past that names nothing a wire format can
            // carry. Rejecting it also keeps the span arithmetic below
            // overflow-free: a window of "0-INT64_MAX" would otherwise make an
            // adjacency or containment step wrap into a negative bound.
            constexpr auto widest{std::numeric_limits<std::int64_t>::max()};
            const std::string saturation{"0-" + std::to_string(widest)};
            expect(!core::parse_version_window(saturation).has_value());
            expect(!core::parse_version_window(std::to_string(widest))
                        .has_value());
            // One past the type is not a decimal version at all.
            expect(
                !core::parse_version_window("9223372036854775808").has_value());
            // A negative bound is refused rather than normalised.
            expect(!core::parse_version_window("-5").has_value());
            expect(!core::parse_version_window("-5-7").has_value());
            // The ceiling itself is admissible, so the bound rejects only what
            // no format can carry.
            const std::string at_limit{
                "1-" + std::to_string(core::max_declared_version)};
            expect(core::parse_version_window(at_limit).has_value());
            const auto rejected{core::parse_version_window(saturation)};
            if (rejected) {
                return;
            }
            expect(rejected.error().message.find("declared range") !=
                   std::string_view::npos);
        };

    "core/hand-built window at the type maximum stays defined"_test = [] {
        // The parser is not the only way to build a window: a caller may derive
        // spans from independently computed limits. Adjacency and containment
        // must saturate at the end of the type instead of wrapping, which would
        // be undefined behaviour on the signed bounds.
        constexpr auto widest{std::numeric_limits<std::int64_t>::max()};
        auto window{core::version_window{}};
        window.add(core::version_span{widest, widest});
        window.add(core::version_span{widest - 1, widest - 1});
        expect(window.spans.size() == 1U);
        expect(window.accepts(widest));
        expect(window.accepts(widest - 1));
        expect(!window.accepts(widest - 2));
        const core::version_window bounded{
            {core::version_span{widest - 1, widest}},
        };
        expect(window.contained_by(bounded));
        expect(bounded.contained_by(window));
        expect(window.equivalent_to(bounded));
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

    "core/adjacent spans collapse into one entry"_test = [] {
        // A composition that confirms admitted versions one at a time must
        // advertise the same compact range as a hand-written declaration, so
        // the advertised text states the admitted set rather than the order it
        // was assembled in.
        auto window{core::version_window{}};
        for (std::int64_t version{762}; version <= 777; ++version) {
            window.add(core::version_span{version, version});
        }
        expect(window.spans.size() == 1U);
        expect(core::format_version_window(window) == "762-777");
        expect(window.equivalent_to(*core::parse_version_window("762-777")));
        // A gap keeps the entries separate, and an out-of-order add is sorted
        // so a later render is still canonical.
        window.add(core::version_span{700, 701});
        expect(window.spans.size() == 2U);
        expect(core::format_version_window(window) == "700-701, 762-777");
    };

    "core/declaration order does not change the admitted set"_test = [] {
        // Listing the same versions in a different order, or twice, admits
        // exactly what the declaration states.
        const auto forward{core::parse_version_window("770-772,764,765")};
        const auto reverse{core::parse_version_window("765,764,770-772")};
        const auto repeated{
            core::parse_version_window("764,764-765,770-771,772")};
        expect(forward.has_value());
        expect(reverse.has_value());
        expect(repeated.has_value());
        if (!forward || !reverse || !repeated) {
            return;
        }
        expect(forward->equivalent_to(*reverse));
        expect(forward->equivalent_to(*repeated));
        expect(core::format_version_window(*forward) ==
               core::format_version_window(*reverse));
        expect(core::format_version_window(*forward) == "764-765, 770-772");
        expect(!forward->accepts(766));
        expect(forward->accepts(772));
    };
};

} // namespace
