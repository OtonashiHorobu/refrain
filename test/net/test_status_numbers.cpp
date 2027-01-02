// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/data/json.hpp>
#include <refrain/net/status.hpp>

#include <boost/ut.hpp>

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace boost::ut;

namespace json = refrain::data::json;
namespace net = refrain::net;

using field_getter = std::int32_t (*)(const net::status_info &);

struct field_spec {
    std::string_view path{};
    std::string_view container{};
    std::string_view key{};
    field_getter get{nullptr};
};

constexpr field_spec fields[]{
    {"players.max", "players", "max",
     [](const net::status_info &info) { return info.max_players; }},
    {"players.online", "players", "online",
     [](const net::status_info &info) { return info.online_players; }},
    {"version.protocol", "version", "protocol",
     [](const net::status_info &info) { return info.protocol; }},
};

[[nodiscard]] auto field_document(const field_spec &field, json::value value)
    -> std::string {
    json::value::object_type inner{};
    inner.emplace(std::string{field.key}, std::move(value));
    json::value::object_type root{};
    root.emplace(std::string{field.container}, json::value{std::move(inner)});
    return json::value{std::move(root)}.dump();
}

[[nodiscard]] auto literal_document(const field_spec &field,
                                    std::string_view literal) -> std::string {
    return "{\"" + std::string{field.container} + "\":{\"" +
           std::string{field.key} + "\":" + std::string{literal} + "}}";
}

struct integer_case {
    std::string_view literal{};
    std::int32_t expected{0};
};

constexpr integer_case accepted_integers[]{
    {"0", 0},
    {"1", 1},
    {"777", 777},
    {"2147483647", std::numeric_limits<std::int32_t>::max()},
};

struct rejected_integer {
    std::string_view literal{};
    bool expect_field_diagnostic{true};
};

constexpr rejected_integer rejected_integers[]{
    {"-9223372036854775808", true}, {"-2147483649", true},
    {"-2147483648", true},          {"-1", true},
    {"2147483648", true},           {"4294967296", true},
    {"9223372036854775807", true},  {"9223372036854775808", false},
};

struct wrong_type_case {
    std::string_view name{};
    json::value value{};
    std::string_view diagnostic{};
};

[[nodiscard]] auto wrong_type_cases() -> std::vector<wrong_type_case> {
    return {
        {"object", json::value{json::value::object_type{}},
         "not an integer: object"},
        {"integer-valued real", json::value{1.0}, "not an integer: real"},
        {"real", json::value{1.5}, "not an integer: real"},
        {"string", json::value{"777"}, "not an integer: string"},
        {"null", json::value{nullptr}, "not an integer: null"},
        {"boolean true", json::value{true}, "not an integer: boolean"},
        {"boolean false", json::value{false}, "not an integer: boolean"},
        {"array", json::value{json::value::array_type{}},
         "not an integer: array"},
    };
}

[[nodiscard]] auto container_document(std::string_view container,
                                      json::value value) -> std::string {
    json::value::object_type root{};
    root.emplace(std::string{container}, std::move(value));
    return json::value{std::move(root)}.dump();
}

const suite tests = [] {
    "net/status accepts non-negative int32 boundary integers"_test = [] {
        for (const auto &field : fields) {
            for (const auto &entry : accepted_integers) {
                const auto parsed{net::parse_status_json(
                    literal_document(field, entry.literal))};
                expect(parsed.has_value())
                    << field.path << " = " << entry.literal;
                if (parsed) {
                    expect(field.get(*parsed) == entry.expected)
                        << field.path << " = " << entry.literal;
                }
            }
        }
        const auto all_max{net::parse_status_json(
            R"({"players":{"max":2147483647,"online":2147483647},"version":{"protocol":2147483647}})")};
        expect(all_max.has_value());
        if (all_max) {
            expect(all_max->max_players ==
                   std::numeric_limits<std::int32_t>::max());
            expect(all_max->online_players ==
                   std::numeric_limits<std::int32_t>::max());
            expect(all_max->protocol ==
                   std::numeric_limits<std::int32_t>::max());
        }
    };

    "net/status rejects out-of-range status integers before narrowing"_test =
        [] {
            for (const auto &field : fields) {
                for (const auto &entry : rejected_integers) {
                    const auto parsed{net::parse_status_json(
                        literal_document(field, entry.literal))};
                    expect(!parsed.has_value())
                        << field.path << " = " << entry.literal;
                    if (!parsed) {
                        expect(parsed.error().code ==
                               refrain::error_code::parse_error)
                            << field.path << " = " << entry.literal << ": "
                            << parsed.error().message;
                        if (entry.expect_field_diagnostic) {
                            expect(parsed.error().message.find(field.path) !=
                                   std::string::npos)
                                << parsed.error().message;
                            expect(parsed.error().message.find("int32 range") !=
                                   std::string::npos)
                                << parsed.error().message;
                        }
                    }
                }
            }
        };

    "net/status rejects present wrong-type status integers"_test = [] {
        const auto cases{wrong_type_cases()};
        for (const auto &field : fields) {
            for (const auto &entry : cases) {
                const auto parsed{
                    net::parse_status_json(field_document(field, entry.value))};
                expect(!parsed.has_value())
                    << field.path << " as " << entry.name;
                if (!parsed) {
                    expect(parsed.error().code ==
                           refrain::error_code::parse_error)
                        << field.path << " as " << entry.name;
                    expect(parsed.error().message.find(field.path) !=
                           std::string::npos)
                        << parsed.error().message;
                    expect(parsed.error().message.find(entry.diagnostic) !=
                           std::string::npos)
                        << parsed.error().message;
                }
            }
        }
    };

    "net/status rejects present non-object players and version"_test = [] {
        const auto cases{wrong_type_cases()};
        for (const std::string_view container : {"players", "version"}) {
            for (const auto &entry : cases) {
                // An empty object is a valid container with default fields.
                if (entry.value.is_object()) {
                    continue;
                }
                const auto parsed{net::parse_status_json(
                    container_document(container, entry.value))};
                expect(!parsed.has_value())
                    << container << " as " << entry.name;
                if (!parsed) {
                    expect(parsed.error().code ==
                           refrain::error_code::parse_error)
                        << container << " as " << entry.name;
                    expect(parsed.error().message.find("is not an object") !=
                           std::string::npos)
                        << parsed.error().message;
                }
            }
        }
    };

    "net/status keeps documented defaults when numeric fields are absent"_test =
        [] {
            const std::string_view documents[]{
                "{}",
                R"({"players":{},"version":{}})",
                R"({"players":{"max":5},"version":{"protocol":777}})",
            };
            for (const auto document : documents) {
                const auto parsed{net::parse_status_json(document)};
                expect(parsed.has_value()) << document;
                if (!parsed) {
                    continue;
                }
                if (document.find("\"max\"") == std::string_view::npos) {
                    expect(parsed->max_players == 20);
                } else {
                    expect(parsed->max_players == 5);
                }
                expect(parsed->online_players == 0);
                if (document.find("\"protocol\"") == std::string_view::npos) {
                    expect(parsed->protocol == 0);
                } else {
                    expect(parsed->protocol == 777);
                }
            }
        };
};

} // namespace
