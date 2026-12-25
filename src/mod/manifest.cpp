// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/mod/manifest.hpp>

#include <montage/submod.hpp>
#include <refrain/core/config.hpp>
#include <refrain/core/semver.hpp>
#include <refrain/mod/config_overlay.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace refrain::mod {

namespace {

namespace config = core::config;

[[nodiscard]] auto fail(error_code code, std::string message) -> error {
    return make_error(code, std::move(message));
}

[[nodiscard]] auto required_string(const config::document &doc,
                                   std::span<const std::string_view> path,
                                   std::string_view section,
                                   std::string_view what)
    -> result<std::string> {
    auto value{doc.get_string_at(path)};
    if (!value) {
        if (value.error().code == error_code::not_found) {
            return std::unexpected{fail(
                error_code::parse_error,
                fmt::format("{}: missing required field '{}'", section, what))};
        }
        return std::unexpected{value.error()};
    }
    return value;
}

[[nodiscard]] auto optional_string(const config::document &doc,
                                   std::span<const std::string_view> path,
                                   std::string_view section,
                                   std::string_view what)
    -> result<std::string> {
    if (!doc.contains_at(path)) {
        return std::string{};
    }
    auto value{required_string(doc, path, section, what)};
    if (!value) {
        return std::unexpected{value.error()};
    }
    // Normalize surrounding whitespace (TOML keeps it inside strings).
    auto &text{*value};
    const auto first{text.find_first_not_of(" \t")};
    if (first == std::string::npos) {
        return std::string{};
    }
    const auto last{text.find_last_not_of(" \t")};
    return text.substr(first, last - first + 1);
}

[[nodiscard]] auto parse_abi_value(const config::document &doc,
                                   std::span<const std::string_view> path,
                                   std::string_view section)
    -> result<std::uint32_t> {
    const auto kind{doc.kind_at(path)};
    std::uint64_t value{0};
    if (kind == config::value_kind::string) {
        auto text{doc.get_string_at(path)};
        if (!text) {
            return std::unexpected{text.error()};
        }
        if (text->empty() || text->size() > 10) {
            return std::unexpected{
                fail(error_code::parse_error,
                     fmt::format("{}: invalid abi '{}'", section, *text))};
        }
        for (const char character : *text) {
            if (character < '0' || character > '9') {
                return std::unexpected{
                    fail(error_code::parse_error,
                         fmt::format("{}: invalid abi '{}'", section, *text))};
            }
            value = value * 10U + static_cast<std::uint64_t>(character - '0');
        }
    } else if (kind == config::value_kind::integer) {
        // The TOML generic DOM stores integers as int64; a numeric string is
        // accepted for readability in manifests (`abi = "1"`). The dotted-path
        // getter is safe here: section names and keys never contain '.'.
        auto dotted{std::string{}};
        for (const auto part : path) {
            if (!dotted.empty()) {
                dotted += '.';
            }
            dotted += part;
        }
        const auto raw{doc.get_int64(dotted, -1)};
        if (raw < 0) {
            return std::unexpected{
                fail(error_code::parse_error,
                     fmt::format("{}: abi must be a non-negative integer or "
                                 "numeric string",
                                 section))};
        }
        value = static_cast<std::uint64_t>(raw);
    } else {
        return std::unexpected{fail(
            error_code::parse_error,
            fmt::format("{}: abi must be a non-negative integer or numeric "
                        "string",
                        section))};
    }
    if (value == 0 || value > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected{
            fail(error_code::parse_error,
                 fmt::format("{}: abi is out of range", section))};
    }
    return static_cast<std::uint32_t>(value);
}

[[nodiscard]] auto parse_meta(const config::document &doc,
                              std::string_view section)
    -> result<manifest_meta> {
    manifest_meta meta{};
    constexpr std::array<std::string_view, 1> meta_path{"meta"};
    const auto kind{doc.kind_at(meta_path)};
    if (kind == config::value_kind::missing) {
        return meta;
    }
    if (kind != config::value_kind::table) {
        return std::unexpected{
            fail(error_code::parse_error,
                 fmt::format("{}: [meta] must be a table", section))};
    }
    constexpr std::array<std::string_view, 6> allowed{
        "display_name", "description", "icon", "license", "homepage", "authors",
    };
    for (const auto &key : doc.keys("meta")) {
        const auto known = std::any_of(
            allowed.begin(), allowed.end(),
            [&key](std::string_view candidate) { return candidate == key; });
        if (!known) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("{}: unknown [meta] key '{}'", section, key))};
        }
    }

    const auto read_optional =
        [&doc, section](std::string_view key) -> result<std::string> {
        const std::array<std::string_view, 2> path{"meta", key};
        return optional_string(doc, path, section, fmt::format("meta.{}", key));
    };
    if (auto value{read_optional("display_name")}; value) {
        meta.display_name = std::move(*value);
    } else {
        return std::unexpected{value.error()};
    }
    if (auto value{read_optional("description")}; value) {
        meta.description = std::move(*value);
    } else {
        return std::unexpected{value.error()};
    }
    if (auto value{read_optional("icon")}; value) {
        meta.icon = std::move(*value);
    } else {
        return std::unexpected{value.error()};
    }
    if (auto value{read_optional("license")}; value) {
        meta.license = std::move(*value);
    } else {
        return std::unexpected{value.error()};
    }
    if (auto value{read_optional("homepage")}; value) {
        meta.homepage = std::move(*value);
    } else {
        return std::unexpected{value.error()};
    }

    const std::array<std::string_view, 2> authors_path{"meta", "authors"};
    if (doc.contains_at(authors_path)) {
        auto authors{doc.get_strings_at(authors_path)};
        if (!authors) {
            return std::unexpected{fail(
                error_code::parse_error,
                fmt::format("{}: [meta].authors must be an array of strings",
                            section))};
        }
        meta.authors = std::move(*authors);
    }
    return meta;
}

