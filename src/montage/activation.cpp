// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <montage/activation.hpp>

#include <algorithm>
#include <map>
#include <queue>
#include <set>
#include <utility>

#include <fmt/format.h>

namespace montage {

auto to_string(activation_state state) noexcept -> std::string_view {
    switch (state) {
    case activation_state::pending:
        return "pending";
    case activation_state::active:
        return "active";
    case activation_state::rebuilding:
        return "rebuilding";
    case activation_state::stopping:
        return "stopping";
    case activation_state::stopped:
        return "stopped";
    case activation_state::quarantined:
        return "quarantined";
    }
    return "unknown";
}

activation::activation(submod_descriptor descriptor, scope &owner,
                       std::size_t declaration_index)
    : descriptor_{std::move(descriptor)}, owner_{owner},
      declaration_index_{declaration_index} {}

activation_manager::~activation_manager() {
    // Unwind active activations in reverse topological order before the scope
    // itself is destroyed, so disposers still see resources their callbacks
    // captured outside the scope.
    (void)stop_all(false);
}

auto activation_manager::stop_all() -> disposal_report {
    return stop_all(true);
}

auto activation_manager::stop_all(bool require_affinity) -> disposal_report {
    disposal_report report{};
    auto ordered{topological_order()};
    if (!ordered) {
        return root_.unwind_all(require_affinity);
    }
    for (auto it{ordered->rbegin()}; it != ordered->rend(); ++it) {
        auto stopped{activations_[*it]->stop(require_affinity)};
        report.executed += stopped.executed;
        report.errors.insert(report.errors.end(),
                             std::make_move_iterator(stopped.errors.begin()),
                             std::make_move_iterator(stopped.errors.end()));
    }
    return report;
}

auto activation::prepare() -> refrain::status {
    if (!descriptor_.apply) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::not_initialized,
            fmt::format("submod '{}': no synchronous apply registered",
                        descriptor_.id))};
    }
    bindings_.clear();
    for (const auto &requirement : descriptor_.required) {
        auto resolved{owner_.resolve(requirement.service,
                                     requirement.version_range,
                                     requirement.mode, requirement.instance)};
        if (!resolved) {
            if (requirement.optional) {
                bindings_.push_back(service_binding{
                    .service = requirement.service,
                    .instance =
                        requirement.instance.empty()
                            ? std::string{refrain::kernel::service_registry::
                                              default_instance}
                            : requirement.instance,
                    .mode = requirement.mode});
                continue;
            }
            last_error_ = std::move(resolved.error());
            set_state(activation_state::pending);
            return std::unexpected{refrain::make_error(
                last_error_->code,
                fmt::format("submod '{}' requires '{}': {}", descriptor_.id,
                            requirement.key(), last_error_->message))};
        }
        bindings_.push_back(std::move(*resolved));
    }
    last_error_.reset();
    return refrain::status_ok();
}

auto activation::apply_impl(std::string_view config) -> refrain::status {
    config_ = std::string{config};
    effect_frame frame{owner_};
    owner_.set_cached_bindings(bindings_);
    refrain::status applied{refrain::status_ok()};
    try {
        applied = descriptor_.apply(owner_, config_);
    } catch (...) {
        applied = std::unexpected{refrain::make_error(
            refrain::error_code::unknown,
            fmt::format("submod '{}': apply threw an exception",
                        descriptor_.id))};
    }
    owner_.clear_cached_bindings();
    if (!applied) {
        (void)frame.unwind();
        effect_ids_.clear();
        tasks_.retire();
        last_error_ = applied.error();
        return std::unexpected{refrain::make_error(
            applied.error().code,
            fmt::format("submod '{}': apply failed: {}", descriptor_.id,
                        applied.error().message))};
    }
    if (state_ == activation_state::quarantined) {
        (void)frame.unwind();
        effect_ids_.clear();
        tasks_.retire();
        if (last_error_.has_value()) {
            return std::unexpected{*last_error_};
        }
        return std::unexpected{refrain::make_error(
            refrain::error_code::mod_error,
            fmt::format("submod '{}' was quarantined during apply",
                        descriptor_.id))};
    }
    frame.capture_ids();
    frame.dismiss();
    effect_ids_.assign(frame.ids().begin(), frame.ids().end());
    last_error_.reset();
    // A new generation is published only after apply succeeded; reopen the
    // task group so tasks spawned by the previous generation observe stale.
    ++generation_;
    tasks_.reopen();
    state_ = activation_state::active;
    return refrain::status_ok();
}

