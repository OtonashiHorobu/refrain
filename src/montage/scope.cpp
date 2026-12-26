// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <montage/scope.hpp>

#include <refrain/core/semver.hpp>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>

#include <fmt/format.h>

namespace montage {

auto to_string(contract_scope value) noexcept -> std::string_view {
    switch (value) {
    case contract_scope::global:
        return "global";
    case contract_scope::instanced:
        return "instanced";
    case contract_scope::per_world:
        return "per_world";
    case contract_scope::per_session:
        return "per_session";
    }
    return "unknown";
}

auto parse_contract_scope(std::string_view text)
    -> refrain::result<contract_scope> {
    if (text == "global") {
        return contract_scope::global;
    }
    if (text == "instanced") {
        return contract_scope::instanced;
    }
    if (text == "per_world") {
        return contract_scope::per_world;
    }
    if (text == "per_session") {
        return contract_scope::per_session;
    }
    return std::unexpected{refrain::make_error(
        refrain::error_code::invalid_argument,
        fmt::format("scope: unknown contract scope '{}'", text))};
}

auto to_string(scope_domain value) noexcept -> std::string_view {
    switch (value) {
    case scope_domain::server:
        return "server";
    case scope_domain::world:
        return "world";
    case scope_domain::session:
        return "session";
    }
    return "unknown";
}

contract_catalog::contract_catalog(std::span<const contract_rule> rules) {
    for (const auto &rule : rules) {
        add(rule);
    }
}

void contract_catalog::add(contract_rule rule) {
    if (rule.service.empty()) {
        return;
    }
    const auto less{[](const contract_rule &lhs, const contract_rule &rhs) {
        return lhs.service < rhs.service;
    }};
    auto found{std::lower_bound(rules_.begin(), rules_.end(), rule, less)};
    if (found != rules_.end() && found->service == rule.service) {
        *found = std::move(rule);
        return;
    }
    rules_.insert(found, std::move(rule));
}

auto contract_catalog::policy(std::string_view service) const noexcept
    -> contract_policy {
    const auto found{
        std::lower_bound(rules_.begin(), rules_.end(), service,
                         [](const contract_rule &lhs, std::string_view rhs) {
                             return lhs.service < rhs;
                         })};
    if (found == rules_.end() || found->service != service) {
        return contract_policy{};
    }
    return contract_policy{.kind = found->kind,
                           .isolatable = found->isolatable};
}

auto to_string(registration_kind kind) noexcept -> std::string_view {
    switch (kind) {
    case registration_kind::command:
        return "command";
    case registration_kind::listener:
        return "listener";
    case registration_kind::tick_hook:
        return "tick-hook";
    case registration_kind::schedule:
        return "schedule";
    case registration_kind::provider_slot:
        return "provider-slot";
    case registration_kind::registry_entry:
        return "registry-entry";
    case registration_kind::session_observer:
        return "session-observer";
    case registration_kind::script_export:
        return "script-export";
    }
    return "unknown";
}

auto to_string(dispatch_mode mode) noexcept -> std::string_view {
    switch (mode) {
    case dispatch_mode::emit:
        return "emit";
    case dispatch_mode::decide:
        return "decide";
    case dispatch_mode::around:
        return "around";
    case dispatch_mode::pipeline:
        return "pipeline";
    case dispatch_mode::parallel:
        return "parallel";
    }
    return "unknown";
}

auto to_string(refrain::contracts::composition_kind mode) noexcept
    -> std::string_view {
    switch (mode) {
    case refrain::contracts::composition_kind::exclusive:
        return "exclusive";
    case refrain::contracts::composition_kind::instanced:
        return "instanced";
    case refrain::contracts::composition_kind::chain:
        return "chain";
    case refrain::contracts::composition_kind::registry:
        return "registry";
    case refrain::contracts::composition_kind::sealed:
        return "sealed";
    }
    return "unknown";
}

auto parse_composition_mode(std::string_view text)
    -> refrain::result<refrain::contracts::composition_kind> {
    using mode = refrain::contracts::composition_kind;
    if (text == "exclusive") {
        return mode::exclusive;
    }
    if (text == "instanced") {
        return mode::instanced;
    }
    if (text == "chain") {
        return mode::chain;
    }
    if (text == "registry") {
        return mode::registry;
    }
    if (text == "sealed") {
        return mode::sealed;
    }
    return std::unexpected{refrain::make_error(
        refrain::error_code::invalid_argument,
        fmt::format("scope: unknown composition mode '{}'", text))};
}

auto service_binding::key() const -> std::string {
    const auto effective{instance.empty() ? std::string_view{"default"}
                                          : std::string_view{instance}};
    return fmt::format("{}#{}", service, effective);
}

auto registration::release() -> refrain::status {
    if (owner_ == nullptr) {
        if (released_) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::stale, "scope: registration is stale")};
        }
        if (error_) {
            return std::unexpected{*error_};
        }
        return refrain::status_ok();
    }
    // Refuse a cross-thread disposal before disarming the handle, so the
    // owner can retry once back on its affinity thread.
    if (auto checked{owner_->check_affinity()}; !checked) {
        return checked;
    }
    auto *owner{std::exchange(owner_, nullptr)};
    const auto id{std::exchange(id_, 0)};
    released_ = true;
    if (id == 0) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::stale, "scope: registration is stale")};
    }
    return owner->release_effect(id);
}

void registration::release_noexcept() noexcept {
    try {
        (void)release();
    } catch (...) {
        if (owner_ != nullptr) {
            owner_->record_callback_failure(
                refrain::error_code::unknown,
                "disposer threw during destruction");
        }
    }
}

auto registration::failed_registration(refrain::error failure) noexcept
    -> registration {
    registration result{};
    result.error_ = std::move(failure);
    return result;
}

effect_frame::effect_frame(scope &owner) noexcept
    : owner_{owner}, watermark_{owner.effect_watermark()} {}

effect_frame::~effect_frame() noexcept {
    if (!dismissed_) {
        try {
            (void)unwind();
        } catch (...) {
            owner_.record_callback_failure(refrain::error_code::unknown,
                                           "effect frame unwind threw");
        }
    }
}

