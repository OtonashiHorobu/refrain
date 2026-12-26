// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/mod/config_overlay.hpp>

#include <refrain/data/checksum.hpp>
#include <refrain/metadata.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace refrain::mod {

auto to_string(config_layer_kind kind) noexcept -> std::string_view {
    switch (kind) {
    case config_layer_kind::distribution:
        return "distribution";
    case config_layer_kind::server:
        return "server";
    case config_layer_kind::world:
        return "world";
    case config_layer_kind::user:
        return "user";
    }
    return "unknown";
}

auto parse_config_layer_kind(std::string_view text)
    -> result<config_layer_kind> {
    if (text == "distribution" || text == "base") {
        return config_layer_kind::distribution;
    }
    if (text == "server") {
        return config_layer_kind::server;
    }
    if (text == "world") {
        return config_layer_kind::world;
    }
    if (text == "user") {
        return config_layer_kind::user;
    }
    return std::unexpected{
        make_error(error_code::invalid_argument,
                   fmt::format("config layer: unknown layer kind '{}'", text))};
}

auto parse_config_layer(config_layer_kind kind, std::string_view text,
                        std::string_view origin) -> result<config_layer> {
    auto document{core::config::document::parse_text(text, origin)};
    if (!document) {
        return std::unexpected{std::move(document.error())};
    }
    return config_layer{.kind = kind, .document = std::move(*document)};
}

auto load_config_layer_file(config_layer_kind kind, std::string_view path)
    -> result<config_layer> {
    auto document{core::config::document::parse_file(path)};
    if (!document) {
        return std::unexpected{std::move(document.error())};
    }
    return config_layer{.kind = kind, .document = std::move(*document)};
}