auto activation::stop() -> disposal_report { return stop(true); }

auto activation::stop(bool require_affinity) -> disposal_report {
    if (require_affinity) {
        if (auto checked{owner_.check_affinity()}; !checked) {
            // Off-owner teardown must not clear the effect ids: the owner
            // thread still owns their disposal and must be able to unwind them
            // later.
            disposal_report report{};
            report.errors.push_back(std::move(checked.error()));
            return report;
        }
    }
    const bool was_quarantined{state_ == activation_state::quarantined};
    const bool was_stopped{state_ == activation_state::stopped};
    if (!was_quarantined && !was_stopped) {
        set_state(activation_state::stopping);
    }
    // Always stop the owned task group, including stopped activations and
    // quarantined activations with no effects. Cancellation, drain and timeout
    // retirement happen before effects or provider generations are released.
    auto task_report{tasks_.stop()};
    const bool timed_out{!task_report.drained};
    std::string timeout_reason{"async task group did not drain within the "
                               "grace window"};
    if (timed_out && task_report.failure.has_value()) {
        timeout_reason = task_report.failure->message;
    }
    if (timed_out) {
        // Publish quarantine and its timeout error before unwinding effects so
        // disposers observe the quarantined state and the failure reason.
        quarantine(timeout_reason);
    } else if (was_quarantined) {
        set_state(activation_state::quarantined);
    }
    auto report{owner_.unwind_ids(effect_ids_, require_affinity)};
    effect_ids_.clear();
    if (timed_out) {
        report.errors.insert(
            report.errors.begin(),
            refrain::make_error(refrain::error_code::timeout,
                                fmt::format("submod '{}': {}", descriptor_.id,
                                            timeout_reason)));
    }
    if (was_quarantined) {
        // A quarantined activation stays quarantined even after its remaining
        // effects are unwound; a retry or explicit operator action owns the
        // next state transition.
        set_state(activation_state::quarantined);
    } else if (timed_out) {
        // Quarantined against the new task generation before the unwind.
    } else if (!report.ok()) {
        // The remaining effects already unwound; leaving the failed one
        // attributed to this activation lets a retry rebuild it from scratch.
        quarantine(report.errors.front().message);
    } else {
        set_state(activation_state::stopped);
    }
    return report;
}

void activation::set_state(activation_state state) noexcept { state_ = state; }

void activation::quarantine(std::string_view reason) {
    state_ = activation_state::quarantined;
    last_error_ =
        refrain::make_error(refrain::error_code::mod_error,
                            fmt::format("{}: {}", descriptor_.id, reason));
}

auto activation_manager::register_submod(submod_descriptor descriptor,
                                         std::string_view config)
    -> refrain::result<activation *> {
    if (auto checked{root_.check_affinity()}; !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    if (auto checked{validate_submod_descriptor(descriptor)}; !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    const auto duplicate{
        std::find_if(activations_.begin(), activations_.end(),
                     [&](const std::unique_ptr<activation> &existing) {
                         return existing->id() == descriptor.id;
                     })};
    if (duplicate != activations_.end()) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::already_exists,
            fmt::format("activation: submod '{}' declared twice",
                        descriptor.id))};
    }
    const auto declaration_index{descriptor.declaration_index};
    auto created{std::make_unique<activation>(std::move(descriptor), root_,
                                              declaration_index)};
    auto &reference{*created};
    reference.set_config(config);
    activations_.push_back(std::move(created));
    record(reference, activation_state::pending, "declared");
    return &reference;
}

void activation_manager::record(activation &item, activation_state state,
                                std::string_view detail) {
    events_.push_back(activation_event{.submod_id = std::string{item.id()},
                                       .state = state,
                                       .detail = std::string{detail}});
}

