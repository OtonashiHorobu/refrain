// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/config.hpp>

#include <refrain/core/io.hpp>
#include <refrain/metadata.hpp>

#include <glaze/glaze.hpp>
#include <glaze/toml.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::core::config {

namespace {

// glaze's TOML reader writes table headers into std::map-rooted documents;
// `glz::generic` itself only supports table headers in map form (glaze 8.4
// limitation). The i64 flavour keeps TOML integers exact (ids, ports, seeds)
// while still storing TOML floats as double.
using config_value = glz::generic_i64;
using config_object = config_value::object_t;
using config_array = config_value::array_t;
using config_table = std::map<std::string, config_value, std::less<>>;

[[nodiscard]] auto copy_fallback(std::span<const std::string_view> fallback)
    -> std::vector<std::string> {
    return fallback | std::ranges::to<std::vector<std::string>>();
}

[[nodiscard]] auto child_of(const config_value &value,
                            std::string_view key) noexcept
    -> const config_value * {
    const auto *object{std::get_if<config_object>(&value.data)};
    if (object == nullptr) {
        return nullptr;
    }
    const auto match{object->find(key)};
    return match == object->end() ? nullptr : &match->second;
}

/// Resolve literal key components: every component is one table key (dots are
/// not separators). Empty paths denote the document root.
[[nodiscard]] auto node_at(const config_table &root,
                           std::span<const std::string_view> path) noexcept
    -> const config_value * {
    if (path.empty()) {
        return nullptr;
    }
    const auto match{root.find(path.front())};
    if (match == root.end()) {
        return nullptr;
    }
    const config_value *current{&match->second};
    for (std::size_t index = 1; index < path.size(); ++index) {
        current = child_of(*current, path[index]);
        if (current == nullptr) {
            return nullptr;
        }
    }
    return current;
}

/// Resolve a dotted key path ("gamepack.id"). Splitting happens here, not in
/// the TOML library: quoted keys containing '.' stay addressable through the
/// literal `*_at()` API.
[[nodiscard]] auto node_for_dotted_key(const config_table &root,
                                       std::string_view key) noexcept
    -> const config_value * {
    if (key.empty()) {
        return nullptr;
    }
    std::size_t start{0};
    const config_value *current{nullptr};
    while (true) {
        const auto dot{key.find('.', start)};
        const auto component{key.substr(
            start, dot == std::string_view::npos ? dot : dot - start)};
        if (current == nullptr) {
            const auto match{root.find(component)};
            if (match == root.end()) {
                return nullptr;
            }
            current = &match->second;
        } else {
            current = child_of(*current, component);
            if (current == nullptr) {
                return nullptr;
            }
        }
        if (dot == std::string_view::npos) {
            break;
        }
        start = dot + 1;
    }
    return current;
}

[[nodiscard]] auto kind_of(const config_value *node) noexcept -> value_kind {
    if (node == nullptr) {
        return value_kind::missing;
    }
    if (std::holds_alternative<bool>(node->data)) {
        return value_kind::boolean;
    }
    if (std::holds_alternative<std::int64_t>(node->data)) {
        return value_kind::integer;
    }
    if (std::holds_alternative<double>(node->data)) {
        return value_kind::floating;
    }
    if (std::holds_alternative<std::string>(node->data)) {
        return value_kind::string;
    }
    if (std::holds_alternative<config_array>(node->data)) {
        return value_kind::array;
    }
    if (std::holds_alternative<config_object>(node->data)) {
        return value_kind::table;
    }
    return value_kind::other;
}

[[nodiscard]] auto render_path(std::span<const std::string_view> path)
    -> std::string {
    auto rendered{std::string{}};
    for (const auto component : path) {
        if (!rendered.empty()) {
            rendered += '.';
        }
        rendered += component;
    }
    return rendered;
}

[[nodiscard]] auto missing_error(std::span<const std::string_view> path)
    -> error {
    return make_error(error_code::not_found,
                      "config: missing key '" + render_path(path) + "'");
}

[[nodiscard]] auto type_error(std::span<const std::string_view> path,
                              std::string_view expected) -> error {
    return make_error(error_code::parse_error,
                      "config: key '" + render_path(path) + "' is not " +
                          std::string{expected});
}

/// Byte offset -> 1-based line/column for diagnostics.
[[nodiscard]] auto line_column_of(std::string_view text,
                                  std::size_t offset) noexcept
    -> std::pair<std::size_t, std::size_t> {
    std::size_t line{1};
    std::size_t column{1};
    const auto limit{std::min(offset, text.size())};
    for (std::size_t index = 0; index < limit; ++index) {
        if (text[index] == '\n') {
            ++line;
            column = 1;
        } else {
            ++column;
        }
    }
    return {line, column};
}

[[nodiscard]] auto parse_error(const glz::error_ctx &context,
                               std::string_view origin, std::string_view text)
    -> error {
    auto formatted{glz::format_error(context, std::string{text})};
    // glaze reports offset-based errors as "index N: ..." when the offending
    // position has no trailing newline; rewrite that prefix to line:column so
    // diagnostics always carry source coordinates.
    constexpr std::string_view index_prefix{"index "};
    if (formatted.rfind(index_prefix, 0) == 0) {
        const auto colon{formatted.find(':')};
        if (colon != std::string::npos) {
            std::size_t offset{0};
            const auto digits{std::string_view{formatted}.substr(
                index_prefix.size(), colon - index_prefix.size())};
            const auto *begin{digits.data()};
            const auto *end{digits.data() + digits.size()};
            if (std::from_chars(begin, end, offset).ec == std::errc{}) {
                const auto [line, column]{line_column_of(text, offset)};
                formatted = std::to_string(line) + ":" +
                            std::to_string(column) + formatted.substr(colon);
            }
        }
    }
    return make_error(error_code::parse_error,
                      std::string{origin} + ":" + formatted);
}

/// Collect the direct child keys of a document table, sorted.
[[nodiscard]] auto sorted_keys_of(const config_value &value)
    -> std::vector<std::string> {
    const auto *object{std::get_if<config_object>(&value.data)};
    if (object == nullptr) {
        return {};
    }
    auto keys{*object | std::views::keys |
              std::ranges::to<std::vector<std::string>>()};
    std::ranges::sort(keys);
    return keys;
}

[[nodiscard]] auto parse_table_text(std::string_view text,
                                    std::string_view origin)
    -> result<config_table> {
    config_table table;
    const auto context{glz::read_toml(table, text)};
    if (context) {
        // TOML allows comments/whitespace-only files; glaze reports those as
        // "no input read", which is a valid empty document.
        if (context.ec == glz::error_code::no_read_input) {
            return table;
        }
        return std::unexpected{parse_error(context, origin, text)};
    }
    return table;
}

/// Flat dotted-key representation used by the host store. Nested TOML tables
/// are flattened to leaves so layering is a per-key overlay (a user file that
/// sets `[status] motd` keeps the defaults' other status keys).
using flat_table = std::map<std::string, config_value, std::less<>>;

[[nodiscard]] auto valid_key_path(std::string_view key) noexcept -> bool {
    if (key.empty()) {
        return false;
    }
    std::size_t start{0};
    while (true) {
        const auto dot{key.find('.', start)};
        const auto component{key.substr(
            start, dot == std::string_view::npos ? dot : dot - start)};
        if (component.empty()) {
            return false;
        }
        if (dot == std::string_view::npos) {
            return true;
        }
        start = dot + 1;
    }
}

[[nodiscard]] auto valid_namespace(std::string_view name) noexcept -> bool {
    if (name.empty() || name.front() == '/' || name.back() == '/') {
        return false;
    }
    if (name.find("..") != std::string_view::npos) {
        return false;
    }
    for (const char character : name) {
        const auto byte{static_cast<unsigned char>(character)};
        const auto okay{std::isalnum(byte) != 0 || character == '_' ||
                        character == '-' || character == '.' ||
                        character == '/'};
        if (!okay) {
            return false;
        }
    }
    return true;
}

void flatten_object(const config_object &object, std::string_view prefix,
                    flat_table &out) {
    for (const auto &[key, value] : object) {
        auto path{std::string{prefix}};
        if (!path.empty()) {
            path.push_back('.');
        }
        path += key;
        if (const auto *child{std::get_if<config_object>(&value.data)};
            child != nullptr) {
            flatten_object(*child, path, out);
        } else {
            out.insert_or_assign(std::move(path), value);
        }
    }
}

auto flatten_table(const config_table &table, flat_table &out) -> void {
    for (const auto &[key, value] : table) {
        if (const auto *child{std::get_if<config_object>(&value.data)};
            child != nullptr) {
            flatten_object(*child, key, out);
        } else {
            out.insert_or_assign(key, value);
        }
    }
}

[[nodiscard]] auto config_bool(bool value) -> config_value {
    config_value result{};
    result.data = value;
    return result;
}

[[nodiscard]] auto config_int64(std::int64_t value) -> config_value {
    config_value result{};
    result.data = value;
    return result;
}

[[nodiscard]] auto config_double(double value) -> config_value {
    config_value result{};
    result.data = value;
    return result;
}

[[nodiscard]] auto config_string(std::string_view value) -> config_value {
    config_value result{};
    result.data = std::string{value};
    return result;
}

[[nodiscard]] auto config_strings(std::span<const std::string_view> values)
    -> config_value {
    config_value result{};
    result.data = values | std::views::transform(config_string) |
                  std::ranges::to<config_array>();
    return result;
}

[[nodiscard]] auto flat_node(const flat_table &table, std::string_view key)
    -> const config_value * {
    const auto match{table.find(key)};
    return match == table.end() ? nullptr : &match->second;
}

[[nodiscard]] auto view_bool(const config_value *node, bool fallback) -> bool {
    if (node == nullptr) {
        return fallback;
    }
    const auto *value{std::get_if<bool>(&node->data)};
    return value != nullptr ? *value : fallback;
}

[[nodiscard]] auto view_int64(const config_value *node, std::int64_t fallback)
    -> std::int64_t {
    if (node == nullptr) {
        return fallback;
    }
    const auto *value{std::get_if<std::int64_t>(&node->data)};
    return value != nullptr ? *value : fallback;
}

[[nodiscard]] auto view_double(const config_value *node, double fallback)
    -> double {
    if (node == nullptr) {
        return fallback;
    }
    const auto *value{std::get_if<double>(&node->data)};
    return value != nullptr ? *value : fallback;
}

[[nodiscard]] auto view_string(const config_value *node,
                               std::string_view fallback) -> std::string {
    if (node == nullptr) {
        return std::string{fallback};
    }
    const auto *value{std::get_if<std::string>(&node->data)};
    return value != nullptr ? *value : std::string{fallback};
}

[[nodiscard]] auto view_strings(const config_value *node,
                                std::span<const std::string_view> fallback)
    -> std::vector<std::string> {
    const auto *array{node != nullptr ? std::get_if<config_array>(&node->data)
                                      : nullptr};
    if (array == nullptr) {
        return copy_fallback(fallback);
    }
    auto values{std::vector<std::string>{}};
    values.reserve(array->size());
    for (const auto &element : *array) {
        const auto *text{std::get_if<std::string>(&element.data)};
        if (text == nullptr) {
            return copy_fallback(fallback);
        }
        values.push_back(*text);
    }
    return values;
}

/// Overlay `source` on top of `destination`; leaf keys are replaced.
void merge_flat(flat_table &destination, const flat_table &source) {
    for (const auto &[key, value] : source) {
        destination.insert_or_assign(key, value);
    }
}

[[nodiscard]] auto set_flat(flat_table &table, std::string_view key,
                            config_value value) -> status {
    if (!valid_key_path(key)) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "config: invalid key '" + std::string{key} + "'")};
    }
    // A leaf and its descendants cannot coexist in one flat namespace.
    std::size_t start{0};
    while (true) {
        const auto dot{key.find('.', start)};
        if (dot == std::string_view::npos) {
            break;
        }
        const auto parent{key.substr(0, dot)};
        if (table.contains(parent)) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "config: key '" + std::string{key} + "' conflicts with '" +
                    std::string{parent} + "'")};
        }
        start = dot + 1;
    }
    // Setting a parent removes descendants ("status" clears "status.motd").
    const auto prefix{std::string{key} + "."};
    for (auto iterator = table.lower_bound(prefix);
         iterator != table.end() && iterator->first.starts_with(prefix);) {
        iterator = table.erase(iterator);
    }
    table.insert_or_assign(std::string{key}, std::move(value));
    return status_ok();
}