void effect_frame::capture_ids() {
    ids_.clear();
    for (std::size_t index{watermark_}; index < owner_.effects_.size();
         ++index) {
        ids_.push_back(owner_.effects_[index].id);
    }
}

auto effect_frame::unwind() -> disposal_report {
    capture_ids();
    auto report{owner_.unwind_from(watermark_)};
    watermark_ = owner_.effect_watermark();
    dismissed_ = true;
    return report;
}

scope::scope(const refrain::kernel::service_registry &registry,
             montage::affinity aff, const contract_catalog *contracts)
    : affinity_{aff}, registry_{registry}, contracts_{contracts},
      self_link_{std::make_shared<detail::parent_link>(this)} {}

scope::scope(const refrain::kernel::service_registry &registry,
             montage::affinity aff,
             std::shared_ptr<const contract_catalog> contracts)
    : affinity_{aff}, registry_{registry}, owned_catalog_{std::move(contracts)},
      contracts_{owned_catalog_.get()},
      self_link_{std::make_shared<detail::parent_link>(this)} {}

scope::~scope() {
    // Children are destroyed before this scope's own effects, so nested
    // registrations unwind from the innermost scope outwards.
    try {
        // Cancel and drain async work before any scope state it can reference
        // is released.
        (void)stop_tasks();
        // Wait for in-flight parent traversals to release their guards before
        // destroying children or any member of this scope.
        self_link_->detach();
        std::vector<std::shared_ptr<scope>> children{};
        {
            const std::lock_guard lock{children_mutex_};
            children.swap(children_);
        }
        // Destroy children outside the mutex: a disposer may re-enter the
        // parent scope through find_child/detach_child/create_child.
        children.clear();
        (void)unwind_all(false);
    } catch (...) {
        record_callback_failure(refrain::error_code::unknown,
                                "scope destruction unwind threw");
    }
}

auto scope::parent() const -> parent_guard {
    std::shared_ptr<detail::parent_link> link{};
    {
        const std::lock_guard lock{parent_link_mutex_};
        link = parent_link_;
    }
    return parent_guard{std::move(link)};
}

auto scope::root() const -> parent_guard {
    parent_guard current{self_link_};
    parent_guard up{parent()};
    while (up.get() != nullptr) {
        current = std::move(up);
        up = current.get()->parent();
    }
    return current;
}

auto scope::stop_tasks() noexcept -> task_group_report {
    return stop_tasks(tasks_.config().drain_grace);
}

auto scope::stop_tasks(std::chrono::milliseconds grace) noexcept
    -> task_group_report {
    auto report{tasks_.stop(grace)};
    if (!report.drained) {
        record_callback_failure(
            refrain::error_code::timeout,
            "scope: async task group did not drain within the grace window");
    }
    return report;
}

auto scope::check_affinity() const -> refrain::status {
    if (std::this_thread::get_id() != affinity_.thread) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::permission_denied,
            "scope: operation is bound to its affinity thread")};
    }
    return refrain::status_ok();
}

void scope::record_callback_failure(refrain::error_code code,
                                    std::string_view message) noexcept {
    try {
        disposal_report_.errors.push_back(
            refrain::error{code, std::string{message}});
    } catch (...) {
        // cleanup-only: a destructor cannot propagate a failure to record a
        // failure, so the disposal report keeps the failures it already holds.
    }
}

auto scope::create_child(std::string_view name, scope_domain domain,
                         std::optional<montage::affinity> override_affinity)
    -> refrain::result<std::shared_ptr<scope>> {
    if (auto checked{check_affinity()}; !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    if (name.empty()) {
        return std::unexpected{
            refrain::make_error(refrain::error_code::invalid_argument,
                                "scope: child name is empty")};
    }
    const auto aff{override_affinity.value_or(affinity_)};
    if (aff.determinism_domain != affinity_.determinism_domain) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::invalid_argument,
            fmt::format("scope '{}': determinism domain {} differs "
                        "from parent domain {}",
                        name, aff.determinism_domain,
                        affinity_.determinism_domain))};
    }
    auto created{owned_catalog_ != nullptr
                     ? std::make_shared<scope>(registry_, aff, owned_catalog_)
                     : std::make_shared<scope>(registry_, aff, contracts_)};
    created->name_ = std::string{name};
    {
        const std::lock_guard lock{created->parent_link_mutex_};
        created->parent_link_ = self_link_;
    }
    created->domain_ = domain;
    {
        const std::lock_guard lock{children_mutex_};
        children_.push_back(created);
    }
    return created;
}

auto scope::child(std::string_view name,
                  std::optional<montage::affinity> override_affinity)
    -> refrain::result<std::shared_ptr<scope>> {
    return create_child(name, domain_, override_affinity);
}

auto scope::world(std::string_view name,
                  std::optional<montage::affinity> override_affinity)
    -> refrain::result<std::shared_ptr<scope>> {
    if (parent().get() != nullptr || domain_ != scope_domain::server) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::invalid_argument,
            fmt::format("scope '{}': a world scope must be a direct child of "
                        "the server scope",
                        name_))};
    }
    if (find_child(name) != nullptr) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::already_exists,
            fmt::format("scope '{}': child '{}' already exists", name_, name))};
    }
    return create_child(name, scope_domain::world, override_affinity);
}

auto scope::session(std::string_view name,
                    std::optional<montage::affinity> override_affinity)
    -> refrain::result<std::shared_ptr<scope>> {
    if (parent().get() != nullptr || domain_ != scope_domain::server) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::invalid_argument,
            fmt::format("scope '{}': a session scope must be a direct child "
                        "of the server scope",
                        name_))};
    }
    if (find_child(name) != nullptr) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::already_exists,
            fmt::format("scope '{}': child '{}' already exists", name_, name))};
    }
    return create_child(name, scope_domain::session, override_affinity);
}

