// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/error.hpp>
#include <refrain/core/io.hpp>

#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace refrain::core::config {

/// Kinds exposed by the literal-key introspection API (dates/times are
/// reported as `other`; manifests never use them).
enum class value_kind : std::uint8_t {
    missing = 0,
    boolean,
    integer,
    floating,
    string,
    array,
    table,
    other,
};

/// Configuration schema node kinds used to validate a parsed document before
/// it is applied. `unsupported` records a generated field type the validator
/// cannot represent; supplying that field fails with its path, while leaving
/// the field out stays valid.
enum class schema_kind : std::uint8_t {
    boolean,
    integer,
    floating,
    string,
    array,
    table,
    map,
    any,
    unsupported,
};

/// Constraint applied to a string schema. `identifier` accepts the
/// `[namespace:]path` resource-location form (lowercase ASCII, `/`-separated
/// path segments without `.` or `..`); `uuid` accepts the canonical 36
/// character hyphenated hexadecimal form.
enum class string_format : std::uint8_t {
    any,
    identifier,
    uuid,
};

struct schema;
using schema_ptr = std::shared_ptr<const schema>;

/// One named field of a table schema. Fields are sorted by name for
/// deterministic validation errors.
struct schema_field {
    std::string name{};
    schema_ptr type{};
    bool required{false};
    /// Serialized default declared by the schema (for example "5000" for an
    /// integer field or "info" for a string field). Empty when the schema
    /// declares no default.
    std::optional<std::string> default_value{};
};

/// Recursive validation schema for a configuration table or value.
struct schema {
    schema_kind kind{schema_kind::any};
    schema_ptr element{};
    std::vector<schema_field> fields{};
    std::int64_t integer_min{std::numeric_limits<std::int64_t>::min()};
    std::int64_t integer_max{std::numeric_limits<std::int64_t>::max()};
    /// When non-empty, only these integers are accepted (enumeration types).
    std::vector<std::int64_t> integer_allowed{};
    /// String constraint checked after the value is known to be a string.
    string_format format{string_format::any};
    std::string unsupported_type{};
};

[[nodiscard]] auto make_boolean_schema() -> schema_ptr;
[[nodiscard]] auto make_integer_schema(
    std::int64_t minimum = std::numeric_limits<std::int64_t>::min(),
    std::int64_t maximum = std::numeric_limits<std::int64_t>::max())
    -> schema_ptr;
[[nodiscard]] auto make_enum_schema(std::vector<std::int64_t> allowed_values)
    -> schema_ptr;
[[nodiscard]] auto make_floating_schema() -> schema_ptr;
[[nodiscard]] auto make_string_schema(string_format format = string_format::any)
    -> schema_ptr;
[[nodiscard]] auto make_any_schema() -> schema_ptr;
[[nodiscard]] auto make_array_schema(schema_ptr element) -> schema_ptr;
[[nodiscard]] auto make_table_schema(std::vector<schema_field> fields)
    -> schema_ptr;
/// Map schema whose values are validated against `value`; keys are arbitrary
/// strings (the only key type TOML tables can express).
[[nodiscard]] auto make_map_schema(schema_ptr value) -> schema_ptr;
[[nodiscard]] auto make_unsupported_schema(std::string type) -> schema_ptr;

/// Translate a generated metadata type reference into a validation schema.
///
/// `reference` is either a generated C++ type id or a schema resource path
/// (`schema/...rsc`, optionally `path#<type-id>` when the file declares more
/// than one type). Returns null when the reference does not name a generated
/// type.
[[nodiscard]] auto generated_schema(std::string_view reference) -> schema_ptr;

/// Schema of one generated runtime configuration namespace (`host`,
/// `runtime`, `network`, `world`, `storage`, `permissions`, `mods` or
/// `mods_admin`). Returns null for any other name. Fields with a schema
/// default are accepted when omitted; integer fields carry the declared
/// bounds.
[[nodiscard]] auto runtime_schema(std::string_view name) -> schema_ptr;