[[nodiscard]] auto erase_flat(flat_table &table, std::string_view key)
    -> status {
    if (!valid_key_path(key)) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "config: invalid key '" + std::string{key} + "'")};
    }
    const auto match{table.find(key)};
    if (match == table.end()) {
        return std::unexpected{
            make_error(error_code::not_found,
                       "config: key '" + std::string{key} + "' is not set")};
    }
    table.erase(match);
    return status_ok();
}

/// Rebuild a nested TOML table from flat keys for serialization.
void insert_object(config_object &object, std::string_view path,
                   const config_value &value) {
    const auto dot{path.find('.')};
    if (dot == std::string_view::npos) {
        object[std::string{path}] = value;
        return;
    }
    auto &child{object[std::string{path.substr(0, dot)}]};
    auto *nested{std::get_if<config_object>(&child.data)};
    if (nested == nullptr) {
        child.data = config_object{};
        nested = std::get_if<config_object>(&child.data);
    }
    insert_object(*nested, path.substr(dot + 1), value);
}

[[nodiscard]] auto unflatten(const flat_table &table) -> config_table {
    config_table root;
    for (const auto &[key, value] : table) {
        const auto dot{key.find('.')};
        if (dot == std::string::npos) {
            root.insert_or_assign(key, value);
            continue;
        }
        const auto first{key.substr(0, dot)};
        auto match{root.find(first)};
        if (match == root.end()) {
            match = root.emplace(std::string{first}, config_value{}).first;
            match->second.data = config_object{};
        }
        auto *nested{std::get_if<config_object>(&match->second.data)};
        if (nested == nullptr) {
            match->second.data = config_object{};
            nested = std::get_if<config_object>(&match->second.data);
        }
        insert_object(*nested, key.substr(dot + 1), value);
    }
    return root;
}

} // namespace

struct document::impl {
    config_table table;
    std::string origin;
};

document::document(document &&other) noexcept = default;

auto document::operator=(document &&other) noexcept -> document & = default;

document::document(const document &other) noexcept = default;

auto document::operator=(const document &other) noexcept
    -> document & = default;

document::~document() = default;

document::document(std::shared_ptr<const impl> parsed) noexcept
    : impl_{std::move(parsed)} {}

auto document::parse_file(std::string_view path,
                          const io::read_options &options) -> result<document> {
    auto text{io::read_text(path, options)};
    if (!text) {
        return std::unexpected{std::move(text.error())};
    }
    return parse_text(*text, path);
}