auto scope::find_child(std::string_view name) const -> std::shared_ptr<scope> {
    const std::lock_guard lock{children_mutex_};
    for (const auto &candidate : children_) {
        if (candidate->name_ == name) {
            return candidate;
        }
    }
    return {};
}

auto scope::detach_child(const scope *target)
    -> refrain::result<std::shared_ptr<scope>> {
    if (target == nullptr) {
        return std::unexpected{
            refrain::make_error(refrain::error_code::invalid_argument,
                                "scope: detach_child requires a target scope")};
    }
    std::shared_ptr<scope> removed{};
    {
        const std::lock_guard lock{children_mutex_};
        for (auto it{children_.begin()}; it != children_.end(); ++it) {
            if (it->get() == target) {
                removed = std::move(*it);
                children_.erase(it);
                break;
            }
        }
    }
    if (!removed) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::not_found,
            fmt::format("scope '{}': target child scope is not mounted",
                        name_))};
    }
    {
        const std::lock_guard lock{removed->parent_link_mutex_};
        removed->parent_link_.reset();
    }
    return removed;
}

auto scope::discard_child(std::string_view name)
    -> refrain::result<std::shared_ptr<scope>> {
    if (auto checked{check_affinity()}; !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    std::shared_ptr<scope> removed{};
    {
        const std::lock_guard lock{children_mutex_};
        for (auto it{children_.begin()}; it != children_.end(); ++it) {
            if ((*it)->name_ == name) {
                removed = std::move(*it);
                children_.erase(it);
                break;
            }
        }
    }
    if (!removed) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::not_found,
            fmt::format("scope '{}': no child named '{}'", name_, name))};
    }
    {
        const std::lock_guard lock{removed->parent_link_mutex_};
        removed->parent_link_.reset();
    }
    return removed;
}

auto scope::validate_contract_placement(std::string_view service,
                                        std::string_view action) const
    -> refrain::status {
    const auto policy{contract_policy_for(service)};
    const auto mismatch{[&]() -> refrain::status {
        return std::unexpected{refrain::make_error(
            refrain::error_code::permission_denied,
            fmt::format("scope '{}' ({}): {} for '{}' service '{}' is only "
                        "allowed in a {} scope",
                        name_, to_string(domain_), action,
                        to_string(policy.kind), service,
                        to_string(policy.kind)))};
    }};
    switch (policy.kind) {
    case contract_scope::global:
    case contract_scope::instanced:
        return refrain::status_ok();
    case contract_scope::per_world:
        if (domain_ != scope_domain::world) {
            return mismatch();
        }
        return refrain::status_ok();
    case contract_scope::per_session:
        if (domain_ != scope_domain::session) {
            return mismatch();
        }
        return refrain::status_ok();
    }
    return refrain::status_ok();
}

auto scope::isolate(std::string_view service,
                    std::optional<montage::affinity> override_affinity)
    -> refrain::result<std::shared_ptr<scope>> {
    if (service.empty()) {
        return std::unexpected{
            refrain::make_error(refrain::error_code::invalid_argument,
                                "scope: isolated service key is empty")};
    }
    if (!contract_policy_for(service).isolatable) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::permission_denied,
            fmt::format("scope '{}': service '{}' cannot be isolated", name_,
                        service))};
    }
    if (auto checked{validate_contract_placement(service, "isolation")};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    auto created{create_child(fmt::format("isolate:{}", service), domain_,
                              override_affinity)};
    if (!created) {
        return created;
    }
    (*created)->isolated_.emplace_back(service);
    return *created;
}

auto scope::is_isolated(std::string_view service) const -> bool {
    return std::find(isolated_.begin(), isolated_.end(), service) !=
           isolated_.end();
}

auto scope::normalize_instance(std::string_view instance) -> std::string_view {
    return instance.empty()
               ? refrain::kernel::service_registry::default_instance
               : instance;
}

auto scope::find_binding(std::string_view service,
                         std::string_view instance) const
    -> std::optional<service_binding> {
    const auto wanted{normalize_instance(instance)};
    const scope *current{this};
    parent_guard current_guard{};
    while (current != nullptr) {
        parent_guard next{};
        {
            const std::lock_guard lock{current->bindings_mutex_};
            const bool isolated{current->is_isolated(service)};
            for (const auto &binding : current->bindings_) {
                if (binding.service == service &&
                    normalize_instance(binding.instance) == wanted) {
                    return binding;
                }
            }
            if (isolated) {
                // An isolated key never falls back to the parent scope.
                return std::nullopt;
            }
            // Acquire the next pin while the current pin is still held; drop
            // the parent pin only after this scope's mutex is unlocked.
            next = current->parent();
        }
        current_guard = std::move(next);
        current = current_guard.get();
    }
    return std::nullopt;
}

auto scope::validate_binding(const service_binding &binding,
                             std::string_view range,
                             refrain::contracts::composition_kind mode) const
    -> refrain::status {
    if (auto checked{registry_.validate(binding.handle)}; !checked) {
        return checked;
    }
    if (binding.mode != mode) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::invalid_argument,
            fmt::format("scope: service '{}' is bound with composition '{}', "
                        "expected '{}'",
                        binding.service, to_string(binding.mode),
                        to_string(mode)))};
    }
    if (!range.empty()) {
        auto parsed{refrain::core::parse_range(range)};
        if (!parsed) {
            return std::unexpected{std::move(parsed.error())};
        }
        if (!refrain::core::satisfies(binding.version, *parsed)) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::version_mismatch,
                fmt::format("scope: provider '{}' for '{}' is version {} which "
                            "does not satisfy '{}'",
                            binding.handle.provider.id, binding.service,
                            binding.version.text(), range))};
        }
    }
    return refrain::status_ok();
}