/// Package-relative file path safety (external mod entry points, icon paths):
/// relative, '/'-separated, no empty/`.`/`..` segments, no leading '/', no
/// backslashes or control bytes, no Windows drive prefix.
[[nodiscard]] auto is_safe_package_path(std::string_view path) noexcept
    -> bool {
    if (path.empty() || path.size() > 1024 || path.front() == '/' ||
        path.back() == '/' || path.find('\\') != std::string_view::npos) {
        return false;
    }
    if (path.size() >= 2 && path[1] == ':') {
        return false;
    }
    std::size_t start{0};
    while (start <= path.size()) {
        const auto end{path.find('/', start)};
        const auto segment{path.substr(start, end == std::string_view::npos
                                                  ? std::string_view::npos
                                                  : end - start)};
        if (segment.empty() || segment == "." || segment == "..") {
            return false;
        }
        for (const char character : segment) {
            const auto byte{static_cast<unsigned char>(character)};
            if (byte < 0x20 || byte == 0x7F) {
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

[[nodiscard]] auto parse_requirement_table(const config::document &doc,
                                           std::string_view table_name,
                                           std::string_view section,
                                           std::vector<mod_requirement> &out)
    -> status {
    const std::array<std::string_view, 1> table_path{table_name};
    const auto kind{doc.kind_at(table_path)};
    if (kind == config::value_kind::missing) {
        return status_ok();
    }
    if (kind != config::value_kind::table) {
        return std::unexpected{
            fail(error_code::parse_error,
                 fmt::format("{}: [{}] must be a table", section, table_name))};
    }
    for (const auto &key : doc.keys(table_name)) {
        if (!is_valid_mod_id(key)) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("{}: [{}] has an invalid mod id '{}'", section,
                                 table_name, key))};
        }
        const std::array<std::string_view, 2> value_path{table_name, key};
        auto range{doc.get_string_at(value_path)};
        if (!range) {
            return std::unexpected{
                fail(error_code::parse_error,
                     fmt::format("{}: [{}.{}] must be a SemVer range string",
                                 section, table_name, key))};
        }
        auto requirement{
            parse_mod_requirement(fmt::format("{}@{}", key, *range))};
        if (!requirement) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("{}: [{}] '{}': {}", section, table_name, key,
                                 requirement.error().message))};
        }
        const auto duplicate = std::find_if(
            out.begin(), out.end(), [&key](const mod_requirement &existing) {
                return existing.id == key;
            });
        if (duplicate != out.end()) {
            return std::unexpected{
                fail(error_code::already_exists,
                     fmt::format("{}: [{}] lists mod '{}' more than once",
                                 section, table_name, key))};
        }
        out.push_back(std::move(*requirement));
    }
    return status_ok();
}

[[nodiscard]] auto parse_provides(const config::document &doc,
                                  std::string_view section,
                                  std::vector<std::string> &out) -> status {
    constexpr std::array<std::string_view, 1> table_path{"provides"};
    const auto kind{doc.kind_at(table_path)};
    if (kind == config::value_kind::missing) {
        return status_ok();
    }
    if (kind != config::value_kind::table) {
        return std::unexpected{
            fail(error_code::parse_error,
                 fmt::format("{}: [provides] must be a table", section))};
    }
    for (const auto &key : doc.keys("provides")) {
        if (key != "services") {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("{}: unknown [provides] key '{}' (expected "
                                 "'services')",
                                 section, key))};
        }
    }
    const std::array<std::string_view, 2> services_path{"provides", "services"};
    if (!doc.contains_at(services_path)) {
        return std::unexpected{fail(
            error_code::parse_error,
            fmt::format("{}: [provides] must define 'services'", section))};
    }
    auto services{doc.get_strings_at(services_path)};
    if (!services) {
        return std::unexpected{fail(
            error_code::parse_error,
            fmt::format("{}: [provides].services must be an array of strings",
                        section))};
    }
    if (services->empty()) {
        return std::unexpected{fail(
            error_code::invalid_argument,
            fmt::format("{}: [provides].services must not be empty", section))};
    }
    for (const auto &service : *services) {
        if (!is_valid_service_id(service)) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("{}: invalid service id '{}' (expected "
                                 "namespace:name, e.g. refrain:data.packs)",
                                 section, service))};
        }
        if (std::find(out.begin(), out.end(), service) != out.end()) {
            return std::unexpected{
                fail(error_code::already_exists,
                     fmt::format("{}: [provides].services lists '{}' twice",
                                 section, service))};
        }
        out.push_back(service);
    }
    return status_ok();
}

// ---------------------------------------------------------------------------
// custom service contracts
// ---------------------------------------------------------------------------

/// Smallest generated vtable: the 4 x `uint32_t` ABI header.
constexpr std::uint32_t k_min_contract_vtable_size{16};
/// Upper bound keeps a corrupt descriptor from claiming an absurd size.
constexpr std::uint32_t k_max_contract_vtable_size{1U << 20U};

/// A release SemVer triple with a non-zero major: the vtable ABI header can
/// only carry major/minor/patch, so prerelease/build metadata is meaningless
/// here.
[[nodiscard]] auto is_contract_version(const core::semver &version) noexcept
    -> bool {
    return version.major >= 1 && !version.is_prerelease() &&
           version.build.empty();
}

/// True when every comparator bound is a release version; prerelease range
/// semantics do not apply to a contract ABI band.
[[nodiscard]] auto is_release_range(const core::semver_range &range) noexcept
    -> bool {
    for (const auto &alternative : range.alternatives) {
        for (const auto &comparator : alternative) {
            if (comparator.bound.is_prerelease()) {
                return false;
            }
        }
    }
    return true;
}

/// Default compatibility band of a contract version: the whole major line,
/// because an additive minor change is ABI compatible with consumers of an
/// earlier minor.
[[nodiscard]] auto default_contract_compatible(const core::semver &version)
    -> std::string {
    return fmt::format(">={}.0.0 <{}.0.0", version.major, version.major + 1U);
}

