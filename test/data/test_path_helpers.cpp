// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/utf8.hpp>
#include <refrain/data/path.hpp>

#include <boost/ut.hpp>

#include <string>
#include <string_view>

namespace {

using namespace boost::ut;
using refrain::data::is_valid_utf8;
using refrain::data::join_path;

/// Reference formula used by the former store/segment host-path helpers, kept
/// here as an equivalence oracle for the non-empty base and child they
/// received.
[[nodiscard]] auto legacy_store_join(std::string_view base,
                                     std::string_view child) -> std::string {
    std::string joined{base};
    if (joined.empty() || joined.back() != '/') {
        joined.push_back('/');
    }
    joined.append(child);
    return joined;
}

const suite path_helper_tests = [] {
    "join_path skips empty fragments and normalizes separators"_test = [] {
        expect(join_path("", "data") == "data");
        expect(join_path("data", "") == "data");
        expect(join_path("", "") == "");
        expect(join_path("data", "blob.idx") == "data/blob.idx");
        expect(join_path("data/", "blob.idx") == "data/blob.idx");
        expect(join_path("/srv/refrain", "content/blobs") ==
               "/srv/refrain/content/blobs");
        expect(join_path("/srv/refrain/", "/content") ==
               "/srv/refrain//content");
        expect(join_path("mods", "\xC3\xA9"
                                 "pack") == "mods/\xC3\xA9"
                                            "pack");
    };

    "join_path agrees with the store path formula on normalized roots"_test =
        [] {
            const std::string_view bases[]{
                "content",    "/srv/refrain",  "/srv/refrain/",
                "data/blobs", "relative/path",
            };
            const std::string_view children[]{
                "blobs.idx",
                "content/blobs",
                "ab/deadbeef",
                "segments/00000001.seg",
            };
            for (const auto base : bases) {
                for (const auto child : children) {
                    expect(join_path(base, child) ==
                           legacy_store_join(base, child));
                }
            }
        };

    "data is_valid_utf8 delegates to the core predicate"_test = [] {
        const std::string_view samples[]{
            "",
            "ascii/path",
            "\xC3\xA9"
            "/file",
            "\xF0\x9F\x98\x80",
            "\xED\xA0\x80",
            "\xC0\x80",
            "\xF4\x90\x80\x80",
            "\xC2",
            "\x80",
        };
        for (const auto sample : samples) {
            expect(is_valid_utf8(sample) ==
                   refrain::core::is_valid_utf8(sample));
        }
    };
};

} // namespace