auto scope::bind(service_binding binding) -> refrain::status {
    if (auto checked{check_affinity()}; !checked) {
        return checked;
    }
    if (binding.service.empty()) {
        return std::unexpected{
            refrain::make_error(refrain::error_code::invalid_argument,
                                "scope: cannot bind an empty service key")};
    }
    if (auto checked{validate_contract_placement(binding.service, "binding")};
        !checked) {
        return checked;
    }
    if (auto checked{registry_.validate(binding.handle)}; !checked) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::stale,
            fmt::format("scope: binding for '{}' is stale: {}", binding.key(),
                        checked.error().message))};
    }
    const std::lock_guard lock{bindings_mutex_};
    const auto wanted{normalize_instance(binding.instance)};
    for (auto &existing : bindings_) {
        if (existing.service == binding.service &&
            normalize_instance(existing.instance) == wanted) {
            existing = std::move(binding);
            return refrain::status_ok();
        }
    }
    bindings_.push_back(std::move(binding));
    return refrain::status_ok();
}

auto scope::refresh_bindings() -> refrain::status {
    if (auto checked{check_affinity()}; !checked) {
        return checked;
    }
    const std::lock_guard lock{bindings_mutex_};
    for (auto &binding : bindings_) {
        auto queried{registry_.query(binding.service, binding.instance)};
        if (!queried) {
            binding.handle.generation = 0;
            continue;
        }
        auto version{refrain::core::semver::parse(queried->provider.version)};
        if (!version) {
            binding.handle.generation = 0;
            continue;
        }
        binding.handle = std::move(*queried);
        binding.version = std::move(*version);
    }
    return refrain::status_ok();
}

auto scope::bind_current(std::string_view service,
                         refrain::contracts::composition_kind mode,
                         std::string_view instance, std::string_view range)
    -> refrain::result<service_binding> {
    if (auto checked{check_affinity()}; !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    if (auto checked{validate_contract_placement(service, "binding")};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    auto queried{registry_.query(service, instance)};
    if (!queried) {
        return std::unexpected{refrain::make_error(
            queried.error().code == refrain::error_code::stale
                ? refrain::error_code::stale
                : refrain::error_code::not_found,
            fmt::format("scope: missing provider for '{}' instance '{}': {}",
                        service, normalize_instance(instance),
                        queried.error().message))};
    }
    auto version{refrain::core::semver::parse(queried->provider.version)};
    if (!version) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::version_mismatch,
            fmt::format(
                "scope: provider '{}' for '{}' has invalid version '{}'",
                queried->provider.id, service, queried->provider.version))};
    }
    service_binding binding{.service = std::string{service},
                            .instance =
                                std::string{normalize_instance(instance)},
                            .handle = std::move(*queried),
                            .version = std::move(*version),
                            .mode = mode};
    if (auto checked{validate_binding(binding, range, mode)}; !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    if (auto stored{bind(binding)}; !stored) {
        return std::unexpected{std::move(stored.error())};
    }
    return binding;
}

auto scope::resolve(std::string_view service, std::string_view range,
                    refrain::contracts::composition_kind mode,
                    std::string_view instance) const
    -> refrain::result<service_binding> {
    if (auto checked{validate_contract_placement(service, "resolution")};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    const auto found{find_binding(service, instance)};
    if (!found.has_value()) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::not_found,
            fmt::format(
                "scope: no active provider bound for '{}' instance '{}'",
                service, normalize_instance(instance)))};
    }
    if (auto checked{validate_binding(*found, range, mode)}; !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    return *found;
}

void scope::set_cached_bindings(
    std::span<const service_binding> bindings) noexcept {
    cached_bindings_ = bindings;
}

void scope::clear_cached_bindings() noexcept { cached_bindings_ = {}; }

auto scope::binding(std::size_t index) const
    -> refrain::result<service_binding> {
    if (index >= cached_bindings_.size()) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::not_found,
            fmt::format("scope: cached binding index {} is out of "
                        "range",
                        index))};
    }
    return cached_bindings_[index];
}

auto scope::release_effect(std::uint64_t id) -> refrain::status {
    if (auto checked{check_affinity()}; !checked) {
        return checked;
    }
    return release_effect_if_active(id);
}

auto scope::release_effect_if_active(std::uint64_t id) -> refrain::status {
    const auto it{std::find_if(
        effects_.begin(), effects_.end(),
        [id](const effect_entry &entry) { return entry.id == id; })};
    if (it == effects_.end() || !it->active) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::stale, "scope: effect is already released")};
    }
    it->active = false;
    try {
        disposal_trace_.push_back(
            fmt::format("{}:{}:{}", to_string(it->kind), it->owner, it->key));
    } catch (...) {
        // cleanup-only: tracing is diagnostic only; the disposer still has to
        // run even when the deterministic trace cannot grow.
    }
    if (it->disposer) {
        refrain::status disposed{refrain::status_ok()};
        try {
            disposed = it->disposer();
        } catch (...) {
            disposed = std::unexpected{refrain::make_error(
                refrain::error_code::unknown, "disposer threw")};
        }
        if (!disposed) {
            try {
                disposal_report_.errors.push_back(std::move(disposed.error()));
                return std::unexpected{disposal_report_.errors.back()};
            } catch (...) {
                return std::unexpected{refrain::make_error(
                    refrain::error_code::unknown, "disposer threw")};
            }
        }
    }
    ++disposal_report_.executed;
    return refrain::status_ok();
}

auto scope::install_effect(registration_kind kind, std::string key,
                           std::string secondary, std::string payload,
                           dispatch_mode mode, int priority, std::string owner,
                           disposer_fn disposer, dispatch_handler handler,
                           command_handler command) -> registration {
    if (auto checked{check_affinity()}; !checked) {
        return registration::failed_registration(std::move(checked.error()));
    }
    try {
        const auto id{next_effect_id_++};
        effects_.push_back(effect_entry{
            .id = id,
            .declaration_index = next_declaration_index_++,
            .kind = kind,
            .mode = mode,
            .priority = priority,
            .owner = std::move(owner),
            .key = std::move(key),
            .secondary = std::move(secondary),
            .payload = std::move(payload),
            .active = true,
            .disposer = std::move(disposer),
            .handler = std::move(handler),
            .command = std::move(command),
        });
        return registration{this, id};
    } catch (...) {
        return registration::failed_registration(refrain::make_error(
            refrain::error_code::unknown, "scope: failed to record effect"));
    }
}