[[nodiscard]] auto parse_contract_definition(const config::document &doc,
                                             std::string_view service)
    -> result<contract_definition> {
    const std::string context{fmt::format("mod: [contracts.\"{}\"]", service)};
    if (!is_custom_service_id(service)) {
        return std::unexpected{fail(
            error_code::invalid_argument,
            fmt::format("{}: invalid custom service id '{}' (expected "
                        "namespace:name with a namespace other than 'refrain'; "
                        "first-party contracts are generated from RIDL)",
                        context, service))};
    }

    const std::array<std::string_view, 2> table_path{"contracts", service};
    if (doc.kind_at(table_path) != config::value_kind::table) {
        return std::unexpected{
            fail(error_code::parse_error,
                 fmt::format("{}: the contract descriptor must be a table",
                             context))};
    }
    constexpr std::array<std::string_view, 4> allowed{
        "version", "vtable_size", "compatible", "trusted_providers"};
    auto keys{doc.keys_at(table_path)};
    if (!keys) {
        return std::unexpected{keys.error()};
    }
    for (const auto &key : *keys) {
        const auto known = std::any_of(
            allowed.begin(), allowed.end(),
            [&key](std::string_view candidate) { return candidate == key; });
        if (!known) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("{}: unknown key '{}' (expected version, "
                                 "vtable_size, compatible, trusted_providers)",
                                 context, key))};
        }
    }

    contract_definition definition{};
    definition.service = std::string{service};

    const std::array<std::string_view, 3> version_path{"contracts", service,
                                                       "version"};
    if (!doc.contains_at(version_path)) {
        return std::unexpected{
            fail(error_code::parse_error,
                 fmt::format("{}: missing required field 'version' (the "
                             "contract ABI version)",
                             context))};
    }
    auto version{required_string(doc, version_path, context, "version")};
    if (!version) {
        return std::unexpected{version.error()};
    }
    auto parsed{core::semver::parse(*version)};
    if (!parsed.has_value() || !is_contract_version(*parsed)) {
        return std::unexpected{
            fail(error_code::invalid_argument,
                 fmt::format("{}: version '{}' is not a release SemVer with a "
                             "non-zero major",
                             context, *version))};
    }
    if (parsed->major == std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected{
            fail(error_code::invalid_argument,
                 fmt::format("{}: version '{}' major cannot be incremented",
                             context, *version))};
    }
    definition.version = std::move(*parsed);

    const std::array<std::string_view, 3> size_path{"contracts", service,
                                                    "vtable_size"};
    if (!doc.contains_at(size_path)) {
        return std::unexpected{
            fail(error_code::parse_error,
                 fmt::format("{}: missing required field 'vtable_size' (the "
                             "generated vtable struct_size)",
                             context))};
    }
    auto vtable_size{doc.get_int64_at(size_path)};
    if (!vtable_size) {
        return std::unexpected{
            fail(error_code::parse_error,
                 fmt::format("{}: vtable_size must be an integer in [{}, {}]",
                             context, k_min_contract_vtable_size,
                             k_max_contract_vtable_size))};
    }
    if (*vtable_size < static_cast<std::int64_t>(k_min_contract_vtable_size) ||
        *vtable_size > static_cast<std::int64_t>(k_max_contract_vtable_size)) {
        return std::unexpected{
            fail(error_code::invalid_argument,
                 fmt::format("{}: vtable_size {} is outside [{}, {}]", context,
                             *vtable_size, k_min_contract_vtable_size,
                             k_max_contract_vtable_size))};
    }
    definition.vtable_size = static_cast<std::uint32_t>(*vtable_size);

    const std::array<std::string_view, 3> compatible_path{"contracts", service,
                                                          "compatible"};
    definition.compatible = default_contract_compatible(definition.version);
    if (doc.contains_at(compatible_path)) {
        auto compatible{
            required_string(doc, compatible_path, context, "compatible")};
        if (!compatible) {
            return std::unexpected{compatible.error()};
        }
        auto range{core::parse_range(*compatible)};
        if (!range) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("{}: invalid compatible range '{}': {}",
                                 context, *compatible, range.error().message))};
        }
        if (!is_release_range(*range)) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("{}: compatible range '{}' must not name "
                                 "prerelease versions",
                                 context, *compatible))};
        }
        if (!core::satisfies(definition.version, *range)) {
            return std::unexpected{fail(
                error_code::invalid_argument,
                fmt::format("{}: compatible range '{}' does not include the "
                            "declared contract version {}",
                            context, *compatible, definition.version.text()))};
        }
        definition.compatible = std::move(*compatible);
    }

    const std::array<std::string_view, 3> providers_path{"contracts", service,
                                                         "trusted_providers"};
    if (doc.contains_at(providers_path)) {
        auto providers{doc.get_strings_at(providers_path)};
        if (!providers) {
            return std::unexpected{fail(
                error_code::parse_error,
                fmt::format("{}: trusted_providers must be an array of mod ids",
                            context))};
        }
        for (const auto &provider : *providers) {
            if (!is_valid_mod_id(provider)) {
                return std::unexpected{
                    fail(error_code::invalid_argument,
                         fmt::format("{}: trusted provider '{}' is not a valid "
                                     "mod id",
                                     context, provider))};
            }
            if (std::find(definition.trusted_providers.begin(),
                          definition.trusted_providers.end(),
                          provider) != definition.trusted_providers.end()) {
                return std::unexpected{fail(
                    error_code::already_exists,
                    fmt::format("{}: trusted provider '{}' is listed twice",
                                context, provider))};
            }
            definition.trusted_providers.push_back(provider);
        }
        std::sort(definition.trusted_providers.begin(),
                  definition.trusted_providers.end());
    }
    return definition;
}

