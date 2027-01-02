// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/net/registry.hpp>

#include <boost/ut.hpp>

#include "support/scratch_directory.hpp"
#include "support/test_paths.hpp"

#include <cstdint>
#include <fstream>
#include <ios>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace boost::ut;

namespace net = refrain::net;

[[nodiscard]] auto load_catalog(std::string_view document)
    -> refrain::result<net::registry_catalog> {
    refrain::test_support::scratch_directory dir;
    const auto path{dir.path() / "protocol_registry.json"};
    {
        std::ofstream stream{path, std::ios::binary | std::ios::trunc};
        stream << document;
    }
    return net::registry_catalog::load(path.string());
}

[[nodiscard]] auto tag_document(std::string_view entries_json) -> std::string {
    return "{\"registries\":[],\"tags\":[{\"registry\":\"minecraft:test\","
           "\"tag\":\"minecraft:sample\",\"entries\":" +
           std::string{entries_json} + "}]}";
}

struct entries_case {
    std::string_view name{};
    std::string_view entries_json{};
    std::string_view diagnostic{};
};

const std::vector<entries_case> invalid_entries{
    {"object", "{}", "entries is not an array"},
    {"integer number", "7", "entries is not an array"},
    {"real number", "1.5", "entries is not an array"},
    {"string", "\"1\"", "entries is not an array"},
    {"null", "null", "entries is not an array"},
    {"boolean true", "true", "entries is not an array"},
    {"boolean false", "false", "entries is not an array"},
    {"string element", "[\"1\"]", "non-integer id"},
    {"null element", "[null]", "non-integer id"},
    {"negative element", "[-1]", "out-of-range id"},
    {"u32 overflow element", "[4294967296]", "out-of-range id"},
    {"int64 max element", "[9223372036854775807]", "out-of-range id"},
};

const suite tests = [] {
    "net/registry accepts valid tag entries and absent optional entries"_test = [] {
        const auto loaded{load_catalog(
            R"({"registries":[],"tags":[{"registry":"minecraft:test","tag":"minecraft:full","entries":[0,1,4294967295]},{"registry":"minecraft:test","tag":"minecraft:absent"}]})")};
        expect(loaded.has_value());
        if (!loaded) {
            return;
        }
        expect(loaded->registries().empty());
        expect(loaded->tags().size() == 2U);
        if (loaded->tags().size() != 2U) {
            return;
        }
        expect(loaded->tags()[0].entries ==
               std::vector<std::uint32_t>{
                   0U, 1U, std::numeric_limits<std::uint32_t>::max()});
        expect(loaded->tags()[0].registry == "minecraft:test");
        expect(loaded->tags()[0].tag == "minecraft:full");
        expect(loaded->tags()[1].entries.empty());
        expect(loaded->tags()[1].tag == "minecraft:absent");
    };

    "net/registry rejects present non-array tag entries"_test = [] {
        for (const auto &entry : invalid_entries) {
            const auto loaded{load_catalog(tag_document(entry.entries_json))};
            expect(!loaded.has_value())
                << entry.name << ": " << entry.entries_json;
            if (!loaded) {
                expect(loaded.error().code == refrain::error_code::parse_error)
                    << entry.name << ": " << loaded.error().message;
                expect(loaded.error().message.find(entry.diagnostic) !=
                       std::string::npos)
                    << entry.name << ": " << loaded.error().message;
            }
        }
    };

    "net/registry preserves absence semantics for optional tags"_test = [] {
        const auto loaded{load_catalog(R"({"registries":[]})")};
        expect(loaded.has_value());
        if (loaded) {
            expect(loaded->tags().empty());
        }
        const auto empty_tags{load_catalog(R"({"registries":[],"tags":[]})")};
        expect(empty_tags.has_value());
        if (empty_tags) {
            expect(empty_tags->tags().empty());
        }
    };

    "net/registry rejects present wrong-type sibling optional fields"_test = [] {
        const std::string_view documents[]{
            R"({"registries":[],"tags":{}})",
            R"({"registries":[],"tags":7})",
            R"({"registries":[],"tags":"x"})",
            R"({"registries":[],"tags":null})",
            R"({"registries":[],"tags":true})",
            R"({"registries":[],"tags":[null]})",
            R"({"registries":[],"tags":[7]})",
            R"({"registries":[],"tags":["x"]})",
            R"({"registries":[],"tags":[{},"tag":"x"]})",
            R"({"registries":[],"tags":[{"registry":{},"tag":"x"}]})",
            R"({"registries":[],"tags":[{"registry":"minecraft:test","tag":null}]})",
        };
        for (const auto document : documents) {
            const auto loaded{load_catalog(document)};
            expect(!loaded.has_value()) << document;
            if (!loaded) {
                expect(loaded.error().code == refrain::error_code::parse_error)
                    << document << ": " << loaded.error().message;
            }
        }
    };

    "net/registry rejects malformed required registry fields"_test = [] {
        const std::string_view documents[]{
            R"({"registries":null})",
            R"({"registries":{}})",
            R"({"registries":[null]})",
            R"({"registries":[{"entries":[]}]})",
            R"({"registries":[{"registry":null,"entries":[]}]})",
            R"({"registries":[{"registry":"minecraft:test"}]})",
            R"({"registries":[{"registry":"minecraft:test","entries":{}}]})",
            R"({"registries":[{"registry":"minecraft:test","entries":[{}]}]})",
            R"({"registries":[{"registry":"minecraft:test","entries":[{"name":"x","id":-1}]}]})",
            R"({"registries":[{"registry":"minecraft:test","entries":[{"name":"x","id":4294967296}]}]})",
        };
        for (const auto document : documents) {
            const auto loaded{load_catalog(document)};
            expect(!loaded.has_value()) << document;
            if (!loaded) {
                expect(loaded.error().code == refrain::error_code::parse_error)
                    << document << ": " << loaded.error().message;
            }
        }
    };

    "net/registry loads the vanilla protocol catalog"_test = [] {
        const auto loaded{net::registry_catalog::load(
            std::string{REFRAIN_SOURCE_DIR} +
            "/content/vanilla/26.3/protocol_registry.json")};
        expect(loaded.has_value());
        if (loaded) {
            expect(!loaded->registries().empty());
            expect(!loaded->tags().empty());
        }
    };
};

} // namespace