auto document::parse_text(std::string_view text, std::string_view origin)
    -> result<document> {
    auto table{parse_table_text(text, origin)};
    if (!table) {
        return std::unexpected{std::move(table.error())};
    }
    auto parsed{std::make_shared<impl>()};
    parsed->origin = std::string{origin};
    parsed->table = std::move(*table);
    return document{std::move(parsed)};
}

auto document::origin() const noexcept -> std::string_view {
    if (impl_ == nullptr) {
        return {};
    }
    return impl_->origin;
}

auto document::contains(std::string_view key) const noexcept -> bool {
    if (impl_ == nullptr) {
        return false;
    }
    if (key.empty()) {
        // The dotted-key API has no empty key; every get_*() treats "" as
        // missing, so contains("") must not claim a (nonexistent) key exists.
        // The document root is queried through contains_at({}) / keys("").
        return false;
    }
    return node_for_dotted_key(impl_->table, key) != nullptr;
}

auto document::get_bool(std::string_view key, bool fallback) const -> bool {
    if (impl_ == nullptr) {
        return fallback;
    }
    const auto *node{node_for_dotted_key(impl_->table, key)};
    if (node == nullptr) {
        return fallback;
    }
    const auto *value{std::get_if<bool>(&node->data)};
    return value != nullptr ? *value : fallback;
}

auto document::get_int64(std::string_view key, std::int64_t fallback) const
    -> std::int64_t {
    if (impl_ == nullptr) {
        return fallback;
    }
    const auto *node{node_for_dotted_key(impl_->table, key)};
    if (node == nullptr) {
        return fallback;
    }
    const auto *value{std::get_if<std::int64_t>(&node->data)};
    return value != nullptr ? *value : fallback;
}

auto document::get_double(std::string_view key, double fallback) const
    -> double {
    if (impl_ == nullptr) {
        return fallback;
    }
    const auto *node{node_for_dotted_key(impl_->table, key)};
    if (node == nullptr) {
        return fallback;
    }
    const auto *value{std::get_if<double>(&node->data)};
    return value != nullptr ? *value : fallback;
}

auto document::get_string(std::string_view key, std::string_view fallback) const
    -> std::string {
    if (impl_ == nullptr) {
        return std::string{fallback};
    }
    const auto *node{node_for_dotted_key(impl_->table, key)};
    if (node == nullptr) {
        return std::string{fallback};
    }
    auto *value{std::get_if<std::string>(&node->data)};
    return value != nullptr ? *value : std::string{fallback};
}

auto document::get_strings(std::string_view key,
                           std::span<const std::string_view> fallback) const
    -> std::vector<std::string> {
    if (impl_ == nullptr) {
        return copy_fallback(fallback);
    }
    const auto *node{node_for_dotted_key(impl_->table, key)};
    const auto *array{node != nullptr ? std::get_if<config_array>(&node->data)
                                      : nullptr};
    if (array == nullptr) {
        return copy_fallback(fallback);
    }
    auto strings{std::vector<std::string>{}};
    strings.reserve(array->size());
    for (const auto &element : *array) {
        const auto *value{std::get_if<std::string>(&element.data)};
        if (value == nullptr) {
            // Mixed arrays are not string arrays: fall back wholesale.
            return copy_fallback(fallback);
        }
        strings.push_back(*value);
    }
    return strings;
}

auto document::get_strings_at(std::span<const std::string_view> path) const
    -> result<std::vector<std::string>> {
    if (impl_ == nullptr) {
        return std::unexpected{missing_error(path)};
    }
    const auto *node{node_at(impl_->table, path)};
    if (node == nullptr) {
        return std::unexpected{missing_error(path)};
    }
    const auto *array{std::get_if<config_array>(&node->data)};
    if (array == nullptr) {
        return std::unexpected{type_error(path, "an array of strings")};
    }
    auto strings{std::vector<std::string>{}};
    strings.reserve(array->size());
    for (const auto &element : *array) {
        const auto *value{std::get_if<std::string>(&element.data)};
        if (value == nullptr) {
            return std::unexpected{type_error(path, "an array of strings")};
        }
        strings.push_back(*value);
    }
    return strings;
}

auto document::get_string_at(std::span<const std::string_view> path) const
    -> result<std::string> {
    if (impl_ == nullptr) {
        return std::unexpected{missing_error(path)};
    }
    const auto *node{node_at(impl_->table, path)};
    if (node == nullptr) {
        return std::unexpected{missing_error(path)};
    }
    const auto *value{std::get_if<std::string>(&node->data)};
    if (value == nullptr) {
        return std::unexpected{type_error(path, "a string")};
    }
    return *value;
}

auto document::get_int64_at(std::span<const std::string_view> path) const
    -> result<std::int64_t> {
    if (impl_ == nullptr) {
        return std::unexpected{missing_error(path)};
    }
    const auto *node{node_at(impl_->table, path)};
    if (node == nullptr) {
        return std::unexpected{missing_error(path)};
    }
    const auto *value{std::get_if<std::int64_t>(&node->data)};
    if (value == nullptr) {
        return std::unexpected{type_error(path, "an integer")};
    }
    return *value;
}

auto document::get_bool_at(std::span<const std::string_view> path) const
    -> result<bool> {
    if (impl_ == nullptr) {
        return std::unexpected{missing_error(path)};
    }
    const auto *node{node_at(impl_->table, path)};
    if (node == nullptr) {
        return std::unexpected{missing_error(path)};
    }
    const auto *value{std::get_if<bool>(&node->data)};
    if (value == nullptr) {
        return std::unexpected{type_error(path, "a boolean")};
    }
    return *value;
}

auto document::keys_at(std::span<const std::string_view> path) const
    -> result<std::vector<std::string>> {
    if (impl_ == nullptr) {
        return std::unexpected{missing_error(path)};
    }
    if (path.empty()) {
        return keys("");
    }
    const auto *node{node_at(impl_->table, path)};
    if (node == nullptr) {
        return std::unexpected{missing_error(path)};
    }
    if (std::get_if<config_object>(&node->data) == nullptr) {
        return std::unexpected{type_error(path, "a table")};
    }
    return sorted_keys_of(*node);
}

auto document::kind_at(std::span<const std::string_view> path) const noexcept
    -> value_kind {
    if (impl_ == nullptr) {
        return value_kind::missing;
    }
    if (path.empty()) {
        return value_kind::table;
    }
    return kind_of(node_at(impl_->table, path));
}

auto document::contains_at(
    std::span<const std::string_view> path) const noexcept -> bool {
    if (impl_ == nullptr) {
        return false;
    }
    return path.empty() || node_at(impl_->table, path) != nullptr;
}

auto document::dump_table_at(
    std::span<const std::string_view> path,
    std::span<const std::string_view> excluded_keys) const -> std::string {
    if (impl_ == nullptr) {
        return {};
    }

    auto out{std::string{}};
    if (path.empty()) {
        // Root dump without exclusions: write the table directly instead of
        // deep-copying every nested object/array.
        if (excluded_keys.empty()) {
            if (glz::write_toml(impl_->table, out)) {
                return {};
            }
            return out;
        }
        auto filtered{impl_->table};
        for (const auto key : excluded_keys) {
            filtered.erase(key);
        }
        if (glz::write_toml(filtered, out)) {
            return {};
        }
        return out;
    }

    const auto *node{node_at(impl_->table, path)};
    const auto *object{node != nullptr ? std::get_if<config_object>(&node->data)
                                       : nullptr};
    if (object == nullptr) {
        return {};
    }
    if (excluded_keys.empty()) {
        if (glz::write_toml(*node, out)) {
            return {};
        }
        return out;
    }
    auto filtered{*object};
    for (const auto key : excluded_keys) {
        filtered.erase(key);
    }
    config_value fragment{};
    fragment.data = std::move(filtered);
    if (glz::write_toml(fragment, out)) {
        return {};
    }
    return out;
}