[[nodiscard]] auto parse_contracts(const config::document &doc,
                                   std::vector<contract_definition> &out)
    -> status {
    constexpr std::array<std::string_view, 1> table_path{"contracts"};
    const auto kind{doc.kind_at(table_path)};
    if (kind == config::value_kind::missing) {
        return status_ok();
    }
    if (kind != config::value_kind::table) {
        return std::unexpected{
            fail(error_code::parse_error, "mod: [contracts] must be a table")};
    }
    for (const auto &service : doc.keys("contracts")) {
        auto definition{parse_contract_definition(doc, service)};
        if (!definition) {
            return std::unexpected{definition.error()};
        }
        if (std::find_if(out.begin(), out.end(),
                         [&service](const contract_definition &existing) {
                             return existing.service == service;
                         }) != out.end()) {
            return std::unexpected{fail(
                error_code::already_exists,
                fmt::format("mod: contract '{}' is declared more than once",
                            service))};
        }
        out.push_back(std::move(*definition));
    }
    std::sort(
        out.begin(), out.end(),
        [](const contract_definition &lhs, const contract_definition &rhs) {
            return lhs.service < rhs.service;
        });
    return status_ok();
}

[[nodiscard]] auto
parse_contract_requires(const config::document &doc,
                        std::vector<contract_requirement> &out) -> status {
    constexpr std::array<std::string_view, 1> table_path{"contract_requires"};
    const auto kind{doc.kind_at(table_path)};
    if (kind == config::value_kind::missing) {
        return status_ok();
    }
    if (kind != config::value_kind::table) {
        return std::unexpected{
            fail(error_code::parse_error,
                 "mod: [contract_requires] must be a table of service id = "
                 "version range")};
    }
    for (const auto &service : doc.keys("contract_requires")) {
        if (!is_custom_service_id(service)) {
            return std::unexpected{fail(
                error_code::invalid_argument,
                fmt::format("mod: [contract_requires] has an invalid custom "
                            "service id '{}' (expected namespace:name with a "
                            "namespace other than 'refrain')",
                            service))};
        }
        const std::array<std::string_view, 2> value_path{"contract_requires",
                                                         service};
        auto range_text{doc.get_string_at(value_path)};
        if (!range_text) {
            return std::unexpected{fail(
                error_code::parse_error,
                fmt::format("mod: [contract_requires] '{}' must be a SemVer "
                            "range string",
                            service))};
        }
        auto range{core::parse_range(*range_text)};
        if (!range) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("mod: [contract_requires] '{}': {}", service,
                                 range.error().message))};
        }
        if (!is_release_range(*range)) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("mod: [contract_requires] '{}' must not name "
                                 "prerelease versions",
                                 service))};
        }
        out.push_back(contract_requirement{.service = service,
                                           .version = std::move(*range_text)});
    }
    std::sort(
        out.begin(), out.end(),
        [](const contract_requirement &lhs, const contract_requirement &rhs) {
            return lhs.service < rhs.service;
        });
    return status_ok();
}

[[nodiscard]] auto parse_entry(const config::document &doc,
                               std::optional<manifest_entry_point> &out)
    -> status {
    constexpr std::array<std::string_view, 1> table_path{"entry"};
    const auto kind{doc.kind_at(table_path)};
    if (kind == config::value_kind::missing) {
        return status_ok();
    }
    if (kind != config::value_kind::table) {
        return std::unexpected{
            fail(error_code::parse_error, "mod: [entry] must be a table")};
    }

    manifest_entry_point entry{};
    const auto read_path = [&doc](std::string_view key) -> result<std::string> {
        const std::array<std::string_view, 2> path{"entry", key};
        if (!doc.contains_at(path)) {
            return std::string{};
        }
        auto value{doc.get_string_at(path)};
        if (!value) {
            return std::unexpected{
                fail(error_code::parse_error,
                     fmt::format("mod: [entry].{} must be a string", key))};
        }
        return value;
    };
    if (auto loader{read_path("loader")}; loader) {
        entry.loader = std::move(*loader);
    } else {
        return std::unexpected{loader.error()};
    }
    if (entry.loader.empty()) {
        return std::unexpected{fail(
            error_code::parse_error,
            "mod: missing required field 'entry.loader' (the loader that "
            "executes the package: native, wasm, lua, bukkit or a namespaced "
            "third-party loader id)")};
    }
    if (auto native{read_path("native")}; native) {
        entry.native = std::move(*native);
    } else {
        return std::unexpected{native.error()};
    }
    if (auto wasm{read_path("wasm")}; wasm) {
        entry.wasm = std::move(*wasm);
    } else {
        return std::unexpected{wasm.error()};
    }
    if (auto symbol{read_path("symbol")}; symbol) {
        entry.symbol = std::move(*symbol);
    } else {
        return std::unexpected{symbol.error()};
    }

    if (!is_valid_loader_id(entry.loader)) {
        return std::unexpected{fail(
            error_code::invalid_argument,
            fmt::format("mod: invalid [entry].loader '{}': loader ids are 1 to "
                        "128 lowercase letters, digits, '.', '_' or '-', and "
                        "a third-party loader id carries a namespace such as "
                        "com.example.loader",
                        entry.loader))};
    }
    if (!is_reserved_loader_id(entry.loader) &&
        entry.loader.find('.') == std::string::npos) {
        return std::unexpected{
            fail(error_code::invalid_argument,
                 fmt::format("mod: loader '{}' is not a namespaced loader id; "
                             "third-party loaders use a namespace such as "
                             "com.example.loader",
                             entry.loader))};
    }
    if (entry.loader == builtin_loader_id) {
        return std::unexpected{fail(
            error_code::invalid_argument,
            "mod: [entry].loader 'builtin' is reserved: a package without an "
            "[entry] table is loaded by the builtin loader")};
    }

    if (entry.loader == native_loader_id) {
        if (entry.native.empty()) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     "mod: the native loader requires [entry].native with the "
                     "shared library path")};
        }
        if (!entry.wasm.empty()) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     "mod: the native loader does not accept [entry].wasm; the "
                     "wasm loader owns script modules")};
        }
    } else if (entry.loader == wasm_loader_id) {
        if (entry.wasm.empty()) {
            return std::unexpected{fail(
                error_code::invalid_argument,
                "mod: the wasm loader requires [entry].wasm with the module "
                "path")};
        }
        if (!entry.native.empty()) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     "mod: the wasm loader does not accept [entry].native; the "
                     "native loader owns shared libraries")};
        }
    }

    // `symbol` is the native loader's shared entry key; no other loader owns
    // it.
    if (!entry.symbol.empty() && entry.loader != native_loader_id) {
        return std::unexpected{
            fail(error_code::invalid_argument,
                 "mod: [entry].symbol is only valid with the native loader")};
    }

    if (!entry.native.empty() && !is_safe_package_path(entry.native)) {
        return std::unexpected{fail(
            error_code::invalid_argument,
            fmt::format("mod: unsafe native entry path '{}'", entry.native))};
    }
    if (!entry.wasm.empty() && !is_safe_package_path(entry.wasm)) {
        return std::unexpected{
            fail(error_code::invalid_argument,
                 fmt::format("mod: unsafe wasm entry path '{}'", entry.wasm))};
    }

    // A first-party loader owns the shared entry keys, so a typo there is a
    // manifest bug. A third-party loader defines its own payload keys; this
    // parser only knows the shared ones, and the loader validates the rest.
    const bool third_party_loader{!is_first_party_loader_id(entry.loader)};
    constexpr std::array<std::string_view, 4> allowed{"loader", "native",
                                                      "wasm", "symbol"};
    for (const auto &key : doc.keys("entry")) {
        const auto known = std::any_of(
            allowed.begin(), allowed.end(),
            [&key](std::string_view candidate) { return candidate == key; });
        if (!known && !third_party_loader) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("mod: unknown [entry] key '{}'", key))};
        }
    }

    out = std::move(entry);
    return status_ok();
}