auto activation_manager::topological_order() const
    -> refrain::result<std::vector<std::size_t>> {
    const auto count{activations_.size()};
    std::vector<std::set<std::size_t>> incoming(count);
    std::vector<std::set<std::size_t>> outgoing(count);
    for (std::size_t consumer{0}; consumer < count; ++consumer) {
        for (const auto &requirement :
             activations_[consumer]->descriptor().required) {
            for (std::size_t provider{0}; provider < count; ++provider) {
                if (provider == consumer) {
                    continue;
                }
                const auto &provided{
                    activations_[provider]->descriptor().provides};
                if (std::find(provided.begin(), provided.end(),
                              requirement.service) != provided.end()) {
                    outgoing[provider].insert(consumer);
                    incoming[consumer].insert(provider);
                }
            }
        }
    }
    std::set<std::pair<std::string, std::size_t>> ready{};
    for (std::size_t index{0}; index < count; ++index) {
        if (incoming[index].empty()) {
            ready.insert({std::string{activations_[index]->id()}, index});
        }
    }
    std::vector<std::size_t> order{};
    order.reserve(count);
    while (!ready.empty()) {
        const auto [id, index]{*ready.begin()};
        ready.erase(ready.begin());
        order.push_back(index);
        for (const auto &next : outgoing[index]) {
            incoming[next].erase(index);
            if (incoming[next].empty()) {
                ready.insert({std::string{activations_[next]->id()}, next});
            }
        }
    }
    if (order.size() != count) {
        std::string remaining{};
        for (std::size_t index{0}; index < count; ++index) {
            if (!incoming[index].empty()) {
                if (!remaining.empty()) {
                    remaining += ", ";
                }
                remaining += activations_[index]->id();
            }
        }
        return std::unexpected{refrain::make_error(
            refrain::error_code::invalid_argument,
            fmt::format("activation: cyclic submod requirements: {}",
                        remaining))};
    }
    return order;
}

auto activation_manager::order() const -> std::vector<std::string> {
    auto ordered{topological_order()};
    std::vector<std::string> out{};
    if (!ordered) {
        for (const auto &item : activations_) {
            out.emplace_back(item->id());
        }
        std::sort(out.begin(), out.end());
        return out;
    }
    out.reserve(ordered->size());
    for (const auto index : *ordered) {
        out.emplace_back(activations_[index]->id());
    }
    return out;
}

auto activation_manager::find(std::string_view id) const noexcept
    -> const activation * {
    const auto it{std::find_if(activations_.begin(), activations_.end(),
                               [id](const std::unique_ptr<activation> &item) {
                                   return item->id() == id;
                               })};
    return it == activations_.end() ? nullptr : it->get();
}

void activation_manager::abandon() noexcept {
    try {
        for (auto &item : activations_) {
            item->tasks_.abandon();
            item->effect_ids_.clear();
            item->state_ = activation_state::quarantined;
        }
        activations_.clear();
        root_.abandon_effects();
    } catch (...) {
        // cleanup-only: abandonment must not propagate from a noexcept
        // quarantine path; remaining state is released on destruction.
    }
}

auto activation_manager::quarantine_submod(std::string_view id,
                                           std::string_view reason)
    -> refrain::status {
    if (auto checked{root_.check_affinity()}; !checked) {
        return checked;
    }
    for (auto &item : activations_) {
        if (item->id() != id) {
            continue;
        }
        item->quarantine(reason);
        record(*item, activation_state::quarantined, reason);
        return refrain::status_ok();
    }
    return std::unexpected{refrain::make_error(
        refrain::error_code::not_found,
        fmt::format("activation: submod '{}' is not registered", id))};
}

auto activation_manager::run_apply(activation &item, bool quarantine_on_failure)
    -> refrain::status {
    item.set_state(activation_state::rebuilding);
    record(item, activation_state::rebuilding, "resolving requirements");
    if (auto prepared{item.prepare()}; !prepared) {
        auto failure{std::move(prepared.error())};
        if (quarantine_on_failure) {
            item.quarantine(failure.message);
            record(item, activation_state::quarantined, failure.message);
        } else if (item.state() == activation_state::quarantined) {
            record(item, activation_state::quarantined, failure.message);
        } else {
            item.set_state(activation_state::pending);
            record(item, activation_state::pending, failure.message);
        }
        return std::unexpected{std::move(failure)};
    }
    if (auto applied{item.apply_impl(item.config())}; !applied) {
        auto failure{std::move(applied.error())};
        if (quarantine_on_failure) {
            item.quarantine(failure.message);
            record(item, activation_state::quarantined, failure.message);
        } else if (item.state() == activation_state::quarantined) {
            record(item, activation_state::quarantined, failure.message);
        } else {
            item.set_state(activation_state::pending);
            record(item, activation_state::pending, failure.message);
        }
        return std::unexpected{std::move(failure)};
    }
    record(item, activation_state::active,
           fmt::format("generation {}", item.generation()));
    return refrain::status_ok();
}

