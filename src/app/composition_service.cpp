// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/app/composition.hpp>

#include <refrain/app/dynamic_modules.hpp>
#include <refrain/core/io.hpp>
#include <refrain/data/path.hpp>
#include <refrain/host/core_api.hpp>
#include <refrain/mod/loader.hpp>
#include <refrain/script/loaders.hpp>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace refrain::app {

auto builtin_server_submod_descriptors()
    -> std::span<const montage::submod_descriptor> {
    static const std::array<montage::submod_descriptor, 7> descriptors{{
        {.id = "refrain.server.vanilla:console",
         .mod_id = "refrain.server.vanilla",
         .config_schema = "schema/server/submods.rsc#refrain::server::submods::"
                          "console_config"},
        {.id = "refrain.server.vanilla:session",
         .mod_id = "refrain.server.vanilla",
         .config_schema = "schema/server/submods.rsc#refrain::server::submods::"
                          "session_config"},
        {.id = "refrain.server.vanilla:status",
         .mod_id = "refrain.server.vanilla",
         .config_schema = "schema/server/submods.rsc#refrain::server::submods::"
                          "status_config"},
        {.id = "refrain.server.vanilla:tab",
         .mod_id = "refrain.server.vanilla",
         .config_schema = "schema/server/submods.rsc#refrain::server::submods::"
                          "tab_config"},
        {.id = "refrain.server.vanilla:broadcast",
         .mod_id = "refrain.server.vanilla",
         .config_schema = "schema/server/submods.rsc#refrain::server::submods::"
                          "broadcast_config"},
        {.id = "refrain.server.vanilla:chunks",
         .mod_id = "refrain.server.vanilla",
         .config_schema = "schema/server/submods.rsc#refrain::server::submods::"
                          "chunks_config"},
        {.id = "refrain.server.vanilla:commands",
         .mod_id = "refrain.server.vanilla",
         .config_schema = "schema/server/submods.rsc#refrain::server::submods::"
                          "commands_config"},
    }};
    return descriptors;
}

auto resolve_server_mods(const mod::gamepack_spec &spec,
                         const server_mods_options &options)
    -> result<mod::composition> {
    auto composition{mod::resolve_installed_composition(
        spec, options.installed_stores,
        mod::composition_load_options{.builtin_image = options.builtin_image,
                                      .required_services =
                                          options.required_services,
                                      .discovery = options.discovery,
                                      .auto_scan = options.auto_scan})};
    if (!composition) {
        return composition;
    }
    constexpr std::array<std::pair<mod::config_layer_kind, std::string_view>, 4>
        layer_files{{
            {mod::config_layer_kind::distribution, "mods.distribution.toml"},
            {mod::config_layer_kind::server, "mods.server.toml"},
            {mod::config_layer_kind::world, "mods.world.toml"},
            {mod::config_layer_kind::user, "mods.user.toml"},
        }};
    std::vector<mod::config_layer> layers{};
    if (!options.config_dir.empty()) {
        for (const auto &[kind, filename] : layer_files) {
            const auto path{data::join_path(options.config_dir, filename)};
            if (!core::io::exists(path)) {
                continue;
            }
            auto layer{mod::load_config_layer_file(kind, path)};
            if (!layer) {
                return std::unexpected{std::move(layer.error())};
            }
            layers.push_back(std::move(*layer));
        }
    }
    if (layers.empty()) {
        return composition;
    }
    std::vector<montage::submod_descriptor> descriptors{};
    for (const auto &builtin : builtin_server_submod_descriptors()) {
        descriptors.push_back(builtin);
    }
    for (const auto &candidate : composition->load_order) {
        if (!candidate.is_external()) {
            continue;
        }
        if (!candidate.submods.empty()) {
            for (const auto &descriptor : candidate.submods) {
                descriptors.push_back(descriptor);
            }
            continue;
        }
        descriptors.push_back(montage::submod_descriptor{
            .id = candidate.id, .mod_id = candidate.id});
    }
    auto overlay{mod::config_overlay::build(layers, descriptors)};
    if (!overlay) {
        return std::unexpected{std::move(overlay.error())};
    }
    composition->overlay_digest = overlay->digest();
    composition->overlay = std::move(*overlay);
    return composition;
}

