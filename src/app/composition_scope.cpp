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

/// Host config namespace for one external mod's manifest submod:
/// `mod/<mod_id>/submod/<local>`, keeping the existing `mod/<mod_id>` file
/// namespace untouched.
[[nodiscard]] auto external_submod_config_namespace(std::string_view mod_id,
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
                                    const mod::config_overlay &overlay)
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

scoped_composition::scoped_composition(std::shared_ptr<montage::scope> scope)
    : scope_{std::move(scope)}, activations_{*scope_} {}

scoped_composition::~scoped_composition() { (void)teardown_for_destruction(); }

auto scoped_composition::teardown() -> status { return teardown_once(true); }

auto scoped_composition::teardown_for_destruction() -> status {
    return teardown_once(false);
}

auto scoped_composition::teardown_once(bool require_affinity) -> status {
    if (require_affinity) {
        if (auto checked{scope_->check_affinity()}; !checked) {
            return checked;
        }
    }
    std::unique_lock lock{lifecycle_mutex_};
    if (teardown_active_) {
        if (teardown_thread_ == std::this_thread::get_id()) {
            // A disposer re-entered teardown on the teardown thread; the
            // outer teardown already owns the unwinding sequence.
            return status_ok();
        }
        teardown_cv_.wait(lock, [&] { return !teardown_active_; });
    }
    if (teardown_done_) {
        return status_ok();
    }
    teardown_active_ = true;
    teardown_thread_ = std::this_thread::get_id();
    lock.unlock();

    // Callbacks run outside the mutex so a disposer can re-enter the scope.
    auto stopped{activations_.stop_all(require_affinity)};
    auto tasks{scope_->stop_tasks()};
    auto unwound{scope_->unwind_all(require_affinity)};

    lock.lock();
    teardown_active_ = false;
    teardown_thread_ = {};
    teardown_done_ = true;
    lock.unlock();
    teardown_cv_.notify_all();
    if (!stopped.ok()) {
        return stopped.result();
    }
    if (!tasks.drained) {
        if (tasks.failure.has_value()) {
            return std::unexpected{*tasks.failure};
        }
        return std::unexpected{make_error(
            error_code::timeout,
            "scope: async task group did not drain within the grace window")};
    }
    return unwound.result();
}

auto scoped_composition::domain() const noexcept -> montage::scope_domain {
    return scope_->domain();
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
    const montage::contract_catalog *contracts,
    refrain::core::config::store *config_store)
    : contracts_{contracts != nullptr
                     ? std::make_shared<montage::contract_catalog>(*contracts)
                     : std::make_shared<montage::contract_catalog>(
                           generated_contract_catalog())},
      root_{registry, aff, contracts_}, activations_{root_},
      config_store_{config_store} {}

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
        if (!mod.submods.empty()) {
            for (auto descriptor : mod.submods) {
                if (descriptor.mod_id.empty()) {
                    descriptor.mod_id = mod.id;
                }
                if (!descriptor.apply) {
                    auto namespace_name{external_submod_config_namespace(
                        mod.id, descriptor.id)};
                    if (!namespace_name) {
                        return std::unexpected{
                            std::move(namespace_name.error())};
                    }
                    auto *store{config_store_};
                    const auto submod_id{descriptor.id};
                    descriptor.apply =
                        [store, ns = std::move(*namespace_name),
                         submod_id](montage::scope &frame,
                                    std::string_view config) -> status {
                        if (config.empty()) {
                            return status_ok();
                        }
                        if (store == nullptr) {
                            return std::unexpected{make_error(
                                error_code::unsupported,
                                fmt::format(
                                    "submod '{}': overlay configuration "
                                    "requires a host config store",
                                    submod_id))};
                        }
                        auto document{
                            core::config::document::parse_text(config, ns)};
                        if (!document) {
                            return std::unexpected{std::move(document.error())};
                        }
                        if (auto applied{store->apply_document(ns, *document)};
                            !applied) {
                            return applied;
                        }
                        auto effect{frame.effect(
                            [store, ns]() -> status {
                                return store->clear_document(ns);
                            },
                            montage::registration_kind::listener,
                            "overlay-config", submod_id)};
                        if (!effect) {
                            (void)store->clear_document(ns);
                            return std::unexpected{*effect.failure()};
                        }
                        return frame.retain(std::move(effect));
                    };
                }
                if (auto mounted{mount_one(descriptor)}; !mounted) {
                    return mounted;
                }
            }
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
    -> result<std::shared_ptr<scoped_composition>> {
    try {
        const std::lock_guard lock{scopes_mutex_};
        worlds_.reserve(worlds_.size() + 1U);
    } catch (...) {
        return std::unexpected{make_error(
            error_code::out_of_memory,
            "composition scope: cannot reserve the world scope table")};
    }
    result<std::shared_ptr<montage::scope>> created{
        std::unexpected{make_error(error_code::unknown, "")}};
    try {
        created = root_.world(name, override_affinity);
    } catch (...) {
        return std::unexpected{
            make_error(error_code::out_of_memory,
                       "composition scope: cannot create the world scope")};
    }
    if (!created) {
        return std::unexpected{std::move(created.error())};
    }
    std::shared_ptr<scoped_composition> child{};
    try {
        child = std::shared_ptr<scoped_composition>{
            new scoped_composition(*created)};
    } catch (...) {
        (void)root_.discard_child(name);
        return std::unexpected{make_error(
            error_code::out_of_memory,
            "composition scope: cannot allocate the world scope wrapper")};
    }
    try {
        const std::lock_guard lock{scopes_mutex_};
        worlds_.push_back(child);
    } catch (...) {
        child.reset();
        (void)root_.discard_child(name);
        return std::unexpected{
            make_error(error_code::out_of_memory,
                       "composition scope: cannot publish the world scope")};
    }
    return child;
}

auto composition_scope::session_scope(
    std::string_view name, std::optional<montage::affinity> override_affinity)
    -> result<std::shared_ptr<scoped_composition>> {
    try {
        const std::lock_guard lock{scopes_mutex_};
        sessions_.reserve(sessions_.size() + 1U);
    } catch (...) {
        return std::unexpected{make_error(
            error_code::out_of_memory,
            "composition scope: cannot reserve the session scope table")};
    }
    result<std::shared_ptr<montage::scope>> created{
        std::unexpected{make_error(error_code::unknown, "")}};
    try {
        created = root_.session(name, override_affinity);
    } catch (...) {
        return std::unexpected{
            make_error(error_code::out_of_memory,
                       "composition scope: cannot create the session scope")};
    }
    if (!created) {
        return std::unexpected{std::move(created.error())};
    }
    std::shared_ptr<scoped_composition> child{};
    try {
        child = std::shared_ptr<scoped_composition>{
            new scoped_composition(*created)};
    } catch (...) {
        (void)root_.discard_child(name);
        return std::unexpected{make_error(
            error_code::out_of_memory,
            "composition scope: cannot allocate the session scope wrapper")};
    }
    try {
        const std::lock_guard lock{scopes_mutex_};
        sessions_.push_back(child);
    } catch (...) {
        child.reset();
        (void)root_.discard_child(name);
        return std::unexpected{
            make_error(error_code::out_of_memory,
                       "composition scope: cannot publish the session scope")};
    }
    return child;
}

auto composition_scope::destroy_world(std::string_view name) -> status {
    std::shared_ptr<scoped_composition> target{};
    {
        const std::lock_guard lock{scopes_mutex_};
        for (const auto &world : worlds_) {
            if (world->scope_->name() == name) {
                target = world;
                break;
            }
        }
    }
    if (!target) {
        return std::unexpected{make_error(
            error_code::not_found,
            fmt::format("composition scope: no world scope named '{}'", name))};
    }
    if (auto checked{target->scope_->check_affinity()}; !checked) {
        return checked;
    }
    // Remove the lookup entry before running disposers, so a disposer that
    // re-enters destroy_world does not wait on a teardown it must complete.
    {
        const std::lock_guard lock{scopes_mutex_};
        const auto present{std::any_of(worlds_.begin(), worlds_.end(),
                                       [&target](const auto &entry) {
                                           return entry.get() == target.get();
                                       })};
        if (!present) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("composition scope: no world scope named '{}'",
                            name))};
        }
        std::erase_if(worlds_, [&target](const auto &entry) {
            return entry.get() == target.get();
        });
    }
    if (auto torn{target->teardown()}; !torn) {
        const std::lock_guard lock{scopes_mutex_};
        worlds_.push_back(target);
        return torn;
    }
    const std::lock_guard lock{scopes_mutex_};
    if (auto detached{root_.detach_child(target->scope_.get())}; !detached) {
        return std::unexpected{std::move(detached.error())};
    }
    return status_ok();
}

