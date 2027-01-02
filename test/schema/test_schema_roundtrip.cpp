// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// The oracle is an independent second rendering of the schema syntax: it
// turns a parsed tree back into schema text without the emitters that produce
// sdk/generated. Three invariants are checked here. Parse, emit, parse again
// and compare the trees: rendering must not invent, drop or reorder structure.
// Emit twice and compare the text: the pair is a fixed point, so a shape the
// parser accepts but the oracle cannot re-render fails here instead of inside
// the fuzz target. Compile the input and the emitted text with the validator:
// rewriting must not change whether the validator accepts the schema. The
// invariants cover every schema the generator compiles, every checked-in fuzz
// seed and every conformance example in the grammar specification.

#include "schema_oracle.hpp"
#include "schema_test_util.hpp"

#include <refrain/core/io.hpp>

#include <schema/parser.hpp>
#include <schema/schema.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace refrain {
namespace {

namespace ut = boost::ut;
using namespace boost::ut;

struct parsed_unit {
    std::optional<schema::source_unit> unit;
    std::string diagnostics;
    std::size_t entries{0};
};

[[nodiscard]] auto parse_text(const schema::dialect kind,
                              const std::string &path,
                              const std::string_view text) -> parsed_unit {
    schema::diagnostics sink;
    auto unit{schema::parse_schema({kind, path}, text, sink)};
    return {std::move(unit), sink.format(), sink.size()};
}

[[nodiscard]] auto read_corpus(const std::string &name)
    -> refrain::result<std::string> {
    return core::io::read_text((std::filesystem::path{REFRAIN_SOURCE_DIR} /
                                "test" / "schema" / "corpus" / name)
                                   .string());
}

[[nodiscard]] auto corpus_dialect(const std::string &name) -> schema::dialect {
    return std::filesystem::path{name}.extension() == ".ridl"
               ? schema::dialect::ridl
               : schema::dialect::rsc;
}

/// Returns the failing stage, or an empty string when the text is a fixed
/// point of parse and emit.
[[nodiscard]] auto oracle_fixed_point(const schema::dialect kind,
                                      const std::string &label,
                                      const std::string_view text)
    -> std::string {
    const auto first{parse_text(kind, label, text)};
    if (!first.unit.has_value()) {
        return "input does not parse: " + first.diagnostics;
    }
    const auto emitted{test::emit_schema(*first.unit)};
    const auto second{parse_text(kind, label, emitted)};
    if (!second.unit.has_value()) {
        return "oracle text does not parse: " + second.diagnostics +
               "\n--- oracle ---\n" + emitted;
    }
    if (!test::same_schema(*first.unit, *second.unit)) {
        return "tree changed after reparse\n--- oracle ---\n" + emitted;
    }
    if (test::emit_schema(*second.unit) != emitted) {
        return "oracle emission is not idempotent";
    }
    const auto compiled{test::compile({{label, kind, std::string{text}}})};
    const auto emitted_compiled{test::compile({{label, kind, emitted}})};
    if (compiled.program.has_value() != emitted_compiled.program.has_value() ||
        compiled.diagnostics.empty() != emitted_compiled.diagnostics.empty()) {
        return "validator result changed after re-emitting\n--- oracle ---\n" +
               emitted + "\n--- diagnostics ---\n" +
               emitted_compiled.diagnostics;
    }
    return {};
}

struct spec_example {
    std::size_t line{0};
    schema::dialect dialect{schema::dialect::rsc};
    bool accept{true};
    std::string diagnostic;
    std::string text;
};

struct spec_document {
    std::vector<spec_example> examples;
    std::vector<std::string> errors;
};

// The markdown annotation is deliberately small: key=value pairs where a
// value is either a bare word or a double-quoted string without escapes.
[[nodiscard]] auto parse_annotation(const std::string &line, spec_example &out,
                                    std::string &error) -> bool {
    constexpr std::string_view prefix{"<!-- schema-example "};
    constexpr std::string_view suffix{" -->"};
    if (!line.starts_with(prefix) || !line.ends_with(suffix)) {
        error = "malformed schema-example annotation";
        return false;
    }
    const std::string_view body{line.data() + prefix.size(),
                                line.size() - prefix.size() - suffix.size()};
    std::size_t pos{0};
    bool have_dialect{false};
    bool have_expect{false};
    while (pos < body.size()) {
        while (pos < body.size() && body[pos] == ' ') {
            ++pos;
        }
        if (pos == body.size()) {
            break;
        }
        const auto key_start{pos};
        while (pos < body.size() && body[pos] != '=' && body[pos] != ' ') {
            ++pos;
        }
        const auto key{body.substr(key_start, pos - key_start)};
        if (pos >= body.size() || body[pos] != '=') {
            error = "annotation field without '='";
            return false;
        }
        ++pos;
        std::string value;
        if (pos < body.size() && body[pos] == '"') {
            ++pos;
            const auto value_start{pos};
            while (pos < body.size() && body[pos] != '"') {
                ++pos;
            }
            if (pos >= body.size()) {
                error = "unterminated quoted annotation value";
                return false;
            }
            value = std::string{body.substr(value_start, pos - value_start)};
            ++pos;
        } else {
            const auto value_start{pos};
            while (pos < body.size() && body[pos] != ' ') {
                ++pos;
            }
            value = std::string{body.substr(value_start, pos - value_start)};
        }
        if (key == "dialect") {
            if (have_dialect) {
                error = "duplicate dialect field";
                return false;
            }
            if (value == "ridl") {
                out.dialect = schema::dialect::ridl;
            } else if (value == "rsc") {
                out.dialect = schema::dialect::rsc;
            } else {
                error = "unknown dialect '" + value + "'";
                return false;
            }
            have_dialect = true;
        } else if (key == "expect") {
            if (have_expect) {
                error = "duplicate expect field";
                return false;
            }
            if (value == "accept") {
                out.accept = true;
            } else if (value == "reject") {
                out.accept = false;
            } else {
                error = "unknown expectation '" + value + "'";
                return false;
            }
            have_expect = true;
        } else if (key == "diagnostic") {
            out.diagnostic = std::move(value);
        } else {
            error = "unknown annotation field '" + std::string{key} + "'";
            return false;
        }
    }
    if (!have_dialect || !have_expect) {
        error = "annotation needs dialect and expect";
        return false;
    }
    if (out.accept && !out.diagnostic.empty()) {
        error = "accept example must not name a diagnostic";
        return false;
    }
    if (!out.accept && out.diagnostic.empty()) {
        error = "reject example needs a diagnostic substring";
        return false;
    }
    return true;
}

[[nodiscard]] auto extract_spec_examples(const std::string_view markdown)
    -> spec_document {
    std::vector<std::string> lines;
    std::size_t start{0};
    while (start <= markdown.size()) {
        const auto newline{markdown.find('\n', start)};
        const auto end{newline == std::string_view::npos ? markdown.size()
                                                         : newline};
        std::string line{markdown.substr(start, end - start)};
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(std::move(line));
        if (newline == std::string_view::npos) {
            break;
        }
        start = newline + 1;
    }

    spec_document out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const auto &line{lines[i]};
        if (line.starts_with("<!-- schema-example")) {
            spec_example example;
            example.line = i + 1;
            std::string error;
            if (!parse_annotation(line, example, error)) {
                out.errors.push_back("line " + std::to_string(i + 1) + ": " +
                                     error);
                continue;
            }
            ++i;
            if (i >= lines.size()) {
                out.errors.push_back("line " + std::to_string(example.line) +
                                     ": annotation is not followed by a fence");
                break;
            }
            const std::string fence{example.dialect == schema::dialect::ridl
                                        ? "```ridl"
                                        : "```rsc"};
            if (lines[i] != fence) {
                out.errors.push_back("line " + std::to_string(example.line) +
                                     ": expected " + fence +
                                     " after annotation");
                continue;
            }
            ++i;
            bool closed{false};
            std::string text;
            for (; i < lines.size(); ++i) {
                if (lines[i] == "```") {
                    closed = true;
                    break;
                }
                text += lines[i];
                text += '\n';
            }
            if (!closed) {
                out.errors.push_back("line " + std::to_string(example.line) +
                                     ": schema block has no closing fence");
                break;
            }
            example.text = std::move(text);
            out.examples.push_back(std::move(example));
            continue;
        }
        if (line == "```ridl" || line == "```rsc") {
            out.errors.push_back("line " + std::to_string(i + 1) +
                                 ": schema block has no annotation");
            bool closed{false};
            for (++i; i < lines.size(); ++i) {
                if (lines[i] == "```") {
                    closed = true;
                    break;
                }
            }
            if (!closed) {
                out.errors.push_back(
                    "line " + std::to_string(i + 1) +
                    ": unannotated schema block has no closing fence");
                break;
            }
        }
    }
    return out;
}

