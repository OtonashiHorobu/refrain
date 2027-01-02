// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include "schema_oracle.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace refrain::test {
namespace {
using namespace schema;

// Schema strings have five escapes. C and JSON quoting would introduce
// octal or Unicode escapes that the schema lexer does not accept.
auto quoted_literal(std::string_view text) -> std::string {
    std::string out{'"'};
    for (char c : text) {
        switch (c) {
        case '\\':
            out += "\\\\";
            break;
        case '\"':
            out += "\\\"";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\r':
            out += "\\r";
            break;
        default:
            out += c;
        }
    }
    return out + '"';
}

auto default_literal(const field_decl &field, std::string_view text)
    -> std::string {
    switch (field.default_kind) {
    case attribute_argument_kind::integer:
        return std::to_string(field.default_integer);
    case attribute_argument_kind::string:
        return quoted_literal(text);
    case attribute_argument_kind::floating:
    case attribute_argument_kind::identifier:
        return std::string{text};
    }
    return {};
}

template <class T, class Render>
auto comma_list(const std::vector<T> &items, Render render) -> std::string {
    std::string out;
    for (const auto &item : items) {
        if (!out.empty())
            out += ", ";
        out += render(item);
    }
    return out;
}

auto type_text(const type_ref &type) -> std::string {
    if (type.arguments.empty())
        return type.name;
    return type.name + "<" + comma_list(type.arguments, type_text) + ">";
}

auto prefix(std::string_view doc, const std::vector<attribute> &attributes)
    -> std::string {
    std::string out;
    if (!doc.empty()) {
        out += "/// ";
        for (char c : doc) {
            out += c;
            if (c == '\n')
                out += "/// ";
        }
        out += '\n';
    }
    for (const auto &attr : attributes) {
        out += "#[" + attr.name;
        if (!attr.arguments.empty()) {
            out += "(" +
                   comma_list(
                       attr.arguments,
                       [](const attribute_argument &arg) {
                           return (arg.name ? *arg.name + "=" : "") +
                                  (arg.kind == attribute_argument_kind::string
                                       ? quoted_literal(arg.text)
                                       : arg.text);
                       }) +
                   ")";
        }
        out += "] ";
    }
    return out;
}

auto signature(const std::vector<field_decl> &parameters, bool has_return,
               const type_ref &result_type) -> std::string {
    auto out = "(" +
               comma_list(parameters,
                          [](const field_decl &p) {
                              return prefix({}, p.attributes) +
                                     (p.out ? "out " : "in ") +
                                     type_text(p.type) + " " + p.name;
                          }) +
               ")";
    if (has_return)
        out += " -> " + type_text(result_type);
    return out + ";\n";
}

auto metadata(const service_decl &s) -> std::string {
    std::string out =
        "side = " + s.side + "; thread = " + s.thread +
        "; composition = " + s.composition + "; scope = " + s.scope +
        "; isolatable = " + (s.isolatable ? "true" : "false") + ";\n";
    const auto list = [&](std::string_view name,
                          const std::vector<std::string> &items) {
        if (!items.empty()) {
            out += name;
            out += " = [" + comma_list(items, quoted_literal) + "];\n";
        }
    };
    list("provides", s.provides);
    list("requires", s.requires_list);
    list("capabilities", s.capabilities);
    list("emits", s.emits);
    list("consumes", s.consumes);
    list("extensions", s.extensions);
    return out;
}

auto render(const declaration &d, dialect kind) -> std::string {
    using enum declaration_kind;
    auto out = prefix(d.documentation, d.attributes);
    out += declaration_kind_name(d.kind);
    if (d.kind != handle) {
        out += " ";
        out += d.kind == packet ? quoted_literal(d.name) : d.name;
    }
    switch (d.kind) {
    case callback:
        return out + " = fn" +
               signature(d.callback_parameters, d.callback_has_return,
                         d.callback_return);
    case enumeration:
    case flags:
        out += " : " + d.underlying + " {\n";
        for (const auto &e : d.entries) {
            out += prefix(e.documentation, {}) + e.name;
            if (e.value)
                out += " = " + std::to_string(*e.value);
            out += ",\n";
        }
        break;
    case service:
    case extension:
        if (d.kind == service) {
            out += " : " + d.service.version + " {\n" + metadata(d.service);
        } else {
            out += " : " + d.extension.version + " {\nextends = " +
                   quoted_literal(d.extension.extends_service) +
                   "; capability = " + quoted_literal(d.extension.capability) +
                   ";\n";
        }
        for (const auto &m : d.methods) {
            out += prefix(m.documentation, m.attributes) + "fn " + m.name +
                   signature(m.parameters, m.has_return, m.return_type);
        }
        break;
    case structure:
    case event:
    case packet:
    case record:
        if (d.packet_id)
            out += " = " + std::to_string(*d.packet_id);
        out += " {\n";
        if (!d.event_dispatch.empty())
            out += "dispatch = " + d.event_dispatch + ";\n";
        for (const auto &f : d.fields) {
            out += prefix(f.documentation, f.attributes);
            out += kind == dialect::rsc ? f.name + ": " + type_text(f.type)
                                        : type_text(f.type) + " " + f.name;
            if (f.default_value)
                out += " = " + default_literal(f, *f.default_value);
            out += ";\n";
        }
        break;
    case handle:
        return out + "<" + d.name + ">;\n";
    }
    return out + "}\n";
}

auto same_argument(const attribute_argument &a, const attribute_argument &b)
    -> bool {
    const auto values = [](const attribute_argument &v) {
        return std::tie(v.name, v.kind, v.text);
    };
    return values(a) == values(b);
}

auto same_attribute(const attribute &a, const attribute &b) -> bool {
    const auto values = [](const attribute &v) { return std::tie(v.name); };
    return values(a) == values(b) &&
           std::ranges::equal(a.arguments, b.arguments, same_argument);
}

auto same_type(const type_ref &a, const type_ref &b) -> bool {
    const auto values = [](const type_ref &v) { return std::tie(v.name); };
    return values(a) == values(b) &&
           std::ranges::equal(a.arguments, b.arguments, same_type);
}

auto same_default(const field_decl &a, const field_decl &b) -> bool {
    if (a.default_value.has_value() != b.default_value.has_value()) {
        return false;
    }
    if (!a.default_value.has_value()) {
        return true;
    }
    if (a.default_kind != b.default_kind) {
        return false;
    }
    if (a.default_kind == attribute_argument_kind::integer) {
        return a.default_integer == b.default_integer;
    }
    return a.default_value == b.default_value;
}

auto same_field(const field_decl &a, const field_decl &b) -> bool {
    const auto values = [](const field_decl &v) {
        return std::tie(v.name, v.out, v.documentation);
    };
    return values(a) == values(b) && same_type(a.type, b.type) &&
           same_default(a, b) &&
           std::ranges::equal(a.attributes, b.attributes, same_attribute);
}

auto same_method(const method_decl &a, const method_decl &b) -> bool {
    const auto values = [](const method_decl &v) {
        return std::tie(v.name, v.has_return, v.documentation);
    };
    return values(a) == values(b) && same_type(a.return_type, b.return_type) &&
           std::ranges::equal(a.attributes, b.attributes, same_attribute) &&
           std::ranges::equal(a.parameters, b.parameters, same_field);
}

auto same_entry(const enum_entry &a, const enum_entry &b) -> bool {
    const auto values = [](const enum_entry &v) {
        return std::tie(v.name, v.value, v.documentation);
    };
    return values(a) == values(b);
}

auto same_service(const service_decl &a, const service_decl &b) -> bool {
    const auto values = [](const service_decl &v) {
        return std::tie(v.version, v.side, v.thread, v.composition, v.scope,
                        v.isolatable, v.provides, v.requires_list,
                        v.capabilities, v.emits, v.consumes, v.extensions);
    };
    return values(a) == values(b);
}

auto same_declaration(const declaration &a, const declaration &b) -> bool {
    const auto values = [](const declaration &v) {
        return std::tie(v.kind, v.name, v.documentation, v.packet_id,
                        v.underlying, v.extension.version,
                        v.extension.extends_service, v.extension.capability,
                        v.callback_has_return, v.event_dispatch);
    };
    return values(a) == values(b) && same_service(a.service, b.service) &&
           std::ranges::equal(a.attributes, b.attributes, same_attribute) &&
           std::ranges::equal(a.fields, b.fields, same_field) &&
           std::ranges::equal(a.entries, b.entries, same_entry) &&
           std::ranges::equal(a.methods, b.methods, same_method) &&
           std::ranges::equal(a.callback_parameters, b.callback_parameters,
                              same_field) &&
           same_type(a.callback_return, b.callback_return);
}

} // namespace

auto emit_schema(const schema::source_unit &unit) -> std::string {
    auto out = "module " + unit.module + ";\nversion " + unit.version + ";\n";
    for (const auto &path : unit.imports)
        out += "import " + path + ";\n";
    for (const auto &decl : unit.declarations)
        out += render(decl, unit.kind);
    return out;
}

auto same_schema(const schema::source_unit &a, const schema::source_unit &b)
    -> bool {
    const auto values = [](const schema::source_unit &v) {
        return std::tie(v.kind, v.path, v.module, v.version, v.imports);
    };
    return values(a) == values(b) &&
           std::ranges::equal(a.declarations, b.declarations, same_declaration);
}

} // namespace refrain::test
