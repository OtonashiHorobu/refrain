// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/app/composition_scope.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace refrain::app {

composition_scope::composition_scope(
    const refrain::kernel::service_registry &registry, montage::affinity aff)
    : root_{registry, aff}, activations_{root_} {}

auto composition_scope::mount_builtin(
    std::string_view id, std::string_view mod_id,
    montage::submod_descriptor::apply_fn apply) -> status {
    montage::submod_descriptor descriptor{
        .id = std::string{id},
        .mod_id = std::string{mod_id},
        .apply = std::move(apply),
    };
    return mount_builtin(std::move(descriptor));
}

auto composition_scope::mount_builtin(montage::submod_descriptor descriptor)
    -> status {
    auto registered{activations_.register_submod(std::move(descriptor))};
    if (!registered) {
        return std::unexpected{std::move(registered.error())};
    }
    return status_ok();
}

auto composition_scope::mount_external_mods(
    std::span<const mod::loaded_mod> mods) -> status {
    for (const auto &mod : mods) {
        if (!mod.external) {
            continue;
        }
        montage::submod_descriptor descriptor{
            .id = mod.id,
            .mod_id = mod.id,
        };
        std::set<std::string> services{};
        for (const auto &slot : mod.provided_slots) {
            services.insert(slot.service);
        }
        descriptor.provides.assign(services.begin(), services.end());
        descriptor.apply = [](montage::scope &, std::string_view) -> status {
            // The loader already activated the mod's provider slots; the
            // activation owns the reversible registration frame around them.
            return status_ok();
        };
        auto registered{activations_.register_submod(std::move(descriptor))};
        if (!registered) {
            return std::unexpected{registered.error()};
        }
    }
    return status_ok();
}

auto composition_scope::mount_submods(
    std::span<const montage::submod_descriptor> descriptors) -> status {
    for (const auto &descriptor : descriptors) {
        auto registered{activations_.register_submod(descriptor)};
        if (!registered) {
            return std::unexpected{std::move(registered.error())};
        }
    }
    return status_ok();
}

auto composition_scope::activate() -> status { return activations_.activate(); }

auto composition_scope::commit_epoch(std::uint64_t epoch)
    -> montage::epoch_report {
    return activations_.commit_epoch(epoch);
}

auto composition_scope::retry_quarantined() -> status {
    return activations_.retry_quarantined();
}

auto composition_scope::snapshot() const -> std::string {
    return activations_.order_snapshot();
}

} // namespace refrain::app
