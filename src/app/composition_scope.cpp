// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/app/composition_scope.hpp>

#include <refrain/metadata.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace refrain::app {

scoped_composition::scoped_composition(montage::scope &scope)
    : scope_{&scope}, activations_{scope} {}

auto scoped_composition::domain() const noexcept -> montage::scope_domain {
    return scope_->domain();
}

auto scoped_composition::scope() noexcept -> montage::scope & {
    return *scope_;
}

auto scoped_composition::mount_submod(montage::submod_descriptor descriptor,
                                      std::string_view config) -> status {
    if (overlay_.has_value() && !overlay_->enabled(descriptor.id, true)) {
        return status_ok();
    }
    std::string effective{config};
    if (overlay_.has_value()) {
        if (const auto configured{overlay_->config(descriptor.id)};
            configured.has_value()) {
            effective = std::string{*configured};
        }
    }
    auto registered{
        activations_.register_submod(std::move(descriptor), effective)};
    if (!registered) {
        return std::unexpected{std::move(registered.error())};
    }
    return status_ok();
}

auto scoped_composition::activate() -> status {
    return activations_.activate();
}

auto scoped_composition::activate_pending() -> status {
    return activations_.activate_pending();
}

auto scoped_composition::commit_epoch(std::uint64_t epoch)
    -> montage::epoch_report {
    return activations_.commit_epoch(epoch);
}

auto scoped_composition::retry_quarantined() -> status {
    return activations_.retry_quarantined();
}

auto scoped_composition::snapshot() const -> std::string {
    return activations_.order_snapshot();
}

auto composition_scope::generated_contract_catalog()
    -> montage::contract_catalog {
    montage::contract_catalog catalog{};
    for (const auto &entry : metadata::contracts) {
        auto kind{montage::contract_scope::global};
        if (const auto parsed{montage::parse_contract_scope(entry.scope)};
            parsed.has_value()) {
            kind = *parsed;
        }
        catalog.add(montage::contract_rule{
            .service = std::string{entry.id},
            .kind = kind,
            .isolatable = entry.isolatable,
        });
    }
    return catalog;
}

composition_scope::composition_scope(
    const refrain::kernel::service_registry &registry, montage::affinity aff,
    const montage::contract_catalog *contracts)
    : contracts_{contracts != nullptr ? *contracts
                                      : generated_contract_catalog()},
      root_{registry, aff, &contracts_}, activations_{root_} {}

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
    return mount_one(descriptor);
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
        if (auto mounted{mount_one(descriptor)}; !mounted) {
            return mounted;
        }
    }
    return status_ok();
}

auto composition_scope::mount_submods(
    std::span<const montage::submod_descriptor> descriptors) -> status {
    for (const auto &descriptor : descriptors) {
        if (auto mounted{mount_one(descriptor)}; !mounted) {
            return mounted;
        }
    }
    return status_ok();
}

auto composition_scope::mount_one(const montage::submod_descriptor &descriptor)
    -> status {
    if (overlay_.has_value() && !overlay_->enabled(descriptor.id, true)) {
        return status_ok();
    }
    std::string config{};
    if (overlay_.has_value()) {
        if (const auto configured{overlay_->config(descriptor.id)};
            configured.has_value()) {
            config = std::string{*configured};
        }
    }
    auto registered{activations_.register_submod(descriptor, config)};
    if (!registered) {
        return std::unexpected{std::move(registered.error())};
    }
    return status_ok();
}

auto composition_scope::world_scope(
    std::string_view name, std::optional<montage::affinity> override_affinity)
    -> result<scoped_composition *> {
    auto created{root_.world(name, override_affinity)};
    if (!created) {
        return std::unexpected{std::move(created.error())};
    }
    worlds_.emplace_back(new scoped_composition(**created));
    return worlds_.back().get();
}

auto composition_scope::session_scope(
    std::string_view name, std::optional<montage::affinity> override_affinity)
    -> result<scoped_composition *> {
    auto created{root_.session(name, override_affinity)};
    if (!created) {
        return std::unexpected{std::move(created.error())};
    }
    sessions_.emplace_back(new scoped_composition(**created));
    return sessions_.back().get();
}

auto composition_scope::find_world(std::string_view name) const noexcept
    -> const scoped_composition * {
    for (const auto &world : worlds_) {
        if (world->scope().name() == name) {
            return world.get();
        }
    }
    return nullptr;
}

auto composition_scope::find_session(std::string_view name) const noexcept
    -> const scoped_composition * {
    for (const auto &session : sessions_) {
        if (session->scope().name() == name) {
            return session.get();
        }
    }
    return nullptr;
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