/// Parsed TOML document (engine settings, gamepack manifests, mod
/// manifests).
///
/// The TOML implementation type is hidden behind a pimpl so the rest of the
/// engine is not coupled to the TOML library (glaze) and error handling maps to
/// `result`.
/// Keys are dotted paths: `"gamepack.id"`, `"mods.list"`.
class document {
  public:
    document(document &&other) noexcept;
    auto operator=(document &&other) noexcept -> document &;

    document(const document &other) noexcept;
    auto operator=(const document &other) noexcept -> document &;

    ~document();

    /// Parse a TOML file.
    ///
    /// Configuration and manifests are untrusted input: the default options
    /// cap the read at 16 MiB and refuse to follow a symlink. Callers that
    /// need other limits pass explicit `read_options`.
    [[nodiscard]] static auto
    parse_file(std::string_view path,
               const io::read_options &options = io::read_options{
                   .max_bytes = 16ULL * 1024ULL * 1024ULL,
                   .allow_symlink = false}) -> result<document>;

    [[nodiscard]] static auto parse_text(std::string_view text,
                                         std::string_view origin = "<memory>")
        -> result<document>;

    [[nodiscard]] auto origin() const noexcept -> std::string_view;

    /// True when the dotted key resolves to a node.
    ///
    /// An empty key is not a valid dotted key and always reports `false`; the
    /// getters treat it as missing too, so the two APIs agree. The document
    /// root is addressed with the literal-path API instead:
    /// `contains_at({})` is true for a valid document and `keys("")` lists the
    /// root table.
    [[nodiscard]] auto contains(std::string_view key) const noexcept -> bool;
    [[nodiscard]] auto kind(std::string_view key) const noexcept -> value_kind;

    [[nodiscard]] auto get_bool(std::string_view key, bool fallback) const
        -> bool;

    [[nodiscard]] auto get_int64(std::string_view key,
                                 std::int64_t fallback) const -> std::int64_t;

    [[nodiscard]] auto get_double(std::string_view key, double fallback) const
        -> double;

    [[nodiscard]] auto get_string(std::string_view key,
                                  std::string_view fallback) const
        -> std::string;

    /// String array getter; returns `fallback` when the key is missing or not
    /// an array of strings.
    [[nodiscard]] auto
    get_strings(std::string_view key,
                std::span<const std::string_view> fallback = {}) const
        -> std::vector<std::string>;

    /// String array getter addressed by literal key components (no dotted-path
    /// splitting). Use this for tables whose keys themselves contain dots, e.g.
    /// `[mods."refrain.sim.vanilla"]`: path = {"mods",
    /// "refrain.sim.vanilla", "requires"}.
    ///
    /// Missing nodes and wrong element types are reported as errors (unlike
    /// the dotted-path getters, which use a fallback).
    [[nodiscard]] auto
    get_strings_at(std::span<const std::string_view> path) const
        -> result<std::vector<std::string>>;

    /// Scalar string getter by literal key path (error on missing/wrong type).
    [[nodiscard]] auto
    get_string_at(std::span<const std::string_view> path) const
        -> result<std::string>;

    /// Integer getter by literal key path (error on missing/wrong type).
    /// TOML integers are stored as `int64_t`, so this is the exact width.
    [[nodiscard]] auto
    get_int64_at(std::span<const std::string_view> path) const
        -> result<std::int64_t>;

    /// Boolean getter by literal key path (error on missing/wrong type).
    [[nodiscard]] auto get_bool_at(std::span<const std::string_view> path) const
        -> result<bool>;

    /// Sorted direct child keys of the table at a literal key path. The empty
    /// path addresses the document root. Missing nodes are `not_found`; nodes
    /// that exist but are not tables are `parse_error` (the same code the
    /// other `*_at()` getters report for a type mismatch).
    [[nodiscard]] auto keys_at(std::span<const std::string_view> path) const
        -> result<std::vector<std::string>>;