auto activation_manager::activate() -> refrain::status {
    if (auto checked{root_.check_affinity()}; !checked) {
        return checked;
    }
    auto ordered{topological_order()};
    if (!ordered) {
        return std::unexpected{std::move(ordered.error())};
    }
    refrain::status first{refrain::status_ok()};
    for (const auto index : *ordered) {
        auto &item{*activations_[index]};
        if (item.state() == activation_state::active ||
            item.state() == activation_state::quarantined) {
            continue;
        }
        auto applied{run_apply(item, false)};
        if (!applied && first.has_value()) {
            first = std::move(applied);
        }
    }
    return first;
}

auto activation_manager::activate_pending() -> refrain::status {
    if (auto checked{root_.check_affinity()}; !checked) {
        return checked;
    }
    auto ordered{topological_order()};
    if (!ordered) {
        return std::unexpected{std::move(ordered.error())};
    }
    refrain::status first{refrain::status_ok()};
    for (const auto index : *ordered) {
        auto &item{*activations_[index]};
        if (item.state() != activation_state::pending) {
            continue;
        }
        auto applied{run_apply(item, false)};
        if (!applied && first.has_value()) {
            first = std::move(applied);
        }
    }
    return first;
}

auto activation_manager::affected_by_epoch() const
    -> refrain::result<std::vector<std::size_t>> {
    auto ordered{topological_order()};
    if (!ordered) {
        return std::unexpected{std::move(ordered.error())};
    }
    const auto count{activations_.size()};
    std::vector<std::set<std::size_t>> dependents(count);
    for (std::size_t consumer{0}; consumer < count; ++consumer) {
        for (const auto &requirement :
             activations_[consumer]->descriptor().required) {
            for (std::size_t provider{0}; provider < count; ++provider) {
                if (provider == consumer) {
                    continue;
                }
                const auto &provided{
                    activations_[provider]->descriptor().provides};
                if (std::find(provided.begin(), provided.end(),
                              requirement.service) != provided.end()) {
                    dependents[provider].insert(consumer);
                }
            }
        }
    }
    std::vector<bool> affected(count, false);
    std::queue<std::size_t> pending{};
    for (std::size_t index{0}; index < count; ++index) {
        auto &item{*activations_[index]};
        if (item.state() == activation_state::stopped ||
            item.state() == activation_state::quarantined) {
            continue;
        }
        const auto &bindings{item.bindings()};
        bool changed{bindings.size() != item.descriptor().required.size()};
        for (std::size_t slot{0};
             slot < bindings.size() && slot < item.descriptor().required.size();
             ++slot) {
            if (item.descriptor().required[slot].optional &&
                bindings[slot].handle.epoch == 0) {
                continue;
            }
            const auto current{
                root_.resolve(item.descriptor().required[slot].service,
                              item.descriptor().required[slot].version_range,
                              item.descriptor().required[slot].mode,
                              item.descriptor().required[slot].instance)};
            if (!current ||
                bindings[slot].generation() != current->generation()) {
                changed = true;
                break;
            }
        }
        if (changed) {
            affected[index] = true;
            pending.push(index);
        }
    }
    while (!pending.empty()) {
        const auto current{pending.front()};
        pending.pop();
        for (const auto &dependent : dependents[current]) {
            if (!affected[dependent]) {
                affected[dependent] = true;
                pending.push(dependent);
            }
        }
    }
    std::vector<std::size_t> result{};
    for (const auto index : *ordered) {
        if (affected[index]) {
            result.push_back(index);
        }
    }
    return result;
}