[[nodiscard]] auto validate_mod_root_keys(const config::document &doc,
                                          const manifest_parse_options &options)
    -> status {
    constexpr std::array<std::string_view, 9> source_tables{
        "mod",      "meta",  "requires",  "optional_requires",
        "provides", "entry", "contracts", "contract_requires",
        "submods"};
    // Package tables: only accepted when the caller (the `.rfmod`
    // container layer) opts in; their contents are that layer's business.
    constexpr std::array<std::string_view, 3> package_tables{
        "files", "packaging", "signature"};
    for (const auto &key : doc.keys("")) {
        const auto known = std::any_of(
            source_tables.begin(), source_tables.end(),
            [&key](std::string_view candidate) { return candidate == key; });
        if (known) {
            continue;
        }
        const auto package_table =
            options.allow_package_tables &&
            std::any_of(package_tables.begin(), package_tables.end(),
                        [&key](std::string_view candidate) {
                            return candidate == key;
                        });
        if (!package_table) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("mod: unknown top-level table '{}'", key))};
        }
    }
    return status_ok();
}

/// Shape check for `[mod].format_version` (`.rfmod` container version). The
/// value itself is interpreted by the container layer; the
/// kernel only rejects a wrong TOML type so a typo cannot slip through.
[[nodiscard]] auto validate_format_version(const config::document &doc)
    -> status {
    constexpr std::array<std::string_view, 2> path{"mod", "format_version"};
    const auto kind{doc.kind_at(path)};
    if (kind == config::value_kind::missing) {
        return status_ok();
    }
    if (kind != config::value_kind::integer) {
        return std::unexpected{
            fail(error_code::parse_error,
                 "mod: [mod].format_version must be an integer (container "
                 "version)")};
    }
    return status_ok();
}

[[nodiscard]] auto annotate(error original, std::string_view path) -> error {
    if (original.message.find(path) != std::string::npos) {
        return original;
    }
    original.message = std::string{path} + ": " + original.message;
    return original;
}

} // namespace

auto to_string(manifest_side side) noexcept -> std::string_view {
    switch (side) {
    case manifest_side::server:
        return "server";
    case manifest_side::client:
        return "client";
    case manifest_side::both:
        return "both";
    }
    return "both";
}

auto to_string(mod_unload_semantics semantics) noexcept -> std::string_view {
    switch (semantics) {
    case mod_unload_semantics::clean:
        return "clean";
    case mod_unload_semantics::retire:
        return "retire";
    case mod_unload_semantics::restart_required:
        return "restart_required";
    }
    return "restart_required";
}

auto parse_mod_unload_semantics(std::string_view text) noexcept
    -> std::optional<mod_unload_semantics> {
    if (text == "clean") {
        return mod_unload_semantics::clean;
    }
    if (text == "retire") {
        return mod_unload_semantics::retire;
    }
    if (text == "restart_required") {
        return mod_unload_semantics::restart_required;
    }
    return std::nullopt;
}

auto is_valid_loader_id(std::string_view id) noexcept -> bool {
    if (id.empty() || id.size() > max_mod_id_length) {
        return false;
    }
    const auto is_lower = [](char character) {
        return character >= 'a' && character <= 'z';
    };
    const auto is_digit = [](char character) {
        return character >= '0' && character <= '9';
    };
    if (!is_lower(id.front()) && !is_digit(id.front())) {
        return false;
    }
    for (const char character : id) {
        if (!is_lower(character) && !is_digit(character) && character != '.' &&
            character != '_' && character != '-') {
            return false;
        }
    }
    // No empty, `.` or `..` dot segments: an id starting or ending with a
    // dot, or containing two dots in a row, is not a namespace.
    return id.front() != '.' && id.back() != '.' &&
           id.find("..") == std::string_view::npos;
}

auto is_reserved_loader_id(std::string_view id) noexcept -> bool {
    return id == builtin_loader_id || id == native_loader_id ||
           id == wasm_loader_id || id == lua_loader_id ||
           id == bukkit_loader_id;
}

auto is_first_party_loader_id(std::string_view id) noexcept -> bool {
    constexpr std::string_view first_party_namespace{"refrain."};
    return is_reserved_loader_id(id) || id.starts_with(first_party_namespace);
}

auto parse_manifest_side(std::string_view text) noexcept
    -> std::optional<manifest_side> {
    if (text == "server") {
        return manifest_side::server;
    }
    if (text == "client") {
        return manifest_side::client;
    }
    if (text == "both") {
        return manifest_side::both;
    }
    return std::nullopt;
}