    /// Node kind at a literal key path (`missing` when it does not exist).
    [[nodiscard]] auto
    kind_at(std::span<const std::string_view> path) const noexcept
        -> value_kind;

    /// True when the node at a literal key path exists.
    [[nodiscard]] auto
    contains_at(std::span<const std::string_view> path) const noexcept -> bool;

    /// Normalized TOML dump of the table at a literal key path (empty when the
    /// path does not name a table). `excluded_keys` removes direct child keys
    /// from the emitted fragment, e.g. resolver metadata such as `requires`.
    [[nodiscard]] auto
    dump_table_at(std::span<const std::string_view> path,
                  std::span<const std::string_view> excluded_keys = {}) const
        -> std::string;

    /// Child keys of a table (`""` = document root), sorted for determinism.
    [[nodiscard]] auto keys(std::string_view table_key) const
        -> std::vector<std::string>;

    /// Deterministic normalized dump (stable key order) for
    /// diagnostics/logging.
    [[nodiscard]] auto dump() const -> std::string;

    /// Validate the document root against a configuration schema. Unknown
    /// table fields, type mismatches and out-of-range integers fail with the
    /// offending field path in the error message.
    [[nodiscard]] auto validate(const schema &expected) const -> status;

    /// Validate the node at a literal key path against a configuration schema.
    /// Error paths are prefixed with the literal components, so a caller
    /// validating an embedded table reports the full field path.
    [[nodiscard]] auto validate_at(std::span<const std::string_view> path,
                                   const schema &expected) const -> status;

  private:
    friend class store;
    struct impl;

    explicit document(std::shared_ptr<const impl> parsed) noexcept;

    std::shared_ptr<const impl> impl_;
};

/// Read-only view of one mounted configuration namespace. Copies share an
/// immutable snapshot, so an I/O thread may keep a view across reloads.
class view {
  public:
    view() noexcept;
    view(const view &) noexcept = default;
    auto operator=(const view &) noexcept -> view & = default;
    view(view &&) noexcept = default;
    auto operator=(view &&) noexcept -> view & = default;
    ~view();

    [[nodiscard]] auto name() const noexcept -> std::string_view;

    /// True when the view has a mounted snapshot. A default view is empty:
    /// every getter returns its fallback and `contains` is false.
    [[nodiscard]] auto valid() const noexcept -> bool;

    [[nodiscard]] auto contains(std::string_view key) const noexcept -> bool;
    [[nodiscard]] auto kind(std::string_view key) const noexcept -> value_kind;

    [[nodiscard]] auto get_bool(std::string_view key, bool fallback) const
        -> bool;
    [[nodiscard]] auto get_int64(std::string_view key,
                                 std::int64_t fallback) const -> std::int64_t;
    [[nodiscard]] auto get_double(std::string_view key, double fallback) const
        -> double;
    [[nodiscard]] auto get_string(std::string_view key,
                                  std::string_view fallback) const
        -> std::string;
    [[nodiscard]] auto
    get_strings(std::string_view key,
                std::span<const std::string_view> fallback = {}) const
        -> std::vector<std::string>;

  private:
    struct impl;
    explicit view(std::shared_ptr<const impl> state) noexcept;

    std::shared_ptr<const impl> impl_{};

    friend class store;
};

/// One namespace mounted from a TOML file, optionally layered over a defaults
/// file shipped by a provider package.
struct mount_options {
    std::string name{};
    std::string path{};
    std::string defaults_path{};
};

/// Which layer a write targets. `fallback` holds values imported from the
/// official server files (`server.properties`, `eula.txt`) below the user
/// file; `user` is persisted by save(); `override` models CLI overrides and is
/// never written to disk.
enum class layer : std::uint8_t { fallback, user, override };