auto register_script_loaders(mod::host &host) -> status {
    const auto register_one{
        [&host](std::string_view loader_id,
                const script::mod_loader_provider &provider) -> result<bool> {
            if (host.find_loader(loader_id) != nullptr) {
                return false;
            }
            auto registered{host.register_mod_loader(
                loader_id, mod::provider_api{.vtable = provider.vtable,
                                             .self = provider.self,
                                             .abi_major = provider.abi_major})};
            if (!registered) {
                auto failure{std::move(registered.error())};
                failure.message =
                    fmt::format("cannot register the '{}' mod loader: {}",
                                loader_id, failure.message);
                return std::unexpected{std::move(failure)};
            }
            return true;
        }};
    auto wasm_registered{register_one(
        mod::wasm_loader_id, script::wasm::default_mod_loader_provider())};
    if (!wasm_registered) {
        return std::unexpected{std::move(wasm_registered.error())};
    }
    if (auto lua_registered{register_one(
            mod::lua_loader_id, script::lua::default_mod_loader_provider())};
        !lua_registered) {
        return std::unexpected{std::move(lua_registered.error())};
    }
    // The script host dispatches callbacks into the guests of the wasm loader
    // this bootstrap registered. An embedder that installed its own wasm
    // loader owns the matching script host, because instance handles are
    // loader-owned.
    if (*wasm_registered) {
        if (auto registered{script::register_script_host(
                host, script::wasm::default_script_host_provider())};
            !registered) {
            auto failure{std::move(registered.error())};
            failure.message =
                fmt::format("cannot register the script callback host: {}",
                            failure.message);
            return std::unexpected{std::move(failure)};
        }
    }
    return status_ok();
}

auto activate_server_mods(mod::host &host, const mod::composition &composition,
                          std::span<const std::byte> image) -> status {
    // The script loaders are host bootstrap code: they must be active before
    // any manifest naming one is dispatched.
    if (auto registered{register_script_loaders(host)}; !registered) {
        return registered;
    }
    // Mods the build profile selected as dynamic are not linked in: load their
    // modules and register the factories before the composition loader asks the
    // static registry for each mod. Idempotent, so repeated activations (tests,
    // tooling) stay correct.
    if (auto registered{register_dynamic_modules()}; !registered) {
        return registered;
    }
    mod::composition effective{composition};
    if (composition.overlay.has_value()) {
        const auto &overlay{*composition.overlay};
        // A disabled default external submod is the mod's only activation
        // unit, and a mod whose manifest submods are all disabled has no
        // remaining activation; skip loading either so its provider slots
        // never become active.
        std::erase_if(
            effective.load_order, [&overlay](const mod::candidate &entry) {
                if (!entry.is_external()) {
                    return false;
                }
                if (entry.submods.empty()) {
                    return !overlay.enabled(entry.id, true);
                }
                return std::ranges::all_of(
                    entry.submods,
                    [&overlay](const montage::submod_descriptor &submod) {
                        return !overlay.enabled(submod.id, true);
                    });
            });
        if (auto applied{
                host.apply_config_overlay(overlay, composition.overlay_digest)};
            !applied) {
            return applied;
        }
        // Publish effective submod overlay configuration before host load so a
        // non-native loader reading its namespace during load observes the
        // overlay values. Native submods publish their namespace inside the
        // host-owned activation effect so stopping the activation clears it.
        // Track every early publication so load failure rolls it back and host
        // destruction cleans up any namespace that never reaches a composition
        // activation disposer.
        std::vector<std::string> published{};
        auto publish_all = [&]() -> status {
            for (const auto &entry : effective.load_order) {
                if (!entry.is_external() ||
                    (entry.entry.has_value() &&
                     entry.entry->loader == mod::native_loader_id)) {
                    continue;
                }
                for (const auto &submod : entry.submods) {
                    auto namespace_name{mod::publish_external_submod_config(
                        host.config(), entry.id, submod, overlay)};
                    if (!namespace_name) {
                        return std::unexpected{
                            std::move(namespace_name.error())};
                    }
                    if (!namespace_name->empty()) {
                        host.track_submod_config(*namespace_name);
                        published.push_back(*namespace_name);
                    }
                }
            }
            return status_ok();
        };
        const auto rollback = [&]() {
            for (const auto &name : published) {
                host.clear_submod_config(name);
            }
        };
        if (auto prepared{publish_all()}; !prepared) {
            rollback();
            return prepared;
        }
        auto loaded{host.load(effective, image)};
        if (!loaded) {
            rollback();
        }
        return loaded;
    }
    return host.load(effective, image);
}

auto load_server_mods(const mod::gamepack_spec &spec,
                      const server_mods_options &options)
    -> result<std::unique_ptr<server_mods>> {
    auto loaded{std::make_unique<server_mods>()};
    auto composition{resolve_server_mods(spec, options)};
    if (!composition) {
        return std::unexpected{std::move(composition.error())};
    }
    loaded->composition = std::move(*composition);
    loaded->context = std::make_unique<host_context>(loaded->host);
    const auto &table{refrain::host::core_vtable()};
    if (auto registered{loaded->host.register_sealed_provider(
            REFRAIN_HOST_CORE_SERVICE_ID,
            {.vtable = &table,
             .self =
                 static_cast<refrain::host::context *>(loaded->context.get()),
             .abi_major = table.abi_major},
            fmt::format("{}.{}.{}", table.abi_major, table.abi_minor,
                        table.abi_patch))};
        !registered) {
        return std::unexpected{std::move(registered.error())};
    }
    if (auto activated{activate_server_mods(loaded->host, loaded->composition,
                                            options.builtin_image)};
        !activated) {
        return std::unexpected{std::move(activated.error())};
    }
    return loaded;
}

} // namespace refrain::app