auto scope::effect(disposer_fn disposer, registration_kind kind,
                   std::string_view key, std::string_view owner)
    -> registration {
    return install_effect(kind, std::string{key}, {}, {}, dispatch_mode::emit,
                          0, std::string{owner}, std::move(disposer));
}

auto scope::effect(std::function<auto(scope &)->refrain::status> setup,
                   registration_kind kind, std::string_view key,
                   std::string_view owner) -> registration {
    if (auto checked{check_affinity()}; !checked) {
        return registration::failed_registration(std::move(checked.error()));
    }
    effect_frame frame{*this};
    refrain::status prepared{refrain::status_ok()};
    try {
        prepared = setup(*this);
    } catch (...) {
        prepared = std::unexpected{
            refrain::make_error(refrain::error_code::unknown,
                                "scope: effect setup threw an exception")};
    }
    if (!prepared) {
        (void)frame.unwind();
        return registration::failed_registration(std::move(prepared.error()));
    }
    frame.capture_ids();
    frame.dismiss();
    const auto ids{frame.ids()};
    auto composite{
        [this, owned = std::vector<std::uint64_t>{ids.begin(), ids.end()}]() {
            disposal_report report{};
            for (auto it{owned.rbegin()}; it != owned.rend(); ++it) {
                auto disposed{release_effect_if_active(*it)};
                // A child explicitly released during setup is not a failure.
                if (!disposed &&
                    disposed.error().code == refrain::error_code::stale) {
                    continue;
                }
                if (!disposed) {
                    report.errors.push_back(std::move(disposed.error()));
                } else {
                    ++report.executed;
                }
            }
            // Each child `release_effect` already recorded its failure in the
            // scope's report; the composite only returns the aggregate status.
            return report.result();
        }};
    return install_effect(kind, std::string{key}, {}, {}, dispatch_mode::emit,
                          0, std::string{owner}, std::move(composite));
}

auto scope::register_command(std::string_view key, command_handler handler,
                             std::string_view owner) -> registration {
    if (key.empty()) {
        return registration::failed_registration(
            refrain::make_error(refrain::error_code::invalid_argument,
                                "scope: command key is empty"));
    }
    return install_effect(registration_kind::command, std::string{key}, {}, {},
                          dispatch_mode::emit, 0, std::string{owner}, {}, {},
                          std::move(handler));
}

auto scope::register_listener(std::string_view event, dispatch_mode mode,
                              int priority, dispatch_handler handler,
                              std::string_view owner) -> registration {
    if (event.empty()) {
        return registration::failed_registration(
            refrain::make_error(refrain::error_code::invalid_argument,
                                "scope: event key is empty"));
    }
    const auto key{std::string{event}};
    return install_effect(registration_kind::listener, key, {}, {}, mode,
                          priority, std::string{owner}, {}, std::move(handler));
}

auto scope::register_tick_hook(std::string_view phase, int priority,
                               dispatch_handler handler, std::string_view owner)
    -> registration {
    if (phase.empty()) {
        return registration::failed_registration(
            refrain::make_error(refrain::error_code::invalid_argument,
                                "scope: tick phase is empty"));
    }
    return install_effect(registration_kind::tick_hook, std::string{phase}, {},
                          {}, dispatch_mode::emit, priority, std::string{owner},
                          {}, std::move(handler));
}

auto scope::register_schedule(std::string_view key,
                              std::chrono::milliseconds period,
                              dispatch_handler handler, std::string_view owner)
    -> registration {
    if (key.empty() || period.count() <= 0) {
        return registration::failed_registration(refrain::make_error(
            refrain::error_code::invalid_argument,
            "scope: schedule needs a key and a positive period"));
    }
    return install_effect(registration_kind::schedule, std::string{key}, {},
                          fmt::format("{}ms", period.count()),
                          dispatch_mode::emit, 0, std::string{owner}, {},
                          std::move(handler));
}

auto scope::register_provider_slot(std::string_view service,
                                   std::string_view instance,
                                   service_binding binding,
                                   std::string_view owner) -> registration {
    const auto wanted{normalize_instance(binding.instance)};
    std::optional<service_binding> previous{};
    {
        const std::lock_guard lock{bindings_mutex_};
        for (const auto &existing : bindings_) {
            if (existing.service == binding.service &&
                normalize_instance(existing.instance) == wanted) {
                previous = existing;
                break;
            }
        }
    }
    if (auto checked{bind(binding)}; !checked) {
        return registration::failed_registration(std::move(checked.error()));
    }
    const auto slot{binding.key()};
    auto disposer{[this, previous, service = binding.service,
                   wanted = std::string{wanted}]() -> refrain::status {
        const std::lock_guard lock{bindings_mutex_};
        if (previous) {
            for (auto &existing : bindings_) {
                if (existing.service == service &&
                    normalize_instance(existing.instance) == wanted) {
                    existing = *previous;
                    return refrain::status_ok();
                }
            }
            return refrain::status_ok();
        }
        bindings_.erase(std::remove_if(bindings_.begin(), bindings_.end(),
                                       [&](const service_binding &existing) {
                                           return existing.service == service &&
                                                  normalize_instance(
                                                      existing.instance) ==
                                                      wanted;
                                       }),
                        bindings_.end());
        return refrain::status_ok();
    }};
    return install_effect(registration_kind::provider_slot,
                          std::string{service}, std::string{instance}, {},
                          dispatch_mode::emit, 0, std::string{owner},
                          std::move(disposer));
}

auto scope::register_registry_entry(std::string_view registry_key,
                                    std::string_view entry_key,
                                    std::string_view payload,
                                    std::string_view owner) -> registration {
    if (registry_key.empty() || entry_key.empty()) {
        return registration::failed_registration(refrain::make_error(
            refrain::error_code::invalid_argument,
            "scope: registry entry needs a registry and an entry key"));
    }
    return install_effect(registration_kind::registry_entry,
                          std::string{registry_key}, std::string{entry_key},
                          std::string{payload}, dispatch_mode::emit, 0,
                          std::string{owner}, {});
}