/// Host-owned configuration store composed of one TOML file per namespace.
///
/// Operations on a store are synchronised so `module()` may run concurrently
/// with `load_all()`, `reload()` or writes without observing partial updates.
/// Views are immutable snapshots and may be read from other threads without
/// holding a store lock, including across reloads.
class store {
  public:
    store();
    store(store &&) noexcept;
    auto operator=(store &&) noexcept -> store &;
    store(const store &) = delete;
    auto operator=(const store &) -> store & = delete;
    ~store();

    [[nodiscard]] static auto empty() -> store;

    /// Register a namespace. The file is read by load_all()/reload(); a
    /// missing user file is an empty layer. Duplicate names fail with
    /// `already_exists`, invalid names with `invalid_argument`.
    [[nodiscard]] auto mount(mount_options options) -> status;

    /// Mount or update an in-memory namespace from `source`. The document's
    /// root table replaces the namespace's override layer and is never
    /// persisted; an existing namespace keeps its file layers. Used for
    /// effective overlay submod configuration exposed to mods.
    [[nodiscard]] auto apply_document(std::string_view name,
                                      const document &source) -> status;

    /// Clear the in-memory override layer of `name`, leaving the namespace
    /// mounted. A missing namespace is a no-op.
    [[nodiscard]] auto clear_document(std::string_view name) -> status;

    [[nodiscard]] auto load_all() -> status;

    [[nodiscard]] auto module(std::string_view name) const -> result<view>;
    [[nodiscard]] auto names() const -> std::vector<std::string>;

    /// File the namespace was mounted from, as a copy.
    ///
    /// A consumer that watches the file for edits stores this once at setup:
    /// the store is not thread-safe, and a later `mount()` may move the mount
    /// table, so the string cannot be borrowed from it.
    [[nodiscard]] auto path(std::string_view name) const -> result<std::string>;

    [[nodiscard]] auto set_bool(std::string_view name, std::string_view key,
                                bool value, layer target = layer::user)
        -> status;
    [[nodiscard]] auto set_int64(std::string_view name, std::string_view key,
                                 std::int64_t value, layer target = layer::user)
        -> status;
    [[nodiscard]] auto set_double(std::string_view name, std::string_view key,
                                  double value, layer target = layer::user)
        -> status;
    [[nodiscard]] auto set_string(std::string_view name, std::string_view key,
                                  std::string_view value,
                                  layer target = layer::user) -> status;
    [[nodiscard]] auto set_strings(std::string_view name, std::string_view key,
                                   std::span<const std::string_view> value,
                                   layer target = layer::user) -> status;
    [[nodiscard]] auto erase(std::string_view name, std::string_view key,
                             layer target = layer::user) -> status;

    [[nodiscard]] auto reload(std::string_view name) -> status;
    [[nodiscard]] auto reload_all() -> status;
    [[nodiscard]] auto save(std::string_view name) -> status;
    [[nodiscard]] auto save_all() -> status;
    [[nodiscard]] auto dirty(std::string_view name) const -> bool;

  private:
    struct impl;

    std::unique_ptr<impl> impl_;
};

/// Escape `text` for use inside a TOML basic string (without the quotes).
[[nodiscard]] auto toml_escape(std::string_view text) -> std::string;

/// Quote `text` as a TOML basic string, escaping quotes, backslashes and
/// control characters.
[[nodiscard]] auto toml_string(std::string_view text) -> std::string;

/// Replace control characters with spaces so `text` can be emitted as a
/// single-line TOML comment.
[[nodiscard]] auto comment_text(std::string_view text) -> std::string;

/// Read a required string at a literal key path, mapping every failure to a
/// structural `parse_error` prefixed with `context`.
[[nodiscard]] auto require_string(const document &doc,
                                  std::span<const std::string_view> path,
                                  std::string_view context)
    -> result<std::string>;

} // namespace refrain::core::config