const suite schema_roundtrip_tests = [] {
    "schema specification examples match parser and validator"_test = [] {
        const auto path{std::filesystem::path{REFRAIN_SOURCE_DIR} / "docs" /
                        "spec" / "schema.md"};
        const auto markdown{core::io::read_text(path.string())};
        expect(markdown.has_value()) << path.string();
        if (!markdown.has_value()) {
            return;
        }
        const auto document{extract_spec_examples(*markdown)};
        for (const auto &error : document.errors) {
            expect(false) << error;
        }
        expect(document.errors.empty());
        expect(!document.examples.empty());

        std::set<std::string> accepted_declarations;
        std::set<std::string> accepted_dialects;
        std::set<std::string> rejected_dialects;
        for (const auto &example : document.examples) {
            const auto label{"schema.md:" + std::to_string(example.line)};
            const auto path_label{
                label +
                (example.dialect == schema::dialect::ridl ? ".ridl" : ".rsc")};
            const auto dialect_name{example.dialect == schema::dialect::ridl
                                        ? std::string{"ridl"}
                                        : std::string{"rsc"}};
            const auto parsed{
                parse_text(example.dialect, path_label, example.text)};
            const auto compiled{test::compile({test::schema_source{
                path_label, example.dialect, example.text}})};
            if (example.accept) {
                expect(parsed.unit.has_value())
                    << label << ": " << parsed.diagnostics;
                expect(compiled.program.has_value())
                    << label << ": " << compiled.diagnostics;
                expect(compiled.diagnostics.empty())
                    << label << ": " << compiled.diagnostics;
                if (parsed.unit.has_value()) {
                    accepted_dialects.insert(dialect_name);
                    for (const auto &decl : parsed.unit->declarations) {
                        accepted_declarations.insert(
                            schema::declaration_kind_name(decl.kind));
                    }
                    const auto fixed{oracle_fixed_point(
                        example.dialect, path_label, example.text)};
                    expect(fixed.empty()) << label << ": " << fixed;
                }
            } else {
                expect(!compiled.program.has_value()) << label;
                expect(!parsed.diagnostics.empty() ||
                       !compiled.diagnostics.empty())
                    << label;
                const auto &diagnostics = !parsed.diagnostics.empty()
                                              ? parsed.diagnostics
                                              : compiled.diagnostics;
                expect(diagnostics.find(example.diagnostic) !=
                       std::string::npos)
                    << label << ": expected '" << example.diagnostic
                    << "' in: " << diagnostics;
                if (compiled.diagnostics.find(example.diagnostic) !=
                        std::string::npos ||
                    parsed.diagnostics.find(example.diagnostic) !=
                        std::string::npos) {
                    rejected_dialects.insert(dialect_name);
                }
            }
        }
        expect(accepted_dialects.contains("ridl"));
        expect(accepted_dialects.contains("rsc"));
        expect(rejected_dialects.contains("ridl"));
        expect(rejected_dialects.contains("rsc"));
        const std::vector<std::string> kinds{
            "struct", "enum",    "flags",    "packet", "record",
            "handle", "service", "callback", "event",  "extension"};
        for (const auto &kind : kinds) {
            expect(accepted_declarations.contains(kind)) << kind;
        }
    };

    "every schema fixture round trips through the oracle"_test = [] {
        // The fixture list is the generator's input set, so the round trip
        // covers exactly the schemas that produce shipped code.
        auto discovered{schema::discover_sources(
            {std::filesystem::path{REFRAIN_SOURCE_DIR} / "schema",
             std::filesystem::path{REFRAIN_SOURCE_DIR} / "sdk" / "idl"})};
        expect(discovered.has_value());
        if (!discovered.has_value()) {
            return;
        }
        expect(discovered->size() > 10) << "found " << discovered->size();
        for (const auto &fixture : *discovered) {
            const auto fixed{
                oracle_fixed_point(fixture.kind, fixture.path, fixture.text)};
            expect(fixed.empty()) << fixture.path << ": " << fixed;
        }
    };

    "oracle preserves default literal kinds and validates emitted text"_test =
        [] {
            const std::string text{"module refrain::spec::defaults;\n"
                                   "version 2;\n"
                                   "\n"
                                   "struct item {\n"
                                   "    signed_value: i32 = -7;\n"
                                   "    hex_value: u32 = 0x8;\n"
                                   "    enabled: bool = true;\n"
                                   "    disabled: bool = false;\n"
                                   "    label: string = \"none\";\n"
                                   "    optional_count: optional<u32> = 3;\n"
                                   "}\n"};
            const auto compiled{
                test::compile({{"defaults.rsc", schema::dialect::rsc, text}})};
            expect(compiled.program.has_value()) << compiled.diagnostics;
            expect(compiled.diagnostics.empty());
            const auto fixed{
                oracle_fixed_point(schema::dialect::rsc, "defaults.rsc", text)};
            expect(fixed.empty()) << fixed;
            const auto parsed{
                parse_text(schema::dialect::rsc, "defaults.rsc", text)};
            expect(parsed.unit.has_value()) << parsed.diagnostics;
            if (!parsed.unit.has_value()) {
                return;
            }
            const auto emitted{test::emit_schema(*parsed.unit)};
            const auto reparsed{
                parse_text(schema::dialect::rsc, "defaults.rsc", emitted)};
            expect(reparsed.unit.has_value()) << reparsed.diagnostics;
            if (!reparsed.unit.has_value()) {
                return;
            }
            const auto &fields{reparsed.unit->declarations.front().fields};
            expect(fields.size() == 6);
            if (fields.size() != 6) {
                return;
            }
            expect(fields[0].default_kind ==
                   schema::attribute_argument_kind::integer);
            expect(fields[0].default_integer == -7);
            expect(fields[0].default_value == "-7");
            expect(fields[1].default_kind ==
                   schema::attribute_argument_kind::integer);
            expect(fields[1].default_integer == 8);
            expect(fields[1].default_value == "8");
            expect(fields[2].default_kind ==
                   schema::attribute_argument_kind::identifier);
            expect(fields[2].default_value == "true");
            expect(fields[3].default_kind ==
                   schema::attribute_argument_kind::identifier);
            expect(fields[3].default_value == "false");
            expect(fields[4].default_kind ==
                   schema::attribute_argument_kind::string);
            expect(fields[4].default_value == "none");
            expect(fields[5].default_kind ==
                   schema::attribute_argument_kind::integer);
            expect(fields[5].default_integer == 3);
        };

    "schema comparison distinguishes default literal kinds and values"_test =
        [] {
            const auto schema_with = [](std::string_view field) {
                return "module refrain::spec::defaults;\nversion 2;\n"
                       "struct item {\n    " +
                       std::string{field} + "\n}\n";
            };
            const auto same = [](const std::string &left,
                                 const std::string &right) {
                const auto first{
                    parse_text(schema::dialect::rsc, "compare.rsc", left)};
                const auto second{
                    parse_text(schema::dialect::rsc, "compare.rsc", right)};
                expect(first.unit.has_value()) << first.diagnostics;
                expect(second.unit.has_value()) << second.diagnostics;
                return first.unit.has_value() && second.unit.has_value() &&
                       test::same_schema(*first.unit, *second.unit);
            };
            expect(same(schema_with("count: u32 = 7;"),
                        schema_with("count: u32 = 0x7;")));
            expect(!same(schema_with("count: u32 = 7;"),
                         schema_with("count: u32 = \"7\";")));
            expect(!same(schema_with("count: u32 = 7;"),
                         schema_with("count: u32 = 8;")));
            expect(!same(schema_with("enabled: bool = true;"),
                         schema_with("enabled: bool = \"true\";")));
            expect(!same(schema_with("enabled: bool = true;"),
                         schema_with("enabled: bool = false;")));
            expect(!same(schema_with("label: string = \"none\";"),
                         schema_with("label: string = \"other\";")));
        };

    "corpus seeds round trip through the oracle"_test = [] {
        const std::vector<std::string> seeds{"contracts.ridl", "layouts.rsc"};
        std::size_t checked{0};
        for (const auto &name : seeds) {
            const auto text{read_corpus(name)};
            expect(text.has_value()) << name;
            if (!text.has_value()) {
                continue;
            }
            ++checked;
            const auto fixed{
                oracle_fixed_point(corpus_dialect(name), name, *text)};
            expect(fixed.empty()) << name << ": " << fixed;
        }
        expect(checked == seeds.size());
    };

    "corpus rejects malformed, truncated and deep input"_test = [] {
        struct reject {
            std::string file;
            std::string_view needle;
        };
        const std::vector<reject> cases{
            {"malformed", "invalid escape sequence"},
            {"truncated", "found end of file"},
            {"too-deep", "type nesting exceeds the maximum depth of 64"},
        };
        std::size_t checked{0};
        for (const auto &entry : cases) {
            const auto text{read_corpus(entry.file)};
            expect(text.has_value()) << entry.file;
            if (!text.has_value()) {
                continue;
            }
            ++checked;
            const auto parsed{
                parse_text(corpus_dialect(entry.file), entry.file, *text)};
            expect(!parsed.unit.has_value()) << entry.file;
            expect(parsed.entries > 0) << entry.file;
            expect(parsed.entries <= schema::diagnostics::max_entries)
                << entry.file;
            expect(parsed.diagnostics.find(entry.needle) != std::string::npos)
                << entry.file << ": " << parsed.diagnostics;
        }
        expect(checked == cases.size());
    };
};

} // namespace
} // namespace refrain