auto manifest_side_matches(manifest_side declared,
                           std::string_view host_side) noexcept -> bool {
    if (host_side.empty() || host_side == "any" || host_side == "both") {
        return true;
    }
    if (declared == manifest_side::both) {
        return true;
    }
    return to_string(declared) == host_side;
}

auto parse_manifest_common(const core::config::document &doc,
                           std::string_view section,
                           const manifest_parse_options &options)
    -> result<manifest_common> {
    const std::array<std::string_view, 1> section_path{section};
    const auto section_kind{doc.kind_at(section_path)};
    if (section_kind != config::value_kind::table) {
        return std::unexpected{fail(
            error_code::parse_error,
            fmt::format("{}: missing required [{}] table", section, section))};
    }

    manifest_common common{};

    const std::array<std::string_view, 2> id_path{section, "id"};
    auto id{
        required_string(doc, id_path, section, fmt::format("{}.id", section))};
    if (!id) {
        return std::unexpected{id.error()};
    }
    if (!is_valid_mod_id(*id)) {
        return std::unexpected{
            fail(error_code::invalid_argument,
                 fmt::format("{}: invalid {}.id '{}'", section, section, *id))};
    }
    common.id = std::move(*id);

    const std::array<std::string_view, 2> version_path{section, "version"};
    auto version{required_string(doc, version_path, section,
                                 fmt::format("{}.version", section))};
    if (!version) {
        return std::unexpected{version.error()};
    }
    if (!core::semver::parse(*version)) {
        return std::unexpected{
            fail(error_code::invalid_argument,
                 fmt::format("{}: invalid {}.version '{}' (expected SemVer "
                             "major.minor.patch)",
                             section, section, *version))};
    }
    common.version = std::move(*version);

    const std::array<std::string_view, 2> side_path{section, "side"};
    if (doc.contains_at(side_path)) {
        auto side_text{required_string(doc, side_path, section,
                                       fmt::format("{}.side", section))};
        if (!side_text) {
            return std::unexpected{side_text.error()};
        }
        const auto side{parse_manifest_side(*side_text)};
        if (!side) {
            return std::unexpected{fail(
                error_code::invalid_argument,
                fmt::format("{}: invalid side '{}' (expected server, client or "
                            "both)",
                            section, *side_text))};
        }
        common.side = *side;
    } else if (options.require_side) {
        return std::unexpected{
            fail(error_code::parse_error,
                 fmt::format("{}: missing required field '{}.side'", section,
                             section))};
    }

    const std::array<std::string_view, 2> abi_path{section, "abi"};
    auto abi{parse_abi_value(doc, abi_path, section)};
    if (!abi) {
        return std::unexpected{abi.error()};
    }
    if (options.expected_abi != 0 && *abi != options.expected_abi) {
        return std::unexpected{fail(
            error_code::version_mismatch,
            fmt::format("{}: abi {} is not supported by this runtime (requires "
                        "abi {})",
                        section, *abi, options.expected_abi))};
    }
    common.abi = *abi;

    auto meta{parse_meta(doc, section)};
    if (!meta) {
        return std::unexpected{meta.error()};
    }
    common.meta = std::move(*meta);
    if (options.require_display_name && common.meta.display_name.empty()) {
        return std::unexpected{
            fail(error_code::parse_error,
                 fmt::format("{}: [meta].display_name is required", section))};
    }
    return common;
}

auto format_manifest_common(const manifest_common &common) -> std::string {
    return fmt::format("{}@{} (side={}, abi={})", common.id, common.version,
                       to_string(common.side), common.abi);
}