namespace {

[[nodiscard]] auto integer_range(std::string_view type)
    -> std::optional<std::pair<std::int64_t, std::int64_t>> {
    using limits = std::pair<std::int64_t, std::int64_t>;
    if (type == "u8") {
        return limits{0, 255};
    }
    if (type == "u16") {
        return limits{0, 65535};
    }
    if (type == "u32") {
        return limits{0, 4294967295LL};
    }
    if (type == "u64") {
        return limits{0, std::numeric_limits<std::int64_t>::max()};
    }
    if (type == "i8") {
        return limits{-128, 127};
    }
    if (type == "i16") {
        return limits{-32768, 32767};
    }
    if (type == "i32") {
        return limits{-2147483648LL, 2147483647LL};
    }
    if (type == "i64") {
        return limits{std::numeric_limits<std::int64_t>::min(),
                      std::numeric_limits<std::int64_t>::max()};
    }
    return std::nullopt;
}

[[nodiscard]] auto find_type(std::string_view id)
    -> const metadata::type_entry * {
    for (const auto &type : metadata::types) {
        if (type.id == id) {
            return &type;
        }
    }
    return nullptr;
}

/// Resolve a configuration schema reference. A generated C++ type id is used
/// directly; otherwise the reference is a schema resource path such as
/// `schema/storage/chunk.rsc` and must name exactly one generated type.
[[nodiscard]] auto find_schema_type(std::string_view reference)
    -> const metadata::type_entry * {
    if (const auto *type{find_type(reference)}; type != nullptr) {
        return type;
    }
#if defined(REFRAIN_METADATA_HAS_SCHEMA_SOURCES)
    const auto selector{reference.find('#')};
    if (selector != std::string_view::npos) {
        const auto path{reference.substr(0, selector)};
        const auto type_id{reference.substr(selector + 1)};
        if (path.empty() || type_id.empty()) {
            return nullptr;
        }
        for (const auto &source : metadata::schema_sources) {
            if (source.path == path && source.type_id == type_id) {
                return find_type(type_id);
            }
        }
        return nullptr;
    }
    const metadata::type_entry *match{nullptr};
    for (const auto &source : metadata::schema_sources) {
        if (source.path != reference) {
            continue;
        }
        if (match != nullptr) {
            return nullptr;
        }
        match = find_type(source.type_id);
    }
    return match;
#else
    return nullptr;
#endif
}

[[nodiscard]] auto is_wrapped_type(std::string_view type,
                                   std::string_view wrapper,
                                   std::string_view &inner) -> bool {
    if (!type.starts_with(wrapper) || !type.ends_with('>')) {
        return false;
    }
    inner = type.substr(wrapper.size(), type.size() - wrapper.size() - 1);
    return !inner.empty();
}

/// Translate a generated metadata type id into a configuration schema node.
/// Unsupported field types become `unsupported` nodes so leaving the field
/// out stays valid while supplying it reports the full field path.
[[nodiscard]] auto schema_for_type(std::string_view id, std::size_t depth)
    -> core::config::schema_ptr {
    using namespace core::config;
    if (depth > 16) {
        return make_unsupported_schema(std::string{id} + " (nesting limit)");
    }
    if (id == "bool") {
        return make_boolean_schema();
    }
    if (id == "f32" || id == "f64") {
        return make_floating_schema();
    }
    if (id == "string") {
        return make_string_schema();
    }
    if (id == "identifier") {
        return make_string_schema(string_format::identifier);
    }
    if (id == "uuid") {
        return make_string_schema(string_format::uuid);
    }
    if (const auto range{integer_range(id)}; range.has_value()) {
        return make_integer_schema(range->first, range->second);
    }
    std::string_view inner{};
    if (is_wrapped_type(id, "array<", inner) ||
        is_wrapped_type(id, "slice<", inner) ||
        is_wrapped_type(id, "repeated<", inner)) {
        return make_array_schema(schema_for_type(inner, depth + 1));
    }
    if (is_wrapped_type(id, "optional<", inner)) {
        return schema_for_type(inner, depth + 1);
    }
    if (id.starts_with("map<") || id.starts_with("either<") ||
        id.starts_with("holder<") || id.starts_with("result<") ||
        id.starts_with("handle:") || id == "bytes" || id == "opaque_ptr" ||
        id == "mut_bytes") {
        return make_unsupported_schema(std::string{id});
    }
    const auto *type{find_schema_type(id)};
    if (type == nullptr) {
        return make_unsupported_schema(std::string{id});
    }
    if (type->kind == 1 || type->kind == 2) {
        // An enumeration accepts exactly its declared values; flags are a
        // non-negative bitmask bounded by the declared underlying width.
        if (type->kind == 1 && !type->values.empty()) {
            std::vector<std::int64_t> allowed{};
            allowed.reserve(type->values.size());
            for (const auto &value : type->values) {
                allowed.push_back(value.value);
            }
            return make_enum_schema(std::move(allowed));
        }
        if (type->kind == 2) {
            switch (type->size) {
            case 1:
                return make_integer_schema(0, 255);
            case 2:
                return make_integer_schema(0, 65535);
            case 4:
                return make_integer_schema(0, 4294967295LL);
            case 8:
                return make_integer_schema(
                    0, std::numeric_limits<std::int64_t>::max());
            default:
                return make_integer_schema(
                    0, std::numeric_limits<std::int64_t>::max());
            }
        }
        return make_integer_schema();
    }
    std::vector<schema_field> fields{};
    fields.reserve(type->fields.size());
    for (const auto &field : type->fields) {
        auto field_schema{schema_for_type(field.type_id, depth + 1)};
        const bool optional{
            std::string_view{field.type_id}.starts_with("optional<")};
        const bool required{!optional &&
                            field_schema->kind !=
                                core::config::schema_kind::unsupported};
        fields.push_back(schema_field{
            .name = std::string{field.name},
            .type = std::move(field_schema),
            .required = required,
        });
    }
    return make_table_schema(std::move(fields));
}

[[nodiscard]] auto layer_failure(config_layer_kind kind,
                                 const core::config::document &document,
                                 std::string message) -> error {
    return make_error(error_code::invalid_argument,
                      fmt::format("config layer '{}' ('{}'): {}",
                                  to_string(kind), document.origin(),
                                  std::move(message)));
}

[[nodiscard]] auto value_kind_label(core::config::value_kind kind)
    -> std::string_view {
    switch (kind) {
    case core::config::value_kind::missing:
        return "missing";
    case core::config::value_kind::boolean:
        return "boolean";
    case core::config::value_kind::integer:
        return "integer";
    case core::config::value_kind::floating:
        return "floating-point number";
    case core::config::value_kind::string:
        return "string";
    case core::config::value_kind::array:
        return "array";
    case core::config::value_kind::table:
        return "table";
    case core::config::value_kind::other:
        return "other";
    }
    return "value";
}

struct layer_entry {
    std::string id{};
    std::optional<bool> enabled{};
    std::optional<std::string> config{};
};

/// Validate one layer document as a whole and return its entries in submod
/// id order. No effective state is mutated until this succeeds.
[[nodiscard]] auto validate_layer(
    const config_layer &layer,
    const std::map<std::string, const montage::submod_descriptor *> &submods)
    -> result<std::vector<layer_entry>> {
    const auto &document{layer.document};
    const auto kind{layer.kind};
    for (const auto &key : document.keys("")) {
        if (key != "submods") {
            return std::unexpected{layer_failure(
                kind, document, fmt::format("{}: unknown top-level key", key))};
        }
    }
    constexpr std::array<std::string_view, 1> submods_path{"submods"};
    const auto submods_kind{document.kind_at(submods_path)};
    if (submods_kind == core::config::value_kind::missing) {
        return std::vector<layer_entry>{};
    }
    if (submods_kind != core::config::value_kind::table) {
        return std::unexpected{
            layer_failure(kind, document,
                          "submods: expected table, found " +
                              std::string{value_kind_label(submods_kind)})};
    }
    auto names{document.keys_at(submods_path)};
    if (!names) {
        return std::unexpected{std::move(names.error())};
    }
    std::vector<layer_entry> entries{};
    entries.reserve(names->size());
    for (const auto &id : *names) {
        const auto found{submods.find(id)};
        if (found == submods.end()) {
            return std::unexpected{layer_failure(
                kind, document, fmt::format("submods.{}: unknown submod", id))};
        }
        const std::array<std::string_view, 2> entry_path{"submods", id};
        if (document.kind_at(entry_path) != core::config::value_kind::table) {
            return std::unexpected{layer_failure(
                kind, document, fmt::format("submods.{}: expected table", id))};
        }
        layer_entry entry{.id = id};
        auto entry_keys{document.keys_at(entry_path)};
        if (!entry_keys) {
            return std::unexpected{std::move(entry_keys.error())};
        }
        for (const auto &key : *entry_keys) {
            if (key != "enabled" && key != "config") {
                return std::unexpected{layer_failure(
                    kind, document,
                    fmt::format("submods.{}.{}: unknown field", id, key))};
            }
        }
        const std::array<std::string_view, 3> enabled_path{"submods", id,
                                                           "enabled"};
        if (document.contains_at(enabled_path)) {
            auto enabled{document.get_bool_at(enabled_path)};
            if (!enabled) {
                return std::unexpected{layer_failure(
                    kind, document,
                    fmt::format("submods.{}.enabled: expected boolean", id))};
            }
            entry.enabled = *enabled;
        }
        const std::array<std::string_view, 3> config_path{"submods", id,
                                                          "config"};
        if (document.contains_at(config_path)) {
            if (document.kind_at(config_path) !=
                core::config::value_kind::table) {
                return std::unexpected{layer_failure(
                    kind, document,
                    fmt::format("submods.{}.config: expected table", id))};
            }
            const auto &descriptor{*found->second};
            if (descriptor.config_schema.empty()) {
                return std::unexpected{layer_failure(
                    kind, document,
                    fmt::format(
                        "submods.{}.config: submod has no configuration "
                        "schema",
                        id))};
            }
            const auto expected{schema_for_type(descriptor.config_schema, 0)};
            if (expected->kind == core::config::schema_kind::unsupported) {
                return std::unexpected{layer_failure(
                    kind, document,
                    fmt::format("submods.{}.config: configuration schema '{}' "
                                "is not a generated type or a schema path "
                                "naming one type (use 'path#<type-id>' for a "
                                "multi-type schema file)",
                                id, descriptor.config_schema))};
            }
            if (expected->kind != core::config::schema_kind::table) {
                return std::unexpected{layer_failure(
                    kind, document,
                    fmt::format("submods.{}.config: configuration schema '{}' "
                                "is not a table",
                                id, descriptor.config_schema))};
            }
            if (auto validated{document.validate_at(config_path, *expected)};
                !validated) {
                return std::unexpected{
                    layer_failure(kind, document, validated.error().message)};
            }
            entry.config = document.dump_table_at(config_path);
        }
        entries.push_back(std::move(entry));
    }
    return entries;
}

[[nodiscard]] auto find_state(std::span<submod_config_state> states,
                              std::string_view id) -> submod_config_state * {
    const auto found{std::lower_bound(
        states.begin(), states.end(), id,
        [](const submod_config_state &state, std::string_view wanted) {
            return state.id < wanted;
        })};
    if (found == states.end() || found->id != id) {
        return nullptr;
    }
    return &*found;
}

} // namespace