auto document::keys(std::string_view table_key) const
    -> std::vector<std::string> {
    if (impl_ == nullptr) {
        return {};
    }
    if (table_key.empty()) {
        auto keys{std::views::keys(impl_->table) |
                  std::ranges::to<std::vector<std::string>>()};
        std::ranges::sort(keys);
        return keys;
    }
    const auto *node{node_for_dotted_key(impl_->table, table_key)};
    if (node == nullptr) {
        return {};
    }
    return sorted_keys_of(*node);
}

auto document::dump() const -> std::string {
    if (impl_ == nullptr) {
        return {};
    }
    auto out{std::string{}};
    if (glz::write_toml(impl_->table, out)) {
        return {};
    }
    return out;
}

auto make_boolean_schema() -> schema_ptr {
    auto node{std::make_shared<schema>()};
    node->kind = schema_kind::boolean;
    return node;
}

auto make_integer_schema(std::int64_t minimum, std::int64_t maximum)
    -> schema_ptr {
    auto node{std::make_shared<schema>()};
    node->kind = schema_kind::integer;
    node->integer_min = minimum;
    node->integer_max = maximum;
    return node;
}

auto make_enum_schema(std::vector<std::int64_t> allowed_values) -> schema_ptr {
    auto node{std::make_shared<schema>()};
    node->kind = schema_kind::integer;
    node->integer_allowed = std::move(allowed_values);
    return node;
}

auto make_floating_schema() -> schema_ptr {
    auto node{std::make_shared<schema>()};
    node->kind = schema_kind::floating;
    return node;
}

auto make_string_schema(string_format format) -> schema_ptr {
    auto node{std::make_shared<schema>()};
    node->kind = schema_kind::string;
    node->format = format;
    return node;
}

auto make_any_schema() -> schema_ptr {
    auto node{std::make_shared<schema>()};
    node->kind = schema_kind::any;
    return node;
}

auto make_array_schema(schema_ptr element) -> schema_ptr {
    auto node{std::make_shared<schema>()};
    node->kind = schema_kind::array;
    node->element = std::move(element);
    return node;
}

auto make_table_schema(std::vector<schema_field> fields) -> schema_ptr {
    std::sort(fields.begin(), fields.end(),
              [](const schema_field &lhs, const schema_field &rhs) {
                  return lhs.name < rhs.name;
              });
    auto node{std::make_shared<schema>()};
    node->kind = schema_kind::table;
    node->fields = std::move(fields);
    return node;
}

auto make_map_schema(schema_ptr value) -> schema_ptr {
    auto node{std::make_shared<schema>()};
    node->kind = schema_kind::map;
    node->element = std::move(value);
    return node;
}

auto make_unsupported_schema(std::string type) -> schema_ptr {
    auto node{std::make_shared<schema>()};
    node->kind = schema_kind::unsupported;
    node->unsupported_type = std::move(type);
    return node;
}