/// Parse `[submods."<local-name>"]` activation descriptors. A submod id is
/// `<mod_id>:<local-name>`; a local name that already begins with `<mod_id>:`
/// is accepted verbatim. Keys are visited in sorted order so declaration
/// indices are deterministic.
[[nodiscard]] auto parse_submods(const config::document &doc,
                                 std::string_view mod_id,
                                 std::vector<montage::submod_descriptor> &out)
    -> status {
    constexpr std::array<std::string_view, 1> root_path{"submods"};
    if (doc.kind_at(root_path) == config::value_kind::missing) {
        return status_ok();
    }
    if (doc.kind_at(root_path) != config::value_kind::table) {
        return std::unexpected{
            fail(error_code::parse_error, "mod: [submods] must be a table")};
    }
    auto names{doc.keys_at(root_path)};
    if (!names) {
        return std::unexpected{std::move(names.error())};
    }
    const auto prefix{fmt::format("{}:", mod_id)};
    std::size_t declaration_index{0};
    for (const auto &name : *names) {
        const std::array<std::string_view, 2> table_path{"submods", name};
        if (doc.kind_at(table_path) != config::value_kind::table) {
            return std::unexpected{
                fail(error_code::parse_error,
                     fmt::format("mod: [submods.'{}'] must be a table", name))};
        }
        montage::submod_descriptor descriptor{};
        descriptor.mod_id = std::string{mod_id};
        descriptor.id = name.starts_with(prefix) ? name : prefix + name;
        descriptor.declaration_index = declaration_index++;

        const std::array<std::string_view, 3> schema_path{"submods", name,
                                                          "config"};
        if (doc.contains_at(schema_path)) {
            auto schema{doc.get_string_at(schema_path)};
            if (!schema) {
                return std::unexpected{std::move(schema.error())};
            }
            descriptor.config_schema = std::move(*schema);
            if (auto valid{
                    validate_config_schema_reference(descriptor.config_schema)};
                !valid) {
                return std::unexpected{
                    fail(error_code::invalid_argument,
                         fmt::format("mod: [submods.'{}'.config]: {}", name,
                                     valid.error().message))};
            }
        }
        const std::array<std::string_view, 3> provides_path{"submods", name,
                                                            "provides"};
        if (doc.contains_at(provides_path)) {
            auto provided{doc.get_strings_at(provides_path)};
            if (!provided) {
                return std::unexpected{std::move(provided.error())};
            }
            descriptor.provides = std::move(*provided);
        }
        const std::array<std::string_view, 3> requires_path{"submods", name,
                                                            "requires"};
        if (doc.contains_at(requires_path)) {
            if (doc.kind_at(requires_path) != config::value_kind::table) {
                return std::unexpected{fail(
                    error_code::parse_error,
                    fmt::format("mod: [submods.'{}'.requires] must be a table",
                                name))};
            }
            auto services{doc.keys_at(requires_path)};
            if (!services) {
                return std::unexpected{std::move(services.error())};
            }
            for (const auto &service : *services) {
                const std::array<std::string_view, 4> service_path{
                    "submods", name, "requires", service};
                if (doc.kind_at(service_path) != config::value_kind::table) {
                    return std::unexpected{fail(
                        error_code::parse_error,
                        fmt::format("mod: [submods.'{}.requires.{}'] must be a "
                                    "table",
                                    name, service))};
                }
                montage::service_requirement requirement{.service = service};
                const std::array<std::string_view, 5> version_path{
                    "submods", name, "requires", service, "version"};
                if (doc.contains_at(version_path)) {
                    auto version{doc.get_string_at(version_path)};
                    if (!version) {
                        return std::unexpected{std::move(version.error())};
                    }
                    requirement.version_range = std::move(*version);
                }
                const std::array<std::string_view, 5> mode_path{
                    "submods", name, "requires", service, "mode"};
                if (doc.contains_at(mode_path)) {
                    auto mode_text{doc.get_string_at(mode_path)};
                    if (!mode_text) {
                        return std::unexpected{std::move(mode_text.error())};
                    }
                    auto mode{montage::parse_composition_mode(*mode_text)};
                    if (!mode) {
                        return std::unexpected{std::move(mode.error())};
                    }
                    requirement.mode = *mode;
                }
                const std::array<std::string_view, 5> instance_path{
                    "submods", name, "requires", service, "instance"};
                if (doc.contains_at(instance_path)) {
                    auto instance{doc.get_string_at(instance_path)};
                    if (!instance) {
                        return std::unexpected{std::move(instance.error())};
                    }
                    requirement.instance = std::move(*instance);
                }
                const std::array<std::string_view, 5> optional_path{
                    "submods", name, "requires", service, "optional"};
                if (doc.contains_at(optional_path)) {
                    auto optional{doc.get_bool_at(optional_path)};
                    if (!optional) {
                        return std::unexpected{std::move(optional.error())};
                    }
                    requirement.optional = *optional;
                }
                descriptor.required.push_back(std::move(requirement));
            }
        }
        if (auto checked{montage::validate_submod_descriptor(descriptor)};
            !checked) {
            return std::unexpected{std::move(checked.error())};
        }
        const auto duplicate{
            std::find_if(out.begin(), out.end(),
                         [&](const montage::submod_descriptor &other) {
                             return other.id == descriptor.id;
                         })};
        if (duplicate != out.end()) {
            return std::unexpected{fail(
                error_code::already_exists,
                fmt::format("mod: duplicate submod id '{}'", descriptor.id))};
        }
        out.push_back(std::move(descriptor));
    }
    return status_ok();
}