auto scope::register_session_observer(std::string_view key, int priority,
                                      dispatch_handler handler,
                                      std::string_view owner) -> registration {
    if (key.empty()) {
        return registration::failed_registration(
            refrain::make_error(refrain::error_code::invalid_argument,
                                "scope: observer key is empty"));
    }
    return install_effect(registration_kind::session_observer, std::string{key},
                          {}, {}, dispatch_mode::emit, priority,
                          std::string{owner}, {}, std::move(handler));
}

auto scope::register_script_export(std::string_view key,
                                   std::string_view payload,
                                   std::string_view owner) -> registration {
    if (key.empty()) {
        return registration::failed_registration(
            refrain::make_error(refrain::error_code::invalid_argument,
                                "scope: export key is empty"));
    }
    return install_effect(registration_kind::script_export, std::string{key},
                          {}, std::string{payload}, dispatch_mode::emit, 0,
                          std::string{owner}, {});
}

auto scope::dispatch_command(std::string_view key, std::string_view line)
    -> refrain::status {
    if (auto checked{check_affinity()}; !checked) {
        return checked;
    }
    command_handler found{};
    for (const auto &entry : effects_) {
        if (entry.active && entry.kind == registration_kind::command &&
            entry.key == key && entry.command) {
            found = entry.command;
            break;
        }
    }
    if (found) {
        return found(line);
    }
    return std::unexpected{refrain::make_error(
        refrain::error_code::not_found,
        fmt::format("scope: no command registered under '{}'", key))};
}

auto scope::dispatch(std::string_view event, dispatch_mode mode,
                     dispatch_payload payload) -> refrain::status {
    if (auto checked{check_affinity()}; !checked) {
        return checked;
    }
    struct listener_ref {
        std::uint64_t id{0};
        int priority{0};
        std::string owner{};
        std::size_t declaration_index{0};
        dispatch_handler handler{};
    };
    std::vector<listener_ref> listeners{};
    for (const auto &entry : effects_) {
        if (entry.active && entry.kind == registration_kind::listener &&
            entry.key == event && entry.mode == mode && entry.handler) {
            listeners.push_back(
                listener_ref{.id = entry.id,
                             .priority = entry.priority,
                             .owner = entry.owner,
                             .declaration_index = entry.declaration_index,
                             .handler = entry.handler});
        }
    }
    std::sort(listeners.begin(), listeners.end(),
              [](const listener_ref &lhs, const listener_ref &rhs) {
                  if (lhs.priority != rhs.priority) {
                      return lhs.priority > rhs.priority;
                  }
                  if (lhs.owner != rhs.owner) {
                      return lhs.owner < rhs.owner;
                  }
                  return lhs.declaration_index < rhs.declaration_index;
              });
    if (listeners.size() > max_listeners_per_dispatch_) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::unsupported,
            fmt::format("scope: {} listeners on '{}' exceed the budget of {}",
                        listeners.size(), event, max_listeners_per_dispatch_))};
    }
    const auto still_active{[this](std::uint64_t id) {
        return std::any_of(effects_.begin(), effects_.end(),
                           [id](const effect_entry &entry) {
                               return entry.id == id && entry.active;
                           });
    }};
    const auto invoke{
        [](const dispatch_handler &handler, dispatch_payload &input,
           std::function<refrain::status()> next) -> refrain::status {
            try {
                return handler(input, std::move(next));
            } catch (...) {
                // boundary: a throwing scope handler becomes a typed error
                // value instead of crossing the dispatch boundary.
                return std::unexpected{refrain::make_error(
                    refrain::error_code::unknown,
                    "scope: dispatch handler threw an exception")};
            }
        }};
    auto aggregate{
        [](refrain::status lhs, refrain::status rhs) -> refrain::status {
            return refrain::core::events::aggregate_status(std::move(lhs),
                                                           std::move(rhs));
        }};
    refrain::status result{refrain::status_ok()};
    switch (mode) {
    case dispatch_mode::emit:
        for (const auto &listener : listeners) {
            if (!still_active(listener.id)) {
                continue;
            }
            auto called{invoke(listener.handler, payload, {})};
            result = aggregate(std::move(result), std::move(called));
        }
        return result;
    case dispatch_mode::decide:
        for (const auto &listener : listeners) {
            if (!still_active(listener.id)) {
                continue;
            }
            auto called{invoke(listener.handler, payload, {})};
            if (!called) {
                return called;
            }
            if (payload.cancelled) {
                return refrain::status_ok();
            }
        }
        return refrain::status_ok();
    case dispatch_mode::pipeline:
        for (const auto &listener : listeners) {
            if (!still_active(listener.id)) {
                continue;
            }
            auto called{invoke(listener.handler, payload, {})};
            if (!called) {
                return called;
            }
        }
        return refrain::status_ok();
    case dispatch_mode::around: {
        if (listeners.size() > around_depth_limit_) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::unsupported,
                fmt::format("scope: around chain depth {} exceeds limit {}",
                            listeners.size(), around_depth_limit_))};
        }
        std::function<refrain::status(std::size_t, std::size_t)> next =
            [&](std::size_t index, std::size_t depth) -> refrain::status {
            while (index < listeners.size() &&
                   !still_active(listeners[index].id)) {
                ++index;
            }
            if (index >= listeners.size()) {
                return refrain::status_ok();
            }
            const std::function<refrain::status()> continuation{
                [&, index, depth]() -> refrain::status {
                    if (depth >= around_depth_limit_) {
                        return std::unexpected{refrain::make_error(
                            refrain::error_code::unsupported,
                            fmt::format("scope: around nesting exceeds limit "
                                        "{}",
                                        around_depth_limit_))};
                    }
                    return next(index + 1, depth + 1);
                }};
            return invoke(listeners[index].handler, payload, continuation);
        };
        return next(0, 0);
    }
    case dispatch_mode::parallel: {
        // Read-only handlers run on the job pool. Each task gets its own
        // payload snapshot and writes its status slot by listener index;
        // merging walks the slots in listener order so worker completion order
        // never affects the result.
        std::vector<listener_ref> active{};
        active.reserve(listeners.size());
        for (auto &listener : listeners) {
            if (still_active(listener.id)) {
                active.push_back(std::move(listener));
            }
        }
        if (active.empty()) {
            return refrain::status_ok();
        }
        std::vector<refrain::status> results(active.size(),
                                             refrain::status_ok());
        refrain::core::events::dispatch_parallel_tasks(
            active.size(), job_executor_, [&](std::size_t index) {
                dispatch_payload local{payload};
                try {
                    results[index] = active[index].handler(
                        local, std::function<refrain::status()>{});
                } catch (...) {
                    // boundary: a parallel scope handler exception becomes an
                    // error value merged in listener order.
                    results[index] = std::unexpected{refrain::make_error(
                        refrain::error_code::unknown,
                        "scope: dispatch handler threw an exception")};
                }
            });
        for (auto &called : results) {
            result = aggregate(std::move(result), std::move(called));
        }
        return result;
    }
    }
    return result;
}

