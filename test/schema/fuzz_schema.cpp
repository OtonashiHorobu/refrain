// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include "schema_oracle.hpp"

#include <schema/parser.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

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
    }
    return 0;
}