auto validate_config_schema_reference(std::string_view reference) -> status {
    if (reference.empty()) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "configuration schema reference is empty")};
    }
    if (find_schema_type(reference) == nullptr) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("configuration schema '{}' is not a generated type id "
                        "or a schema path naming one type (use "
                        "'path#<type-id>' for a multi-type schema file)",
                        reference))};
    }
    return status_ok();
}

auto config_overlay::build(std::span<const config_layer> layers,
                           std::span<const montage::submod_descriptor> submods)
    -> result<config_overlay> {
    std::map<std::string, const montage::submod_descriptor *> by_id{};
    for (const auto &descriptor : submods) {
        if (descriptor.id.empty()) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "config overlay: submod descriptor has an empty id")};
        }
        if (!by_id.emplace(descriptor.id, &descriptor).second) {
            return std::unexpected{make_error(
                error_code::already_exists,
                fmt::format("config overlay: submod '{}' declared twice",
                            descriptor.id))};
        }
    }
    std::vector<const config_layer *> ordered{};
    ordered.reserve(layers.size());
    for (const auto &layer : layers) {
        ordered.push_back(&layer);
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const config_layer *lhs, const config_layer *rhs) {
                  return static_cast<std::uint8_t>(lhs->kind) <
                         static_cast<std::uint8_t>(rhs->kind);
              });
    for (std::size_t index{1}; index < ordered.size(); ++index) {
        if (ordered[index - 1]->kind == ordered[index]->kind) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           fmt::format("config overlay: duplicate layer '{}'",
                                       to_string(ordered[index]->kind)))};
        }
    }

    config_overlay result{};
    result.states_.reserve(by_id.size());
    for (const auto &[id, descriptor] : by_id) {
        static_cast<void>(descriptor);
        result.states_.push_back(submod_config_state{.id = id});
    }

    for (const auto *layer : ordered) {
        auto validated{validate_layer(*layer, by_id)};
        if (!validated) {
            return std::unexpected{std::move(validated.error())};
        }
        // The whole layer validated; apply each entry by replacement.
        for (auto &entry : *validated) {
            auto *state{find_state(result.states_, entry.id)};
            if (state == nullptr) {
                continue;
            }
            if (entry.enabled.has_value()) {
                state->enabled = *entry.enabled;
            }
            if (entry.config.has_value()) {
                state->has_config = true;
                state->config_text = std::move(*entry.config);
            }
        }
    }
    return result;
}