auto composition_scope::destroy_session(std::string_view name) -> status {
    std::shared_ptr<scoped_composition> target{};
    {
        const std::lock_guard lock{scopes_mutex_};
        for (const auto &session : sessions_) {
            if (session->scope_->name() == name) {
                target = session;
                break;
            }
        }
    }
    if (!target) {
        return std::unexpected{make_error(
            error_code::not_found,
            fmt::format("composition scope: no session scope named '{}'",
                        name))};
    }
    if (auto checked{target->scope_->check_affinity()}; !checked) {
        return checked;
    }
    {
        const std::lock_guard lock{scopes_mutex_};
        const auto present{std::any_of(sessions_.begin(), sessions_.end(),
                                       [&target](const auto &entry) {
                                           return entry.get() == target.get();
                                       })};
        if (!present) {
            return std::unexpected{make_error(
                error_code::not_found,
                fmt::format("composition scope: no session scope named '{}'",
                            name))};
        }
        std::erase_if(sessions_, [&target](const auto &entry) {
            return entry.get() == target.get();
        });
    }
    if (auto torn{target->teardown()}; !torn) {
        const std::lock_guard lock{scopes_mutex_};
        sessions_.push_back(target);
        return torn;
    }
    const std::lock_guard lock{scopes_mutex_};
    if (auto detached{root_.detach_child(target->scope_.get())}; !detached) {
        return std::unexpected{std::move(detached.error())};
    }
    return status_ok();
}

composition_scope::~composition_scope() {
    std::vector<std::shared_ptr<scoped_composition>> worlds{};
    std::vector<std::shared_ptr<scoped_composition>> sessions{};
    {
        const std::lock_guard lock{scopes_mutex_};
        worlds.swap(worlds_);
        sessions.swap(sessions_);
    }
    // Destruction owns the scopes exclusively: unwind remaining world and
    // session activations even when their affinity thread is another thread.
    for (auto &world : worlds) {
        (void)world->teardown_for_destruction();
        (void)root_.detach_child(world->scope_.get());
    }
    for (auto &session : sessions) {
        (void)session->teardown_for_destruction();
        (void)root_.detach_child(session->scope_.get());
    }
}

auto composition_scope::find_world(std::string_view name) const
    -> std::shared_ptr<scoped_composition> {
    const std::lock_guard lock{scopes_mutex_};
    for (const auto &world : worlds_) {
        if (world->scope().name() == name) {
            return world;
        }
    }
    return {};
}

auto composition_scope::find_session(std::string_view name) const
    -> std::shared_ptr<scoped_composition> {
    const std::lock_guard lock{scopes_mutex_};
    for (const auto &session : sessions_) {
        if (session->scope().name() == name) {
            return session;
        }
    }
    return {};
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