auto scope::dispatch_pipeline(std::string_view event, dispatch_payload payload)
    -> refrain::result<dispatch_payload> {
    if (auto checked{check_affinity()}; !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    struct listener_ref {
        std::uint64_t id{0};
        int priority{0};
        std::string owner{};
        std::size_t declaration_index{0};
        dispatch_handler handler{};
    };
    std::vector<listener_ref> listeners{};
    for (const auto &entry : effects_) {
        if (entry.active && entry.kind == registration_kind::listener &&
            entry.key == event && entry.mode == dispatch_mode::pipeline &&
            entry.handler) {
            listeners.push_back(
                listener_ref{.id = entry.id,
                             .priority = entry.priority,
                             .owner = entry.owner,
                             .declaration_index = entry.declaration_index,
                             .handler = entry.handler});
        }
    }
    std::sort(listeners.begin(), listeners.end(),
              [](const listener_ref &lhs, const listener_ref &rhs) {
                  if (lhs.priority != rhs.priority) {
                      return lhs.priority > rhs.priority;
                  }
                  if (lhs.owner != rhs.owner) {
                      return lhs.owner < rhs.owner;
                  }
                  return lhs.declaration_index < rhs.declaration_index;
              });
    if (listeners.size() > max_listeners_per_dispatch_) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::unsupported,
            fmt::format("scope: {} listeners on '{}' exceed the budget of {}",
                        listeners.size(), event, max_listeners_per_dispatch_))};
    }
    const auto still_active{[this](std::uint64_t id) {
        return std::any_of(effects_.begin(), effects_.end(),
                           [id](const effect_entry &entry) {
                               return entry.id == id && entry.active;
                           });
    }};
    for (const auto &listener : listeners) {
        if (!still_active(listener.id)) {
            continue;
        }
        try {
            auto called{listener.handler(payload, {})};
            if (!called) {
                return std::unexpected{std::move(called.error())};
            }
        } catch (...) {
            // boundary: a throwing pipeline handler becomes a typed error
            // value while the caller keeps the previous value.
            return std::unexpected{refrain::make_error(
                refrain::error_code::unknown,
                "scope: dispatch handler threw an exception")};
        }
    }
    return payload;
}

auto scope::dispatch_matching(registration_kind kind, std::string_view key,
                              dispatch_payload payload) -> refrain::status {
    if (auto checked{check_affinity()}; !checked) {
        return checked;
    }
    // A tick phase normally has one hook. Find that hook without building a
    // vector or sorting so the per-tick dispatch stays allocation-free; only a
    // phase with several hooks needs the ordered list.
    const effect_entry *single{nullptr};
    std::size_t matches{0};
    for (const auto &entry : effects_) {
        if (entry.active && entry.kind == kind && entry.key == key &&
            entry.handler) {
            if (matches == 0) {
                single = &entry;
            }
            ++matches;
        }
    }
    if (matches == 0) {
        return refrain::status_ok();
    }
    if (matches == 1) {
        dispatch_handler handler{single->handler};
        try {
            return handler(payload, {});
        } catch (...) {
            // boundary: a throwing hook becomes a typed error value instead of
            // crossing the dispatch boundary.
            return std::unexpected{refrain::make_error(
                refrain::error_code::unknown,
                "scope: dispatch handler threw an exception")};
        }
    }
    if (matches > max_listeners_per_dispatch_) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::unsupported,
            fmt::format("scope: {} hooks on '{}' exceed the budget of {}",
                        matches, key, max_listeners_per_dispatch_))};
    }
    struct hook_ref {
        std::uint64_t id{0};
        int priority{0};
        std::string owner{};
        std::size_t declaration_index{0};
    };
    std::vector<hook_ref> hooks{};
    hooks.reserve(matches);
    for (const auto &entry : effects_) {
        if (entry.active && entry.kind == kind && entry.key == key &&
            entry.handler) {
            hooks.push_back(
                hook_ref{.id = entry.id,
                         .priority = entry.priority,
                         .owner = entry.owner,
                         .declaration_index = entry.declaration_index});
        }
    }
    std::sort(hooks.begin(), hooks.end(),
              [](const hook_ref &lhs, const hook_ref &rhs) {
                  if (lhs.priority != rhs.priority) {
                      return lhs.priority > rhs.priority;
                  }
                  if (lhs.owner != rhs.owner) {
                      return lhs.owner < rhs.owner;
                  }
                  return lhs.declaration_index < rhs.declaration_index;
              });
    const auto handler_for{[this](std::uint64_t id) -> dispatch_handler {
        for (const auto &entry : effects_) {
            if (entry.id == id && entry.active && entry.handler) {
                return entry.handler;
            }
        }
        return {};
    }};
    auto aggregate{
        [](refrain::status lhs, refrain::status rhs) -> refrain::status {
            return refrain::core::events::aggregate_status(std::move(lhs),
                                                           std::move(rhs));
        }};
    refrain::status result{refrain::status_ok()};
    for (const auto &hook : hooks) {
        auto handler{handler_for(hook.id)};
        if (!handler) {
            continue;
        }
        refrain::status called{refrain::status_ok()};
        try {
            called = handler(payload, {});
        } catch (...) {
            // boundary: a throwing hook becomes a typed error value and later
            // hooks still run.
            called = std::unexpected{refrain::make_error(
                refrain::error_code::unknown,
                "scope: dispatch handler threw an exception")};
        }
        result = aggregate(std::move(result), std::move(called));
    }
    return result;
}