auto parse_mod_manifest(const core::config::document &doc,
                        const manifest_parse_options &options)
    -> result<mod_manifest> {
    if (auto root_check{validate_mod_root_keys(doc, options)}; !root_check) {
        return std::unexpected{root_check.error()};
    }

    // The shared common parser also serves gamepack manifests, whose section
    // carries loader keys (auto_scan/mods_dir); a mod manifest has the fixed
    // identity quartet, so reject typos here instead of silently ignoring them.
    // `format_version` is the optional container version.
    constexpr std::array<std::string_view, 7> mod_section_keys{
        "id",       "version",          "side", "abi", "format_version",
        "host_api", "host_capabilities"};
    for (const auto &key : doc.keys("mod")) {
        const auto known = std::any_of(
            mod_section_keys.begin(), mod_section_keys.end(),
            [&key](std::string_view candidate) { return candidate == key; });
        if (!known) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("mod: unknown [mod] key '{}'", key))};
        }
    }
    if (auto version{validate_format_version(doc)}; !version) {
        return std::unexpected{version.error()};
    }

    auto common{parse_manifest_common(doc, "mod", options)};
    if (!common) {
        return std::unexpected{common.error()};
    }
    mod_manifest manifest{};
    manifest.common = std::move(*common);

    if (auto required{
            parse_requirement_table(doc, "requires", "mod", manifest.required)};
        !required) {
        return std::unexpected{required.error()};
    }
    if (auto optional{parse_requirement_table(doc, "optional_requires", "mod",
                                              manifest.optional)};
        !optional) {
        return std::unexpected{optional.error()};
    }
    if (auto provides{parse_provides(doc, "mod", manifest.provides)};
        !provides) {
        return std::unexpected{provides.error()};
    }
    if (auto contracts{parse_contracts(doc, manifest.contracts)}; !contracts) {
        return std::unexpected{contracts.error()};
    }
    if (auto contract_requires{
            parse_contract_requires(doc, manifest.contract_requires)};
        !contract_requires) {
        return std::unexpected{contract_requires.error()};
    }
    for (const auto &definition : manifest.contracts) {
        const auto required{std::find_if(
            manifest.contract_requires.begin(),
            manifest.contract_requires.end(),
            [&definition](const contract_requirement &requirement) {
                return requirement.service == definition.service;
            })};
        if (required != manifest.contract_requires.end()) {
            return std::unexpected{fail(
                error_code::invalid_argument,
                fmt::format("mod: contract '{}' is both declared in "
                            "[contracts] and required in [contract_requires]",
                            definition.service))};
        }
    }
    if (auto entry{parse_entry(doc, manifest.entry)}; !entry) {
        return std::unexpected{entry.error()};
    }
    if (auto submods{parse_submods(doc, manifest.common.id, manifest.submods)};
        !submods) {
        return std::unexpected{std::move(submods.error())};
    }

    // Effective loader: an internal package has no entry table and is loaded
    // by the builtin loader; an external package declares its loader in
    // `[entry].loader`, which `parse_entry` has already required.
    if (!manifest.entry.has_value()) {
        manifest.loader = std::string{builtin_loader_id};
    } else {
        manifest.loader = manifest.entry->loader;
    }

    const std::array<std::string_view, 2> host_api_path{"mod", "host_api"};
    if (doc.contains_at(host_api_path)) {
        auto host_api{
            required_string(doc, host_api_path, "mod", "mod.host_api")};
        if (!host_api) {
            return std::unexpected{host_api.error()};
        }
        if (!core::semver::parse(*host_api)) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("mod: invalid host_api '{}' (expected SemVer "
                                 "major.minor.patch)",
                                 *host_api))};
        }
        manifest.host_api = std::move(*host_api);
    }

    const std::array<std::string_view, 2> host_caps_path{"mod",
                                                         "host_capabilities"};
    if (doc.contains_at(host_caps_path)) {
        auto capabilities{doc.get_strings_at(host_caps_path)};
        if (!capabilities) {
            return std::unexpected{fail(
                error_code::parse_error,
                "mod: [mod].host_capabilities must be an array of strings")};
        }
        std::set<std::string> seen;
        for (auto &capability : *capabilities) {
            if (capability.empty() ||
                !std::ranges::all_of(capability, [](char value) {
                    return (value >= 'a' && value <= 'z') ||
                           (value >= '0' && value <= '9') || value == '.' ||
                           value == '_' || value == '-';
                })) {
                return std::unexpected{
                    fail(error_code::invalid_argument,
                         fmt::format("mod: invalid host capability '{}'",
                                     capability))};
            }
            if (!seen.insert(capability).second) {
                return std::unexpected{fail(
                    error_code::already_exists,
                    fmt::format("mod: host capability '{}' is listed twice",
                                capability))};
            }
        }
        std::sort(capabilities->begin(), capabilities->end());
        manifest.host_capabilities = std::move(*capabilities);
    }

    // Self-dependency and hard/optional overlap are manifest bugs, not
    // resolution failures: reject them at parse time.
    for (const auto &requirement : manifest.required) {
        if (requirement.id == manifest.common.id) {
            return std::unexpected{fail(
                error_code::invalid_argument,
                fmt::format("mod: '{}' requires itself", manifest.common.id))};
        }
        const auto clash =
            std::find_if(manifest.optional.begin(), manifest.optional.end(),
                         [&requirement](const mod_requirement &optional) {
                             return optional.id == requirement.id;
                         });
        if (clash != manifest.optional.end()) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("mod: '{}' is listed in both [requires] and "
                                 "[optional_requires]",
                                 requirement.id))};
        }
    }
    for (const auto &requirement : manifest.optional) {
        if (requirement.id == manifest.common.id) {
            return std::unexpected{
                fail(error_code::invalid_argument,
                     fmt::format("mod: '{}' optionally requires itself",
                                 manifest.common.id))};
        }
    }

    // Deterministic output order regardless of TOML table iteration order.
    const auto by_id = [](const mod_requirement &lhs,
                          const mod_requirement &rhs) {
        return lhs.id < rhs.id;
    };
    std::sort(manifest.required.begin(), manifest.required.end(), by_id);
    std::sort(manifest.optional.begin(), manifest.optional.end(), by_id);
    std::sort(manifest.provides.begin(), manifest.provides.end());
    return manifest;
}

auto load_mod_manifest(std::string_view path) -> result<mod_manifest> {
    auto doc{config::document::parse_file(path)};
    if (!doc) {
        return std::unexpected{annotate(std::move(doc.error()), path)};
    }
    auto manifest{parse_mod_manifest(*doc)};
    if (!manifest) {
        return std::unexpected{annotate(std::move(manifest.error()), path)};
    }
    return manifest;
}

auto format_mod_manifest(const mod_manifest &manifest) -> std::string {
    auto out{fmt::format("mod {}@{} (side={}, abi={}{})\n", manifest.common.id,
                         manifest.common.version,
                         to_string(manifest.common.side), manifest.common.abi,
                         manifest.is_external() ? ", external" : ", internal")};
    if (!manifest.common.meta.display_name.empty()) {
        out += fmt::format("display name: {}\n",
                           manifest.common.meta.display_name);
    }
    if (!manifest.provides.empty()) {
        out += "provides:";
        for (const auto &service : manifest.provides) {
            out += fmt::format(" {}", service);
        }
        out += '\n';
    }
    if (!manifest.required.empty()) {
        out += "requires:";
        for (const auto &requirement : manifest.required) {
            out += fmt::format(" {}", requirement.text());
        }
        out += '\n';
    }
    if (!manifest.optional.empty()) {
        out += "optional:";
        for (const auto &requirement : manifest.optional) {
            out += fmt::format(" {}", requirement.text());
        }
        out += '\n';
    }
    if (!manifest.contracts.empty()) {
        out += "contracts:";
        for (const auto &contract : manifest.contracts) {
            out += fmt::format(" {}@{} vtable {} compatible {}",
                               contract.service, contract.version.text(),
                               contract.vtable_size, contract.compatible);
            if (!contract.trusted_providers.empty()) {
                out += " trusted";
                for (const auto &provider : contract.trusted_providers) {
                    out += fmt::format(" {}", provider);
                }
            }
        }
        out += '\n';
    }
    if (!manifest.contract_requires.empty()) {
        out += "contract requires:";
        for (const auto &requirement : manifest.contract_requires) {
            out +=
                fmt::format(" {}@{}", requirement.service, requirement.version);
        }
        out += '\n';
    }
    if (manifest.entry) {
        // The loader is what the package names; the payload path is the
        // loader's own member and is shown when this parser knows it.
        const std::string &payload{!manifest.entry->native.empty()
                                       ? manifest.entry->native
                                       : manifest.entry->wasm};
        out += fmt::format("entry: {}{}{}\n", manifest.entry->loader,
                           payload.empty() ? "" : " ", payload);
    }
    return out;
}

} // namespace refrain::mod