namespace {

[[nodiscard]] auto integer_type_range(std::string_view type)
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

[[nodiscard]] auto find_metadata_type(std::string_view id)
    -> const metadata::type_entry * {
    for (const auto &type : metadata::types) {
        if (type.id == id) {
            return &type;
        }
    }
    return nullptr;
}

[[nodiscard]] auto find_schema_type(std::string_view reference)
    -> const metadata::type_entry * {
    if (const auto *type{find_metadata_type(reference)}; type != nullptr) {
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
                return find_metadata_type(type_id);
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
        match = find_metadata_type(source.type_id);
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

[[nodiscard]] auto schema_for_metadata_type(std::string_view id,
                                            std::size_t depth) -> schema_ptr {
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
    if (const auto range{integer_type_range(id)}; range.has_value()) {
        return make_integer_schema(range->first, range->second);
    }
    std::string_view inner{};
    if (is_wrapped_type(id, "array<", inner) ||
        is_wrapped_type(id, "slice<", inner) ||
        is_wrapped_type(id, "repeated<", inner)) {
        return make_array_schema(schema_for_metadata_type(inner, depth + 1));
    }
    if (is_wrapped_type(id, "optional<", inner)) {
        return schema_for_metadata_type(inner, depth + 1);
    }
    if (is_wrapped_type(id, "map<", inner)) {
        const auto comma{inner.find(',')};
        if (comma == std::string_view::npos) {
            return make_unsupported_schema(std::string{id});
        }
        const auto key_type{inner.substr(0, comma)};
        auto value_type{inner.substr(comma + 1)};
        while (!value_type.empty() && value_type.front() == ' ') {
            value_type.remove_prefix(1);
        }
        if (key_type != "string" || value_type.empty()) {
            return make_unsupported_schema(std::string{id});
        }
        return make_map_schema(schema_for_metadata_type(value_type, depth + 1));
    }
    if (id.starts_with("either<") || id.starts_with("holder<") ||
        id.starts_with("result<") || id.starts_with("handle:") ||
        id == "bytes" || id == "opaque_ptr" || id == "mut_bytes") {
        return make_unsupported_schema(std::string{id});
    }
    const auto *type{find_schema_type(id)};
    if (type == nullptr) {
        return make_unsupported_schema(std::string{id});
    }
    if (type->kind == 1 || type->kind == 2) {
        if (type->kind == 1 && !type->values.empty()) {
            std::vector<std::int64_t> allowed{};
            allowed.reserve(type->values.size());
            for (const auto &value : type->values) {
                allowed.push_back(value.value);
            }
            return make_enum_schema(std::move(allowed));
        }
        if (type->kind == 2 && type->size == 1) {
            return make_integer_schema(0, 255);
        }
        if (type->kind == 2 && type->size == 2) {
            return make_integer_schema(0, 65535);
        }
        if (type->kind == 2 && type->size == 4) {
            return make_integer_schema(0, 4294967295LL);
        }
        return make_integer_schema(0, std::numeric_limits<std::int64_t>::max());
    }
    std::vector<schema_field> fields{};
    fields.reserve(type->fields.size());
    for (const auto &field : type->fields) {
        auto field_schema{schema_for_metadata_type(field.type_id, depth + 1)};
        if (field.bounds.has_value() && field_schema != nullptr &&
            field_schema->kind == schema_kind::integer) {
            auto bounded{std::make_shared<schema>(*field_schema)};
            bounded->integer_min =
                std::max(bounded->integer_min, field.bounds->minimum);
            bounded->integer_max =
                std::min(bounded->integer_max, field.bounds->maximum);
            field_schema = std::move(bounded);
        }
        const bool optional{
            std::string_view{field.type_id}.starts_with("optional<")};
        const bool supported{field_schema != nullptr &&
                             field_schema->kind != schema_kind::unsupported};
        const bool required{!optional && !field.default_value.has_value() &&
                            supported};
        fields.push_back(schema_field{
            .name = std::string{field.name},
            .type = std::move(field_schema),
            .required = required,
            .default_value = field.default_value.has_value()
                                 ? std::optional<std::string>{std::string{
                                       *field.default_value}}
                                 : std::nullopt,
        });
    }
    return make_table_schema(std::move(fields));
}

} // namespace

auto generated_schema(std::string_view reference) -> schema_ptr {
    const auto *type{find_schema_type(reference)};
    if (type == nullptr) {
        return nullptr;
    }
    return schema_for_metadata_type(type->id, 0);
}

auto runtime_schema(std::string_view name) -> schema_ptr {
    static constexpr std::array<std::string_view, 8> names{
        "host",    "runtime",     "network", "world",
        "storage", "permissions", "mods",    "mods_admin"};
    if (std::find(names.begin(), names.end(), name) == names.end()) {
        return nullptr;
    }
    auto id{std::string{"refrain::server::config::"}};
    id += name;
    return generated_schema(id);
}

namespace {

[[nodiscard]] auto schema_kind_name(schema_kind kind) noexcept
    -> std::string_view {
    switch (kind) {
    case schema_kind::boolean:
        return "boolean";
    case schema_kind::integer:
        return "integer";
    case schema_kind::floating:
        return "floating-point number";
    case schema_kind::string:
        return "string";
    case schema_kind::array:
        return "array";
    case schema_kind::table:
        return "table";
    case schema_kind::map:
        return "table";
    case schema_kind::any:
        return "any value";
    case schema_kind::unsupported:
        return "unsupported";
    }
    return "value";
}

[[nodiscard]] auto is_valid_identifier_namespace(std::string_view text) noexcept
    -> bool {
    if (text.empty()) {
        return false;
    }
    for (const char character : text) {
        const bool valid = (character >= 'a' && character <= 'z') ||
                           (character >= '0' && character <= '9') ||
                           character == '_' || character == '-' ||
                           character == '.';
        if (!valid) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] auto is_valid_identifier_path(std::string_view text) noexcept
    -> bool {
    if (text.empty() || text.front() == '/' || text.back() == '/') {
        return false;
    }
    std::size_t start{0};
    while (start <= text.size()) {
        const auto end{text.find('/', start)};
        const auto segment{text.substr(start, end == std::string_view::npos
                                                  ? std::string_view::npos
                                                  : end - start)};
        if (segment.empty() || segment == "." || segment == "..") {
            return false;
        }
        for (const char character : segment) {
            const bool valid = (character >= 'a' && character <= 'z') ||
                               (character >= '0' && character <= '9') ||
                               character == '_' || character == '-' ||
                               character == '.';
            if (!valid) {
                return false;
            }
        }
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return true;
}

[[nodiscard]] auto is_valid_identifier(std::string_view text) noexcept -> bool {
    const auto colon{text.find(':')};
    if (colon == std::string_view::npos) {
        return is_valid_identifier_path(text);
    }
    if (text.find(':', colon + 1) != std::string_view::npos) {
        return false;
    }
    return is_valid_identifier_namespace(text.substr(0, colon)) &&
           is_valid_identifier_path(text.substr(colon + 1));
}

[[nodiscard]] auto is_valid_uuid(std::string_view text) noexcept -> bool {
    if (text.size() != 36) {
        return false;
    }
    for (std::size_t index{0}; index < text.size(); ++index) {
        if (index == 8 || index == 13 || index == 18 || index == 23) {
            if (text[index] != '-') {
                return false;
            }
            continue;
        }
        const char character{text[index]};
        const bool hex = (character >= '0' && character <= '9') ||
                         (character >= 'a' && character <= 'f') ||
                         (character >= 'A' && character <= 'F');
        if (!hex) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] auto value_kind_name(value_kind kind) noexcept
    -> std::string_view {
    switch (kind) {
    case value_kind::missing:
        return "missing";
    case value_kind::boolean:
        return "boolean";
    case value_kind::integer:
        return "integer";
    case value_kind::floating:
        return "floating-point number";
    case value_kind::string:
        return "string";
    case value_kind::array:
        return "array";
    case value_kind::table:
        return "table";
    case value_kind::other:
        return "other";
    }
    return "value";
}

[[nodiscard]] auto format_field_path(const std::vector<std::string> &components)
    -> std::string {
    if (components.empty()) {
        return "<root>";
    }
    auto text{std::string{}};
    for (const auto &component : components) {
        // Index components render as `name[0]`, table keys as `name.child`.
        if (!text.empty() && !component.starts_with('[')) {
            text += '.';
        }
        text += component;
    }
    return text;
}

[[nodiscard]] auto schema_failure(const std::string &origin,
                                  const std::vector<std::string> &path,
                                  std::string message) -> status {
    return std::unexpected{
        make_error(error_code::invalid_argument,
                   fmt::format("config '{}': {}: {}", origin,
                               format_field_path(path), message))};
}

[[nodiscard]] auto validate_node(const config_value &node,
                                 const schema &expected,
                                 const std::string &origin,
                                 std::vector<std::string> &path) -> status;

template <typename Table>
[[nodiscard]] auto validate_map(const Table &object, const schema &expected,
                                const std::string &origin,
                                std::vector<std::string> &path) -> status {
    if (expected.element == nullptr) {
        return status_ok();
    }
    for (const auto &[key, child] : object) {
        path.push_back(key);
        if (auto validated{
                validate_node(child, *expected.element, origin, path)};
            !validated) {
            return validated;
        }
        path.pop_back();
    }
    return status_ok();
}

template <typename Table>
[[nodiscard]] auto validate_table(const Table &object, const schema &expected,
                                  const std::string &origin,
                                  std::vector<std::string> &path) -> status {
    for (const auto &[key, child] : object) {
        path.push_back(key);
        const auto field{std::lower_bound(
            expected.fields.begin(), expected.fields.end(), key,
            [](const schema_field &candidate, const std::string &wanted) {
                return candidate.name < wanted;
            })};
        if (field == expected.fields.end() || field->name != key) {
            return schema_failure(origin, path, "unknown field");
        }
        if (field->type != nullptr) {
            if (auto validated{
                    validate_node(child, *field->type, origin, path)};
                !validated) {
                return validated;
            }
        }
        path.pop_back();
    }
    for (const auto &field : expected.fields) {
        if (!field.required || object.contains(field.name)) {
            continue;
        }
        path.push_back(field.name);
        return schema_failure(origin, path, "missing required field");
    }
    return status_ok();
}

[[nodiscard]] auto validate_node(const config_value &node,
                                 const schema &expected,
                                 const std::string &origin,
                                 std::vector<std::string> &path) -> status {
    const auto actual{kind_of(&node)};
    switch (expected.kind) {
    case schema_kind::any:
        return status_ok();
    case schema_kind::unsupported:
        return schema_failure(
            origin, path,
            fmt::format("field type '{}' cannot be configured",
                        expected.unsupported_type));
    case schema_kind::boolean:
        if (actual != value_kind::boolean) {
            return schema_failure(origin, path,
                                  fmt::format("expected {}, found {}",
                                              schema_kind_name(expected.kind),
                                              value_kind_name(actual)));
        }
        return status_ok();
    case schema_kind::integer: {
        const auto *value{std::get_if<std::int64_t>(&node.data)};
        if (value == nullptr) {
            return schema_failure(origin, path,
                                  fmt::format("expected {}, found {}",
                                              schema_kind_name(expected.kind),
                                              value_kind_name(actual)));
        }
        if (*value < expected.integer_min || *value > expected.integer_max) {
            return schema_failure(
                origin, path,
                fmt::format("integer {} is out of range [{}, {}]", *value,
                            expected.integer_min, expected.integer_max));
        }
        if (!expected.integer_allowed.empty() &&
            std::find(expected.integer_allowed.begin(),
                      expected.integer_allowed.end(),
                      *value) == expected.integer_allowed.end()) {
            auto allowed{std::string{}};
            for (std::size_t index{0}; index < expected.integer_allowed.size();
                 ++index) {
                if (index != 0) {
                    allowed += ", ";
                }
                allowed += fmt::format("{}", expected.integer_allowed[index]);
            }
            return schema_failure(
                origin, path,
                fmt::format("integer {} is not one of the allowed values [{}]",
                            *value, allowed));
        }
        return status_ok();
    }
    case schema_kind::floating:
        if (actual != value_kind::floating && actual != value_kind::integer) {
            return schema_failure(origin, path,
                                  fmt::format("expected {}, found {}",
                                              schema_kind_name(expected.kind),
                                              value_kind_name(actual)));
        }
        return status_ok();
    case schema_kind::string:
        if (actual != value_kind::string) {
            return schema_failure(origin, path,
                                  fmt::format("expected {}, found {}",
                                              schema_kind_name(expected.kind),
                                              value_kind_name(actual)));
        }
        if (expected.format != string_format::any) {
            const auto &text{std::get<std::string>(node.data)};
            if (expected.format == string_format::identifier &&
                !is_valid_identifier(text)) {
                return schema_failure(
                    origin, path,
                    "expected a resource identifier in [namespace:]path form");
            }
            if (expected.format == string_format::uuid &&
                !is_valid_uuid(text)) {
                return schema_failure(
                    origin, path, "expected a hyphenated 36-character uuid");
            }
        }
        return status_ok();
    case schema_kind::array: {
        const auto *values{std::get_if<config_array>(&node.data)};
        if (values == nullptr) {
            return schema_failure(origin, path,
                                  fmt::format("expected {}, found {}",
                                              schema_kind_name(expected.kind),
                                              value_kind_name(actual)));
        }
        if (expected.element == nullptr) {
            return status_ok();
        }
        for (std::size_t index{0}; index < values->size(); ++index) {
            path.push_back(fmt::format("[{}]", index));
            if (auto validated{validate_node((*values)[index],
                                             *expected.element, origin, path)};
                !validated) {
                return validated;
            }
            path.pop_back();
        }
        return status_ok();
    }
    case schema_kind::table: {
        const auto *object{std::get_if<config_object>(&node.data)};
        if (object == nullptr) {
            return schema_failure(origin, path,
                                  fmt::format("expected {}, found {}",
                                              schema_kind_name(expected.kind),
                                              value_kind_name(actual)));
        }
        return validate_table(*object, expected, origin, path);
    }
    case schema_kind::map: {
        const auto *object{std::get_if<config_object>(&node.data)};
        if (object == nullptr) {
            return schema_failure(origin, path,
                                  fmt::format("expected {}, found {}",
                                              schema_kind_name(expected.kind),
                                              value_kind_name(actual)));
        }
        return validate_map(*object, expected, origin, path);
    }
    }
    return status_ok();
}

} // namespace

auto document::validate_at(std::span<const std::string_view> path,
                           const schema &expected) const -> status {
    if (impl_ == nullptr) {
        return std::unexpected{
            make_error(error_code::not_found, "config: document is empty")};
    }
    std::vector<std::string> field_path{};
    field_path.reserve(path.size());
    for (const auto component : path) {
        field_path.emplace_back(component);
    }
    if (path.empty()) {
        if (expected.kind == schema_kind::table) {
            return validate_table(impl_->table, expected, impl_->origin,
                                  field_path);
        }
        if (expected.kind == schema_kind::map) {
            return validate_map(impl_->table, expected, impl_->origin,
                                field_path);
        }
        if (expected.kind == schema_kind::any) {
            return status_ok();
        }
        if (expected.kind == schema_kind::unsupported) {
            return schema_failure(
                impl_->origin, field_path,
                fmt::format("field type '{}' cannot be configured",
                            expected.unsupported_type));
        }
        return schema_failure(impl_->origin, field_path,
                              fmt::format("expected {}, found table",
                                          schema_kind_name(expected.kind)));
    }
    const auto *node{node_at(impl_->table, path)};
    if (node == nullptr) {
        return schema_failure(impl_->origin, field_path, "node is missing");
    }
    return validate_node(*node, expected, impl_->origin, field_path);
}

auto document::validate(const schema &expected) const -> status {
    return validate_at({}, expected);
}

namespace {

[[nodiscard]] auto read_flat_file(std::string_view path, bool required,
                                  const schema *expected)
    -> result<flat_table> {
    if (path.empty()) {
        return flat_table{};
    }
    if (!required) {
        // A missing optional layer is an empty layer; a layer that exists but
        // cannot be inspected (permission denied, a parent that is not a
        // directory) is a failure, not "absent". `status_at` reports those
        // filesystem errors instead of folding them into a boolean, so a
        // configuration file that is present but unreadable never silently
        // falls back to defaults.
        auto status{io::status_at(path)};
        if (!status) {
            return std::unexpected{
                make_error(status.error().code,
                           "config: cannot inspect '" + std::string{path} +
                               "': " + status.error().message)};
        }
        if (!status->exists) {
            return flat_table{};
        }
    }
    const io::read_options options{.max_bytes = 4ULL * 1024ULL * 1024ULL,
                                   .allow_symlink = false};
    auto text{io::read_text(path, options)};
    if (!text) {
        if (!required && text.error().code == error_code::not_found) {
            return flat_table{};
        }
        return std::unexpected{make_error(
            text.error().code, "config: cannot read '" + std::string{path} +
                                   "': " + text.error().message)};
    }
    auto table{parse_table_text(*text, path)};
    if (!table) {
        return std::unexpected{std::move(table.error())};
    }
    if (expected != nullptr) {
        const std::string origin{path};
        std::vector<std::string> field_path{};
        if (expected->kind == schema_kind::table) {
            if (auto validated{
                    validate_table(*table, *expected, origin, field_path)};
                !validated) {
                return std::unexpected{std::move(validated.error())};
            }
        } else if (expected->kind == schema_kind::map) {
            if (auto validated{
                    validate_map(*table, *expected, origin, field_path)};
                !validated) {
                return std::unexpected{std::move(validated.error())};
            }
        }
    }
    flat_table flat;
    flatten_table(*table, flat);
    return flat;
}

} // namespace

struct view::impl {
    std::string name;
    flat_table table;
};

view::view() noexcept = default;
view::~view() = default;

view::view(std::shared_ptr<const impl> state) noexcept
    : impl_{std::move(state)} {}

auto view::name() const noexcept -> std::string_view {
    return impl_ != nullptr ? std::string_view{impl_->name}
                            : std::string_view{};
}

auto view::valid() const noexcept -> bool { return impl_ != nullptr; }

auto view::contains(std::string_view key) const noexcept -> bool {
    return impl_ != nullptr && flat_node(impl_->table, key) != nullptr;
}

auto view::kind(std::string_view key) const noexcept -> value_kind {
    if (impl_ == nullptr) {
        return value_kind::missing;
    }
    return kind_of(flat_node(impl_->table, key));
}

auto view::get_bool(std::string_view key, bool fallback) const -> bool {
    if (impl_ == nullptr) {
        return fallback;
    }
    return view_bool(flat_node(impl_->table, key), fallback);
}

auto view::get_int64(std::string_view key, std::int64_t fallback) const
    -> std::int64_t {
    if (impl_ == nullptr) {
        return fallback;
    }
    return view_int64(flat_node(impl_->table, key), fallback);
}

auto view::get_double(std::string_view key, double fallback) const -> double {
    if (impl_ == nullptr) {
        return fallback;
    }
    return view_double(flat_node(impl_->table, key), fallback);
}

auto view::get_string(std::string_view key, std::string_view fallback) const
    -> std::string {
    if (impl_ == nullptr) {
        return std::string{fallback};
    }
    return view_string(flat_node(impl_->table, key), fallback);
}

auto view::get_strings(std::string_view key,
                       std::span<const std::string_view> fallback) const
    -> std::vector<std::string> {
    if (impl_ == nullptr) {
        return copy_fallback(fallback);
    }
    return view_strings(flat_node(impl_->table, key), fallback);
}

struct store::impl {
    // All entry state below is guarded by `mutex`. Views keep their own
    // immutable snapshot and stay readable after the lock is released.
    struct entry {
        std::string name;
        std::string path;
        std::string defaults_path;
        schema_ptr schema{};
        flat_table defaults;
        flat_table fallback;
        flat_table user;
        flat_table overrides;
        bool dirty{false};
        std::shared_ptr<const view::impl> snapshot;
    };

    mutable std::mutex mutex{};
    std::vector<entry> entries;

    [[nodiscard]] auto find(std::string_view name) noexcept -> entry * {
        for (auto &candidate : entries) {
            if (candidate.name == name) {
                return &candidate;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto find(std::string_view name) const noexcept
        -> const entry * {
        for (const auto &candidate : entries) {
            if (candidate.name == name) {
                return &candidate;
            }
        }
        return nullptr;
    }

    // The following helpers require `mutex` to be held by the caller.
    [[nodiscard]] auto set(std::string_view name, std::string_view key,
                           config_value value, layer target) -> status;
    [[nodiscard]] auto reload_entry(entry &value) -> status;
    [[nodiscard]] auto save_entry(entry &value) -> status;

    static void rebuild(entry &value) {
        auto merged{value.defaults};
        merge_flat(merged, value.fallback);
        merge_flat(merged, value.user);
        merge_flat(merged, value.overrides);
        auto state{std::make_shared<view::impl>()};
        state->name = value.name;
        state->table = std::move(merged);
        value.snapshot = std::move(state);
    }

    // Programmatic updates validate the effective table across every layer,
    // so a partial update can rely on keys already supplied by another layer
    // while a change that leaves the merged result invalid is rejected before
    // any layer or snapshot changes.
    [[nodiscard]] static auto
    validate_effective(const entry &value, const flat_table &defaults,
                       const flat_table &fallback, const flat_table &user,
                       const flat_table &overrides,
                       std::string_view origin_override = {}) -> status {
        if (value.schema == nullptr) {
            return status_ok();
        }
        auto merged{defaults};
        merge_flat(merged, fallback);
        merge_flat(merged, user);
        merge_flat(merged, overrides);
        const auto parsed{unflatten(merged)};
        std::vector<std::string> field_path{};
        const auto origin{std::string{
            !origin_override.empty()
                ? origin_override
                : (value.path.empty() ? std::string_view{value.name}
                                      : std::string_view{value.path})}};
        return validate_table(parsed, *value.schema, origin, field_path);
    }
};

store::store() : impl_{std::make_unique<impl>()} {}
store::store(store &&) noexcept = default;
auto store::operator=(store &&) noexcept -> store & = default;
store::~store() = default;

auto store::empty() -> store { return store{}; }

auto store::mount(mount_options options) -> status {
    const std::lock_guard lock{impl_->mutex};
    if (!valid_namespace(options.name)) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "config: invalid namespace '" + options.name + "'")};
    }
    if (options.path.empty()) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "config: empty path for namespace '" +
                                              options.name + "'")};
    }
    if (impl_->find(options.name) != nullptr) {
        return std::unexpected{make_error(error_code::already_exists,
                                          "config: namespace '" + options.name +
                                              "' is already mounted")};
    }
    auto &entry{impl_->entries.emplace_back()};
    entry.name = std::move(options.name);
    entry.path = std::move(options.path);
    entry.defaults_path = std::move(options.defaults_path);
    entry.schema = runtime_schema(entry.name);
    return status_ok();
}

auto store::load_all() -> status {
    const std::lock_guard lock{impl_->mutex};
    for (auto &entry : impl_->entries) {
        auto defaults{read_flat_file(entry.defaults_path,
                                     !entry.defaults_path.empty(),
                                     entry.schema.get())};
        if (!defaults) {
            return std::unexpected{std::move(defaults.error())};
        }
        auto user{read_flat_file(entry.path, false, entry.schema.get())};
        if (!user) {
            return std::unexpected{std::move(user.error())};
        }
        entry.defaults = std::move(*defaults);
        entry.fallback = flat_table{};
        entry.user = std::move(*user);
        entry.overrides = flat_table{};
        entry.dirty = false;
        impl::rebuild(entry);
    }
    return status_ok();
}

auto store::apply_document(std::string_view name, const document &source)
    -> status {
    const std::lock_guard lock{impl_->mutex};
    if (!valid_namespace(name)) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "config: invalid namespace '" +
                                              std::string{name} + "'")};
    }
    if (source.impl_ == nullptr) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "config: cannot apply an empty document to namespace '" +
                           std::string{name} + "'")};
    }
    auto *entry{impl_->find(name)};
    const auto schema{entry != nullptr && entry->schema != nullptr
                          ? entry->schema
                          : runtime_schema(name)};
    flat_table values{};
    flatten_table(source.impl_->table, values);
    if (entry == nullptr) {
        impl::entry candidate{};
        candidate.name = std::string{name};
        candidate.schema = schema;
        if (auto validated{impl::validate_effective(
                candidate, candidate.defaults, candidate.fallback,
                candidate.user, values, source.origin())};
            !validated) {
            return validated;
        }
        auto &created{impl_->entries.emplace_back()};
        created.name = std::move(candidate.name);
        created.schema = std::move(candidate.schema);
        created.overrides = std::move(values);
        impl::rebuild(created);
        return status_ok();
    }
    if (auto validated{impl::validate_effective(*entry, entry->defaults,
                                                entry->fallback, entry->user,
                                                values, source.origin())};
        !validated) {
        return validated;
    }
    entry->overrides = std::move(values);
    // An in-memory overlay layer never changes the file-backed user layer, so
    // an unsaved user edit must stay dirty for save_all().
    impl::rebuild(*entry);
    return status_ok();
}