auto config_overlay::enabled(std::string_view submod_id,
                             bool fallback) const noexcept -> bool {
    for (const auto &state : states_) {
        if (state.id == submod_id) {
            return state.enabled;
        }
    }
    return fallback;
}

auto config_overlay::config(std::string_view submod_id) const noexcept
    -> std::optional<std::string_view> {
    for (const auto &state : states_) {
        if (state.id == submod_id) {
            if (state.has_config) {
                return std::string_view{state.config_text};
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

auto config_overlay::layer_order_text() const -> std::string {
    return "distribution,server,world,user";
}

auto config_overlay::canonical_text() const -> std::string {
    auto text{std::string{}};
    for (const auto &state : states_) {
        if (state.enabled && state.config_text.empty()) {
            continue;
        }
        if (text.empty()) {
            text = fmt::format("refrain-config-overlay/1\nlayer-order {}\n",
                               layer_order_text());
        }
        if (!state.enabled) {
            // A disabled submod is skipped at mount, so its configuration is
            // not part of the effective composition.
            text +=
                fmt::format("submod {} enabled 0 config-bytes 0\n", state.id);
            continue;
        }
        text += fmt::format("submod {} enabled 1 config-bytes {}\n", state.id,
                            state.config_text.size());
        text += state.config_text;
        if (!state.config_text.empty() && state.config_text.back() != '\n') {
            text += '\n';
        }
    }
    return text;
}

auto config_overlay::digest() const -> std::string {
    const auto text{canonical_text()};
    if (text.empty()) {
        return {};
    }
    const auto hash{data::blake3(
        std::as_bytes(std::span<const char>{text.data(), text.size()}))};
    return data::to_hex(hash);
}

auto verify_composition_digest(std::string_view expected,
                               std::string_view actual) -> status {
    if (expected == actual) {
        return status_ok();
    }
    return std::unexpected{make_error(
        error_code::version_mismatch,
        fmt::format("composition digest mismatch: expected '{}', got '{}'",
                    expected, actual))};
}

auto external_submod_config_namespace(std::string_view mod_id,
                                      std::string_view submod_id)
    -> result<std::string> {
    std::string local{};
    if (submod_id.starts_with(mod_id) && submod_id.size() > mod_id.size() &&
        submod_id[mod_id.size()] == ':') {
        local = std::string{submod_id.substr(mod_id.size() + 1U)};
    } else {
        local = std::string{submod_id};
    }
    if (local.empty()) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            fmt::format("submod '{}' has no local name for its config "
                        "namespace",
                        submod_id))};
    }
    return fmt::format("mod/{}/submod/{}", mod_id, local);
}

auto publish_external_submod_config(core::config::store *store,
                                    std::string_view mod_id,
                                    const montage::submod_descriptor &submod,
                                    const config_overlay &overlay)
    -> result<std::string> {
    if (!overlay.enabled(submod.id, true)) {
        return std::string{};
    }
    const auto config{overlay.config(submod.id)};
    if (!config.has_value() || config->empty()) {
        return std::string{};
    }
    if (store == nullptr) {
        return std::unexpected{make_error(
            error_code::unsupported,
            fmt::format("submod '{}': overlay configuration requires a "
                        "host config store",
                        submod.id))};
    }
    auto namespace_name{external_submod_config_namespace(mod_id, submod.id)};
    if (!namespace_name) {
        return std::unexpected{std::move(namespace_name.error())};
    }
    auto document{core::config::document::parse_text(*config, *namespace_name)};
    if (!document) {
        return std::unexpected{std::move(document.error())};
    }
    if (auto applied{store->apply_document(*namespace_name, *document)};
        !applied) {
        return std::unexpected{std::move(applied.error())};
    }
    return std::move(*namespace_name);
}

} // namespace refrain::mod
