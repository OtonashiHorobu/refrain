// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include "schema_oracle.hpp"

#include <schema/parser.hpp>
#include <schema/sema.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data,
                                      std::size_t size) {
    using namespace refrain;
    if (size > 65536) {
        return 0;
    }
    const std::string_view source{reinterpret_cast<const char *>(data), size};
    for (auto kind : {schema::dialect::rsc, schema::dialect::ridl}) {
        schema::diagnostics sink;
        const schema::parse_request request{kind, "input"};
        const auto unit = schema::parse_schema(request, source, sink);
        if (unit.has_value() != sink.empty() ||
            sink.entries().size() > schema::diagnostics::max_entries) {
            std::abort();
        }
        if (!unit) {
            continue;
        }
        const auto emitted = test::emit_schema(*unit);
        schema::diagnostics reparse_sink;
        const auto reparsed =
            schema::parse_schema(request, emitted, reparse_sink);
        if (!reparsed || !reparse_sink.empty() ||
            !test::same_schema(*unit, *reparsed) ||
            test::emit_schema(*reparsed) != emitted) {
            std::abort();
        }
        const auto validate = [](const schema::source_unit &parsed,
                                 schema::diagnostics &semantic_sink) {
            const auto program{schema::analyze(
                std::vector<schema::source_unit>{parsed}, semantic_sink)};
            if (program.has_value() != semantic_sink.empty() ||
                semantic_sink.entries().size() >
                    schema::diagnostics::max_entries) {
                std::abort();
            }
            return program.has_value();
        };
        schema::diagnostics original_semantics;
        schema::diagnostics emitted_semantics;
        if (validate(*unit, original_semantics) !=
            validate(*reparsed, emitted_semantics)) {
            std::abort();
        }
    }
    return 0;
}
