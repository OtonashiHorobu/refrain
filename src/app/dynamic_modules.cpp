// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/app/dynamic_modules.hpp>

#include <refrain/core/semver.hpp>
#include <refrain/core/version.hpp>
#include <refrain/mod/mod_ref.hpp>
#include <refrain/platform/process.hpp>

#include <fmt/format.h>

#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::app {

namespace fs = std::filesystem;
namespace mod = refrain::mod;

namespace {

/// Process-lifetime state of the loaded modules. They are never unloaded: the
/// code is part of the binary's composition and stays valid for the same
/// reason linked-in static mod code does.
struct dynamic_module_state {
    std::mutex mutex{};
    bool registered{false};
    std::vector<std::unique_ptr<loaded_dynamic_module>> modules{};
};

[[nodiscard]] auto state() -> dynamic_module_state & {
    static dynamic_module_state instance{};
    return instance;
}

} // namespace

auto dynamic_module_directory() -> result<std::string> {
    auto executable{refrain::platform::executable_path()};
    if (!executable) {
        return std::unexpected{std::move(executable.error())};
    }
    const fs::path directory{fs::path{*executable}.parent_path() / "modules"};
    return directory.string();
}

auto load_dynamic_module(std::string_view path)
    -> result<loaded_dynamic_module> {
    auto library{refrain::platform::dynamic_library::load(path)};
    if (!library) {
        return std::unexpected{
            make_error(error_code::mod_error,
                       fmt::format("failed to load dynamic mod module '{}': {}",
                                   path, library.error().message))};
    }
    auto entry{library->symbol_as<mod::dynamic_module_entry_fn>(
        mod::dynamic_module_entry_symbol)};
    if (!entry) {
        return std::unexpected{make_error(
            error_code::mod_error,
            fmt::format("dynamic mod module '{}' does not export '{}'", path,
                        mod::dynamic_module_entry_symbol))};
    }
    const mod::dynamic_module_descriptor *descriptor{};
    try {
        descriptor = (*entry)();
    } catch (...) {
        return std::unexpected{make_error(
            error_code::mod_error,
            fmt::format("dynamic module '{}' descriptor entry threw", path))};
    }
    if (!descriptor || descriptor->struct_size < sizeof(*descriptor) ||
        descriptor->abi == 0 || !descriptor->factory ||
        descriptor->id.len > mod::max_mod_id_length ||
        descriptor->version.len > core::semver_detail::k_max_text_length) {
        return std::unexpected{make_error(
            error_code::mod_error,
            fmt::format("invalid dynamic module descriptor in '{}'", path))};
    }
    const auto id{contracts::as_string_view(descriptor->id)};
    const auto version_text{contracts::as_string_view(descriptor->version)};
    if (!mod::is_valid_mod_id(id) || !core::semver::parse(version_text)) {
        return std::unexpected{make_error(
            error_code::mod_error,
            fmt::format("invalid dynamic module id or version in '{}'", path))};
    }
    loaded_dynamic_module loaded{};
    loaded.id = id;
    loaded.path = path;
    loaded.descriptor = {.id = id,
                         .version = version_text,
                         .abi = descriptor->abi,
                         .native_entry = descriptor->factory};
    loaded.library.emplace(std::move(*library));
    return loaded;
}

auto load_dynamic_module_list(
    mod::static_mod_registry &registry,
    std::span<const version::dynamic_module_record> records,
    std::string_view directory, const dynamic_module_loader &load,
    loaded_dynamic_modules &loaded) -> status {
    loaded.clear();
    if (!load) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "no dynamic module loader")};
    }
    if (registry.is_frozen()) {
        return std::unexpected{make_error(
            error_code::permission_denied,
            fmt::format("cannot register dynamic modules for profile '{}' "
                        "after the static mod registry was frozen",
                        version::mod_profile))};
    }
    // Phase one: open, validate and duplicate-check every module without
    // touching the registry. A failure here closes the modules that were
    // opened, and no factory has been registered, so no entry can point into
    // an unmapped library.
    std::set<std::string, std::less<>> ids{};
    loaded.reserve(records.size());
    for (const auto &record : records) {
        const fs::path path{fs::path{directory} / record.filename};
        auto module{load(path.string())};
        if (!module) {
            loaded.clear();
            return std::unexpected{std::move(module.error())};
        }
        if (!module->valid() || module->descriptor.factory ||
            module->descriptor.id != record.id || module->id != record.id) {
            const auto declared{module->id};
            loaded.clear();
            return std::unexpected{make_error(
                error_code::mod_error,
                fmt::format("dynamic module '{}' declares mod '{}' but the "
                            "build profile '{}' expects '{}'",
                            path.string(), declared, version::mod_profile,
                            record.id))};
        }
        if (!ids.insert(module->id).second ||
            registry.find(module->id) != nullptr) {
            const auto duplicate{module->id};
            loaded.clear();
            return std::unexpected{make_error(
                error_code::already_exists,
                fmt::format("dynamic mod '{}' is registered more than once",
                            duplicate))};
        }
        loaded.push_back(
            std::make_unique<loaded_dynamic_module>(std::move(*module)));
    }
    // Phase two: every module is loaded and every id is unique, so the
    // complete set is registered. A failure here is an internal invariant
    // violation; the caller keeps `loaded` mapped instead of unloading a
    // library an entry may already name.
    for (const auto &module : loaded) {
        auto added{registry.add(module->descriptor)};
        if (!added) {
            return std::unexpected{std::move(added.error())};
        }
    }
    return status_ok();
}

auto register_dynamic_modules() -> status {
    auto &shared{state()};
    const std::lock_guard lock{shared.mutex};
    if (shared.registered) {
        return status_ok();
    }
    if (version::dynamic_modules().empty()) {
        shared.registered = true;
        return status_ok();
    }
    auto directory{dynamic_module_directory()};
    if (!directory) {
        return std::unexpected{std::move(directory.error())};
    }
    auto &registry{mod::static_mod_registry::global()};
    loaded_dynamic_modules loaded{};
    auto registered{
        load_dynamic_module_list(registry, version::dynamic_modules(),
                                 *directory, &load_dynamic_module, loaded)};
    if (!registered) {
        // Keep anything phase two managed to register mapped: unloading it
        // would leave the registry holding a factory pointer into a closed
        // library, which is worse than an incomplete registration.
        shared.modules = std::move(loaded);
        return registered;
    }
    shared.modules = std::move(loaded);
    shared.registered = true;
    return status_ok();
}

} // namespace refrain::app