auto store::clear_document(std::string_view name) -> status {
    const std::lock_guard lock{impl_->mutex};
    auto *entry{impl_->find(name)};
    if (entry == nullptr) {
        return status_ok();
    }
    const auto cleared{flat_table{}};
    if (auto validated{impl::validate_effective(
            *entry, entry->defaults, entry->fallback, entry->user, cleared)};
        !validated) {
        return validated;
    }
    entry->overrides.clear();
    impl::rebuild(*entry);
    return status_ok();
}

auto store::module(std::string_view name) const -> result<view> {
    const std::lock_guard lock{impl_->mutex};
    auto *entry{impl_->find(name)};
    if (entry == nullptr) {
        return std::unexpected{make_error(
            error_code::not_found,
            "config: namespace '" + std::string{name} + "' is not mounted")};
    }
    if (entry->snapshot == nullptr) {
        impl::rebuild(*entry);
    }
    return view{entry->snapshot};
}

auto store::names() const -> std::vector<std::string> {
    const std::lock_guard lock{impl_->mutex};
    return impl_->entries |
           std::views::transform([](const auto &entry) { return entry.name; }) |
           std::ranges::to<std::vector<std::string>>();
}

auto store::path(std::string_view name) const -> result<std::string> {
    const std::lock_guard lock{impl_->mutex};
    const auto *entry{impl_->find(name)};
    if (entry == nullptr) {
        return std::unexpected{make_error(
            error_code::not_found,
            "config: namespace '" + std::string{name} + "' is not mounted")};
    }
    return entry->path;
}