auto scope::dispatch_tick_hook(std::string_view phase, dispatch_payload payload)
    -> refrain::status {
    return dispatch_matching(registration_kind::tick_hook, phase,
                             std::move(payload));
}

auto scope::dispatch_session_observer(std::string_view key,
                                      dispatch_payload payload)
    -> refrain::status {
    return dispatch_matching(registration_kind::session_observer, key,
                             std::move(payload));
}

auto scope::dispatch_schedule(std::string_view key, dispatch_payload payload)
    -> refrain::status {
    return dispatch_matching(registration_kind::schedule, key,
                             std::move(payload));
}

void scope::set_job_executor(refrain::core::jobs::executor *executor) noexcept {
    job_executor_ = executor;
}

void scope::set_max_listeners_per_dispatch(std::size_t max) noexcept {
    max_listeners_per_dispatch_ = max;
}

void scope::set_max_around_depth(std::size_t max) noexcept {
    around_depth_limit_ = max;
}

auto scope::adopt(registration &&handle) -> refrain::status {
    if (auto checked{check_affinity()}; !checked) {
        return checked;
    }
    if (handle.owner() != this) {
        auto error{handle.release()};
        (void)error;
        return std::unexpected{refrain::make_error(
            refrain::error_code::invalid_argument,
            "scope: registration belongs to another scope")};
    }
    if (handle.failed()) {
        return std::unexpected{*handle.failure()};
    }
    // The handle already lives in this scope's effect table; transferring
    // ownership to another `registration` variable does not re-run it.
    return refrain::status_ok();
}

auto scope::retain(registration &&handle) -> refrain::status {
    if (auto checked{check_affinity()}; !checked) {
        (void)handle.release();
        return checked;
    }
    if (handle.owner() != this || !handle.valid() || handle.failed()) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::invalid_argument,
            "scope: cannot retain a registration from another "
            "scope or a failed registration")};
    }
    handle.owner_ = nullptr;
    handle.id_ = 0;
    handle.released_ = false;
    return refrain::status_ok();
}

auto scope::unwind_matching(
    const std::function<auto(const effect_entry &)->bool> &match,
    bool require_affinity) -> disposal_report {
    if (require_affinity) {
        if (auto checked{check_affinity()}; !checked) {
            disposal_report report{};
            report.errors.push_back(std::move(checked.error()));
            return report;
        }
    }
    disposal_report report{};
    std::vector<std::string> report_trace{};
    for (std::size_t index{effects_.size()}; index > 0; --index) {
        auto &entry{effects_[index - 1]};
        if (!entry.active || !match(entry)) {
            continue;
        }
        entry.active = false;
        try {
            report_trace.push_back(fmt::format(
                "{}:{}:{}", to_string(entry.kind), entry.owner, entry.key));
        } catch (...) {
            // cleanup-only: tracing is diagnostic only; dispose even when the
            // deterministic trace cannot grow.
        }
        if (entry.disposer) {
            refrain::status disposed{refrain::status_ok()};
            try {
                disposed = entry.disposer();
            } catch (...) {
                disposed = std::unexpected{refrain::make_error(
                    refrain::error_code::unknown, "disposer threw")};
            }
            if (!disposed) {
                report.errors.push_back(std::move(disposed.error()));
                continue;
            }
        }
        ++report.executed;
    }
    disposal_trace_.insert(disposal_trace_.end(), report_trace.begin(),
                           report_trace.end());
    disposal_report_.errors.insert(disposal_report_.errors.end(),
                                   report.errors.begin(), report.errors.end());
    disposal_report_.executed += report.executed;
    return report;
}

auto scope::unwind_from(std::size_t watermark) -> disposal_report {
    return unwind_matching(
        [watermark](const effect_entry &entry) {
            return entry.declaration_index >= watermark;
        },
        true);
}

auto scope::unwind_owned(std::string_view owner) -> disposal_report {
    return unwind_matching(
        [owner](const effect_entry &entry) { return entry.owner == owner; },
        true);
}

auto scope::unwind_ids(std::span<const std::uint64_t> ids) -> disposal_report {
    return unwind_ids(ids, true);
}

auto scope::unwind_ids(std::span<const std::uint64_t> ids,
                       bool require_affinity) -> disposal_report {
    const std::set<std::uint64_t> wanted{ids.begin(), ids.end()};
    return unwind_matching(
        [&wanted](const effect_entry &entry) {
            return wanted.contains(entry.id);
        },
        require_affinity);
}

auto scope::unwind_all() -> disposal_report { return unwind_all(true); }

auto scope::unwind_all(bool require_affinity) -> disposal_report {
    return unwind_matching([](const effect_entry &) { return true; },
                           require_affinity);
}

void scope::abandon_effects() noexcept {
    for (auto &entry : effects_) {
        entry.active = false;
    }
}

auto scope::effect_snapshot(bool include_payload) const
    -> std::vector<std::string> {
    std::vector<const effect_entry *> active{};
    for (const auto &entry : effects_) {
        if (entry.active) {
            active.push_back(&entry);
        }
    }
    std::sort(active.begin(), active.end(),
              [](const effect_entry *lhs, const effect_entry *rhs) {
                  return lhs->declaration_index < rhs->declaration_index;
              });
    std::vector<std::string> out{};
    out.reserve(active.size());
    for (const auto *entry : active) {
        auto line{fmt::format("{}:{}:{}", to_string(entry->kind), entry->owner,
                              entry->key)};
        if (include_payload && !entry->payload.empty()) {
            line += fmt::format(":{}", entry->payload);
        }
        out.push_back(std::move(line));
    }
    return out;
}

} // namespace montage