auto activation_manager::commit_epoch(std::uint64_t epoch) -> epoch_report {
    epoch_report report{.epoch = epoch, .published = true};
    if (auto checked{root_.check_affinity()}; !checked) {
        report.errors.push_back(std::move(checked.error()));
        report.published = false;
        last_report_ = report;
        return last_report_;
    }
    if (auto refreshed{root_.refresh_bindings()}; !refreshed) {
        report.errors.push_back(std::move(refreshed.error()));
        report.published = false;
        last_report_ = report;
        return last_report_;
    }
    auto affected{affected_by_epoch()};
    if (!affected) {
        report.errors.push_back(std::move(affected.error()));
        report.published = false;
        last_report_ = report;
        return last_report_;
    }
    if (affected->empty()) {
        last_report_ = report;
        return last_report_;
    }
    // Stop transitive dependents in reverse topological order, unwinding their
    // effects LIFO before the providers they observe are replaced.
    std::set<std::size_t> failed_stop{};
    for (auto it{affected->rbegin()}; it != affected->rend(); ++it) {
        auto &item{*activations_[*it]};
        auto disposal{item.stop()};
        if (disposal.ok()) {
            record(item, activation_state::stopped, "epoch rebuild");
            report.stopped.emplace_back(item.id());
        } else {
            // A failed teardown quarantines the activation whose disposer
            // failed; its dependents still rebuild with the new handles.
            failed_stop.insert(*it);
            record(item, activation_state::quarantined,
                   disposal.errors.front().message);
            report.quarantined.emplace_back(item.id());
            report.published = false;
            for (auto &failure : disposal.errors) {
                report.errors.push_back(std::move(failure));
            }
        }
    }
    // Re-apply in topological order with the new cached handles.
    for (const auto index : *affected) {
        if (failed_stop.contains(index)) {
            continue;
        }
        auto &item{*activations_[index]};
        if (auto applied{run_apply(item, true)}; !applied) {
            report.errors.push_back(std::move(applied.error()));
            report.quarantined.emplace_back(item.id());
            report.published = false;
        } else {
            report.reapplied.emplace_back(item.id());
        }
    }
    last_report_ = report;
    return last_report_;
}

auto activation_manager::retry_quarantined() -> refrain::status {
    if (auto checked{root_.check_affinity()}; !checked) {
        return checked;
    }
    auto ordered{topological_order()};
    if (!ordered) {
        return std::unexpected{std::move(ordered.error())};
    }
    refrain::status first{refrain::status_ok()};
    for (const auto index : *ordered) {
        auto &item{*activations_[index]};
        if (item.state() != activation_state::quarantined) {
            continue;
        }
        auto applied{run_apply(item, true)};
        if (!applied && first.has_value()) {
            first = std::move(applied);
        }
    }
    return first;
}

auto activation_manager::stop(std::string_view id) -> disposal_report {
    disposal_report report{};
    if (auto checked{root_.check_affinity()}; !checked) {
        report.errors.push_back(std::move(checked.error()));
        return report;
    }
    const auto it{std::find_if(activations_.begin(), activations_.end(),
                               [id](const std::unique_ptr<activation> &item) {
                                   return item->id() == id;
                               })};
    if (it == activations_.end()) {
        report.errors.push_back(refrain::make_error(
            refrain::error_code::not_found,
            fmt::format("activation: no submod '{}' declared", id)));
        return report;
    }
    auto &item{**it};
    const auto previous{item.state()};
    report = item.stop();
    if (previous == activation_state::quarantined) {
        return report;
    }
    if (previous == activation_state::stopped) {
        // Stopping an already-stopped activation still drains owned tasks; a
        // new timeout can move it into quarantine and is reported once.
        if (!report.ok() && item.state() == activation_state::quarantined) {
            record(item, activation_state::quarantined,
                   report.errors.front().message);
        }
        return report;
    }
    if (report.ok()) {
        record(item, activation_state::stopped, "unloaded");
    } else {
        record(item, activation_state::quarantined,
               report.errors.front().message);
    }
    return report;
}

auto activation_manager::order_snapshot() const -> std::string {
    std::string out{"activation-order: "};
    const auto names{order()};
    for (std::size_t index{0}; index < names.size(); ++index) {
        if (index != 0) {
            out += ", ";
        }
        out += names[index];
    }
    out += "\nstate-transitions:";
    for (const auto &event : events_) {
        out += fmt::format(" {}:{}", event.submod_id, to_string(event.state));
    }
    out += "\neffects:";
    for (const auto &line : root_.effect_snapshot(true)) {
        out += ' ';
        out += line;
    }
    out += "\ndisposals:";
    for (const auto &entry : root_.disposal_trace()) {
        out += ' ';
        out += entry;
    }
    for (const auto &failure : root_.unwind_report().errors) {
        out += fmt::format(" error={}", failure.message);
    }
    return out;
}

} // namespace montage