auto store::impl::set(std::string_view name, std::string_view key,
                      config_value value, layer target) -> status {
    auto *target_entry{find(name)};
    if (target_entry == nullptr) {
        return std::unexpected{make_error(
            error_code::not_found,
            "config: namespace '" + std::string{name} + "' is not mounted")};
    }
    auto candidate{target == layer::fallback
                       ? target_entry->fallback
                       : (target == layer::user ? target_entry->user
                                                : target_entry->overrides)};
    if (auto status{set_flat(candidate, key, std::move(value))}; !status) {
        return status;
    }
    const auto &defaults{target_entry->defaults};
    const auto &fallback{target == layer::fallback ? candidate
                                                   : target_entry->fallback};
    const auto &user{target == layer::user ? candidate : target_entry->user};
    const auto &overrides{target == layer::override ? candidate
                                                    : target_entry->overrides};
    if (auto validated{validate_effective(*target_entry, defaults, fallback,
                                          user, overrides)};
        !validated) {
        return validated;
    }
    if (target == layer::fallback) {
        target_entry->fallback = std::move(candidate);
    } else if (target == layer::user) {
        target_entry->user = std::move(candidate);
    } else {
        target_entry->overrides = std::move(candidate);
    }
    if (target == layer::user) {
        target_entry->dirty = true;
    }
    target_entry->snapshot.reset();
    return status_ok();
}

auto store::set_bool(std::string_view name, std::string_view key, bool value,
                     layer target) -> status {
    const std::lock_guard lock{impl_->mutex};
    return impl_->set(name, key, config_bool(value), target);
}

auto store::set_int64(std::string_view name, std::string_view key,
                      std::int64_t value, layer target) -> status {
    const std::lock_guard lock{impl_->mutex};
    return impl_->set(name, key, config_int64(value), target);
}

auto store::set_double(std::string_view name, std::string_view key,
                       double value, layer target) -> status {
    const std::lock_guard lock{impl_->mutex};
    return impl_->set(name, key, config_double(value), target);
}

auto store::set_string(std::string_view name, std::string_view key,
                       std::string_view value, layer target) -> status {
    const std::lock_guard lock{impl_->mutex};
    return impl_->set(name, key, config_string(value), target);
}

auto store::set_strings(std::string_view name, std::string_view key,
                        std::span<const std::string_view> value, layer target)
    -> status {
    const std::lock_guard lock{impl_->mutex};
    return impl_->set(name, key, config_strings(value), target);
}

auto store::erase(std::string_view name, std::string_view key, layer target)
    -> status {
    const std::lock_guard lock{impl_->mutex};
    auto *entry{impl_->find(name)};
    if (entry == nullptr) {
        return std::unexpected{make_error(
            error_code::not_found,
            "config: namespace '" + std::string{name} + "' is not mounted")};
    }
    auto candidate{
        target == layer::fallback
            ? entry->fallback
            : (target == layer::user ? entry->user : entry->overrides)};
    if (auto status{erase_flat(candidate, key)}; !status) {
        return status;
    }
    const auto &fallback{target == layer::fallback ? candidate
                                                   : entry->fallback};
    const auto &user{target == layer::user ? candidate : entry->user};
    const auto &overrides{target == layer::override ? candidate
                                                    : entry->overrides};
    if (auto validated{impl::validate_effective(*entry, entry->defaults,
                                                fallback, user, overrides)};
        !validated) {
        return validated;
    }
    if (target == layer::fallback) {
        entry->fallback = std::move(candidate);
    } else if (target == layer::user) {
        entry->user = std::move(candidate);
    } else {
        entry->overrides = std::move(candidate);
    }
    if (target == layer::user) {
        entry->dirty = true;
    }
    entry->snapshot.reset();
    return status_ok();
}

auto store::reload(std::string_view name) -> status {
    const std::lock_guard lock{impl_->mutex};
    auto *entry{impl_->find(name)};
    if (entry == nullptr) {
        return std::unexpected{make_error(
            error_code::not_found,
            "config: namespace '" + std::string{name} + "' is not mounted")};
    }
    return impl_->reload_entry(*entry);
}

auto store::reload_all() -> status {
    const std::lock_guard lock{impl_->mutex};
    for (auto &entry : impl_->entries) {
        if (auto status{impl_->reload_entry(entry)}; !status) {
            return status;
        }
    }
    return status_ok();
}

auto store::save(std::string_view name) -> status {
    const std::lock_guard lock{impl_->mutex};
    auto *entry{impl_->find(name)};
    if (entry == nullptr) {
        return std::unexpected{make_error(
            error_code::not_found,
            "config: namespace '" + std::string{name} + "' is not mounted")};
    }
    return impl_->save_entry(*entry);
}

auto store::save_all() -> status {
    const std::lock_guard lock{impl_->mutex};
    for (auto &entry : impl_->entries) {
        if (!entry.dirty) {
            continue;
        }
        if (auto status{impl_->save_entry(entry)}; !status) {
            return status;
        }
    }
    return status_ok();
}

auto store::dirty(std::string_view name) const -> bool {
    const std::lock_guard lock{impl_->mutex};
    const auto *entry{impl_->find(name)};
    return entry != nullptr && entry->dirty;
}

auto store::impl::reload_entry(entry &value) -> status {
    auto user{read_flat_file(value.path, false, value.schema.get())};
    if (!user) {
        return std::unexpected{std::move(user.error())};
    }
    value.user = std::move(*user);
    value.dirty = false;
    rebuild(value);
    return status_ok();
}

auto store::impl::save_entry(entry &value) -> status {
    // A persisted namespace must stand on its own when the next start reads it,
    // so values that only validate because another in-memory layer supplies a
    // required sibling are not written to disk.
    const auto empty{flat_table{}};
    if (auto validated{validate_effective(value, empty, empty, value.user,
                                          empty, value.path)};
        !validated) {
        return validated;
    }
    auto text{std::string{}};
    auto document_value{unflatten(value.user)};
    if (glz::write_toml(document_value, text)) {
        return std::unexpected{make_error(
            error_code::io_error,
            "config: cannot serialize namespace '" + value.name + "'")};
    }
    if (auto status{io::atomic_write_text(value.path, text)}; !status) {
        return status;
    }
    value.dirty = false;
    return status_ok();
}

auto toml_escape(std::string_view text) -> std::string {
    std::string out;
    out.reserve(text.size() + 8U);
    for (const char raw : text) {
        const auto character{static_cast<unsigned char>(raw)};
        switch (character) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\r':
            out += "\\r";
            break;
        default:
            if (character < 0x20U || character == 0x7FU) {
                out += fmt::format("\\u{:04X}",
                                   static_cast<unsigned int>(character));
            } else {
                out.push_back(raw);
            }
            break;
        }
    }
    return out;
}

auto toml_string(std::string_view text) -> std::string {
    return fmt::format("\"{}\"", toml_escape(text));
}

auto comment_text(std::string_view text) -> std::string {
    std::string out;
    out.reserve(text.size());
    for (const char raw : text) {
        const auto character{static_cast<unsigned char>(raw)};
        out.push_back(character < 0x20U || character == 0x7FU ? ' ' : raw);
    }
    return out;
}

auto require_string(const document &doc, std::span<const std::string_view> path,
                    std::string_view context) -> result<std::string> {
    auto value{doc.get_string_at(path)};
    if (!value) {
        return std::unexpected{
            make_error(error_code::parse_error,
                       fmt::format("{}: {}", context, value.error().message))};
    }
    return value;
}

} // namespace refrain::core::config
