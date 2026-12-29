// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <montage/activation.hpp>
#include <montage/scope.hpp>
#include <montage/submod.hpp>
#include <refrain/app/composition_scope.hpp>
#include <refrain/core/config.hpp>
#include <refrain/core/jobs.hpp>
#include <refrain/mod/manifest.hpp>

#include <boost/ut.hpp>
#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace boost::ut;
using namespace refrain;
using namespace refrain::kernel;
using namespace montage;

template <typename T>
[[nodiscard]] auto code_of(const result<T> &value) -> error_code {
    return value.has_value() ? error_code::success : value.error().code;
}

/// Stage and commit one provider slot, returning the committed generation.
[[nodiscard]] auto
install_provider(service_registry &registry, std::string_view service,
                 std::string_view provider_id, std::string_view version,
                 std::string_view instance = {}) -> std::uint64_t {
    auto serial{registry.add_staged_provider(
        provider_info{.service = std::string{service},
                      .id = std::string{provider_id},
                      .version = std::string{version},
                      .instance = nullptr,
                      .source = "test"})};
    expect(serial.has_value());
    if (!serial) {
        return 0;
    }
    expect(registry.stage_active(*serial, service, instance).has_value());
    auto epoch{registry.commit_epoch()};
    expect(epoch.has_value());
    auto generation{registry.generation(service, instance)};
    expect(generation.has_value());
    return generation.value_or(0);
}

[[nodiscard]] auto make_apply(std::vector<std::string> *log,
                              std::string_view label, std::string_view owner_id,
                              bool should_fail = false,
                              std::vector<registration> *held = nullptr,
                              std::vector<std::string> publish = {})
    -> submod_descriptor::apply_fn {
    return [log, label = std::string{label}, owner_id = std::string{owner_id},
            should_fail, held, publish = std::move(publish)](
               scope &s, std::string_view) -> status {
        if (log != nullptr) {
            log->push_back("apply:" + label);
        }
        if (should_fail) {
            return std::unexpected{
                make_error(error_code::mod_error, "apply failed for " + label)};
        }
        for (const auto &service : publish) {
            if (auto bound{s.bind_current(service)}; !bound) {
                return std::unexpected{std::move(bound.error())};
            }
        }
        if (held != nullptr) {
            held->push_back(s.effect(
                [log, label] {
                    if (log != nullptr) {
                        log->push_back("dispose:" + label);
                    }
                    return status_ok();
                },
                registration_kind::command, label, owner_id));
        } else {
            auto retained{s.retain(s.effect(
                [log, label] {
                    if (log != nullptr) {
                        log->push_back("dispose:" + label);
                    }
                    return status_ok();
                },
                registration_kind::command, label, owner_id))};
            if (!retained) {
                return retained;
            }
        }
        return status_ok();
    };
}

[[nodiscard]] auto requirement(
    std::string_view service, std::string_view range = "^1.0.0",
    contracts::composition_kind mode = contracts::composition_kind::exclusive,
    std::string_view instance = {}) -> service_requirement {
    return service_requirement{.service = std::string{service},
                               .version_range = std::string{range},
                               .mode = mode,
                               .instance = std::string{instance}};
}

suite<"montage/composition-scope"> composition_scope_tests = [] {
    "root and child scopes inherit bindings and allow local overrides"_test =
        [] {
            service_registry registry;
            expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                    "1.2.0") == 1U);
            expect(install_provider(registry, "refrain:beta", "beta@1",
                                    "1.0.0") == 1U);
            scope root{registry, affinity::current(7)};
            expect(root.bind_current("refrain:alpha").has_value());
            expect(root.bind_current("refrain:beta").has_value());

            auto child{root.child("child")};
            expect(child.has_value());
            expect((*child)->affinity().determinism_domain == 7U);
            expect((*child)->resolve("refrain:alpha", "^1.0.0").has_value());
            expect((*child)->resolve("refrain:beta", "^1.0.0").has_value());

            expect(install_provider(registry, "refrain:alpha", "alpha@2",
                                    "2.0.0") == 2U);
            expect((*child)->bind_current("refrain:alpha").has_value());
            auto resolved{(*child)->resolve("refrain:alpha", "^2.0.0")};
            expect(resolved.has_value());
            if (resolved) {
                expect(resolved->version.major == 2U);
                expect(resolved->generation() == 2U);
            }
            // The root still holds its generation-1 binding, which the
            // registry now reports as stale until the scope refreshes it.
            expect(code_of(root.resolve("refrain:alpha", "^1.0.0")) ==
                   error_code::stale);
            expect(root.refresh_bindings().has_value());
            auto from_root{root.resolve("refrain:alpha", "^2.0.0")};
            expect(from_root.has_value());
            if (from_root) {
                expect(from_root->generation() == 2U);
            }
            expect(code_of(root.resolve("refrain:alpha", "^1.0.0")) ==
                   error_code::version_mismatch);
            expect(((root.resolve("refrain:beta", "^2.0.0")).error().code ==
                    error_code::version_mismatch));
        };

    "isolate refuses parent fallback until a local binding exists"_test = [] {
        service_registry registry;
        expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                "1.0.0") == 1U);
        scope root{registry};
        expect(root.bind_current("refrain:alpha").has_value());

        auto isolated{root.isolate("refrain:alpha")};
        expect(isolated.has_value());
        expect((*isolated)->is_isolated("refrain:alpha"));
        auto missing{(*isolated)->resolve("refrain:alpha")};
        expect(!missing.has_value());
        expect(missing.error().code == error_code::not_found);
        expect((*isolated)->bind_current("refrain:alpha").has_value());
        expect((*isolated)->resolve("refrain:alpha", "^1.0.0").has_value());

        auto sibling{root.child("sibling")};
        expect(sibling.has_value());
        expect((*sibling)->resolve("refrain:alpha", "^1.0.0").has_value());
    };

    "missing provider and out-of-domain affinity return error values"_test =
        [] {
            service_registry registry;
            scope root{registry, affinity::current(3)};
            auto missing{root.resolve("refrain:absent")};
            expect(!missing.has_value());
            expect(missing.error().code == error_code::not_found);
            auto stale_bind{
                root.bind(service_binding{.service = "refrain:absent"})};
            expect(!stale_bind.has_value());
            expect(stale_bind.error().code == error_code::stale);

            auto wrong_domain{root.child("other", affinity::current(4))};
            expect(!wrong_domain.has_value());
            expect(wrong_domain.error().code == error_code::invalid_argument);

            status off_thread{status_ok()};
            std::thread worker{[&] { off_thread = root.check_affinity(); }};
            worker.join();
            expect(code_of(off_thread) == error_code::permission_denied);
        };

    "pending activation waits for its required provider"_test = [] {
        service_registry registry;
        scope root{registry};
        activation_manager manager{root};
        auto registered{manager.register_submod(submod_descriptor{
            .id = "com.example.waiter",
            .mod_id = "com.example.waiter",
            .required = {requirement("refrain:alpha")},
            .apply = [](scope &s, std::string_view) -> status {
                auto cached{s.binding(0)};
                if (!cached || cached->service != "refrain:alpha" ||
                    cached->generation() != 1U) {
                    return std::unexpected{make_error(
                        error_code::stale, "apply did not see cached binding")};
                }
                return status_ok();
            }})};
        expect(registered.has_value());

        auto activated{manager.activate()};
        expect(!activated.has_value());
        expect(activated.error().code == error_code::not_found);
        expect(registered.value()->state() == activation_state::pending);
        expect(registered.value()->generation() == 0U);

        expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                "1.0.0") == 1U);
        expect(root.bind_current("refrain:alpha").has_value());
        expect(manager.activate_pending().has_value());
        expect(registered.value()->state() == activation_state::active);
        expect(registered.value()->generation() == 1U);
        expect(registered.value()->bindings().size() == 1U);
        // Cached bindings are exposed to `apply` only, never leaked to hot
        // paths after activation returns.
        expect(code_of(root.binding(0)) == error_code::not_found);
    };

    "epoch commit rebuilds transitive dependents in reverse and forward order"_test =
        [] {
            service_registry registry;
            expect(install_provider(registry, "refrain:provider", "provider@1",
                                    "1.0.0") == 1U);
            expect(install_provider(registry, "com.example:api", "api@1",
                                    "1.0.0") == 1U);
            expect(install_provider(registry, "com.example:a.api", "a.api@1",
                                    "1.0.0") == 1U);
            scope root{registry};
            expect(root.bind_current("refrain:provider").has_value());

            std::vector<std::string> log{};
            activation_manager manager{root};
            auto p{manager.register_submod(submod_descriptor{
                .id = "com.example.provider",
                .mod_id = "com.example.provider",
                .required = {requirement("refrain:provider")},
                .provides = {"com.example:api"},
                .apply = make_apply(&log, "provider", "com.example.provider",
                                    false, nullptr, {"com.example:api"})})};
            auto a{manager.register_submod(submod_descriptor{
                .id = "com.example.a",
                .mod_id = "com.example.a",
                .required = {requirement("com.example:api")},
                .provides = {"com.example:a.api"},
                .apply = make_apply(&log, "a", "com.example.a", false, nullptr,
                                    {"com.example:a.api"})})};
            auto b{manager.register_submod(submod_descriptor{
                .id = "com.example.b",
                .mod_id = "com.example.b",
                .required = {requirement("com.example:a.api")},
                .apply = make_apply(&log, "b", "com.example.b")})};
            auto c{manager.register_submod(submod_descriptor{
                .id = "com.example.c",
                .mod_id = "com.example.c",
                .required = {requirement("com.example:a.api")},
                .apply = make_apply(&log, "c", "com.example.c")})};
            expect(p && a && b && c);
            expect(manager.activate().has_value());
            expect(log == std::vector<std::string>{"apply:provider", "apply:a",
                                                   "apply:b", "apply:c"});

            log.clear();
            expect(install_provider(registry, "refrain:provider", "provider@2",
                                    "1.1.0") == 2U);
            const auto report{manager.commit_epoch(2)};
            expect(report.published);
            expect(report.stopped ==
                   std::vector<std::string>{"com.example.c", "com.example.b",
                                            "com.example.a",
                                            "com.example.provider"});
            expect(report.reapplied ==
                   std::vector<std::string>{"com.example.provider",
                                            "com.example.a", "com.example.b",
                                            "com.example.c"});
            expect(log == std::vector<std::string>{
                              "dispose:c", "dispose:b", "dispose:a",
                              "dispose:provider", "apply:provider", "apply:a",
                              "apply:b", "apply:c"});
        };

    "stale handles and registrations are rejected"_test = [] {
        service_registry registry;
        expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                "1.0.0") == 1U);
        scope root{registry};
        auto bound{root.bind_current("refrain:alpha")};
        expect(bound.has_value());
        auto registration{root.effect([] { return status_ok(); })};
        expect(registration.valid());
        expect(registration.release().has_value());
        expect(code_of(registration.release()) == error_code::stale);

        expect(install_provider(registry, "refrain:alpha", "alpha@2",
                                "1.1.0") == 2U);
        expect(code_of(registry.validate(bound->handle)) == error_code::stale);
        expect(code_of(root.bind(*bound)) == error_code::stale);
        expect(root.refresh_bindings().has_value());
        auto refreshed{root.resolve("refrain:alpha", "^1.0.0")};
        expect(refreshed.has_value());
        if (refreshed) {
            expect(refreshed->generation() == 2U);
        }
        // Registration disposal off the affinity thread is refused.
        auto cross_thread{root.effect([] { return status_ok(); })};
        status refused{status_ok()};
        std::thread worker{[&] { refused = cross_thread.release(); }};
        worker.join();
        expect(code_of(refused) == error_code::permission_denied);
        expect(cross_thread.release().has_value());
    };

    "LIFO disposal records failures without skipping remaining disposers"_test =
        [] {
            service_registry registry;
            scope root{registry};
            std::vector<std::string> order{};
            auto first{root.effect(
                [&] {
                    order.push_back("first");
                    return status_ok();
                },
                registration_kind::command, "first", "sub")};
            auto second{root.effect(
                [&] {
                    order.push_back("second");
                    return std::unexpected{
                        make_error(error_code::io_error, "second failed")};
                },
                registration_kind::listener, "second", "sub")};
            auto third{root.effect(
                [&] {
                    order.push_back("third");
                    return status_ok();
                },
                registration_kind::tick_hook, "third", "sub")};
            expect(first && second && third);
            auto report{root.unwind_all()};
            expect(order ==
                   std::vector<std::string>{"third", "second", "first"});
            expect(report.executed == 2U);
            expect(report.errors.size() == 1U);
            expect(root.unwind_report().errors.size() == 1U);
            expect(code_of(report.result()) == error_code::io_error);
        };

    "quarantined rebuild and failed re-apply never publish a generation"_test =
        [] {
            service_registry registry;
            expect(install_provider(registry, "refrain:provider", "provider@1",
                                    "1.0.0") == 1U);
            expect(install_provider(registry, "com.example:api", "api@1",
                                    "1.0.0") == 1U);
            scope root{registry};
            expect(root.bind_current("refrain:provider").has_value());

            bool allow_dependent{true};
            std::vector<std::string> log{};
            activation_manager manager{root};
            expect(bool(manager.register_submod(submod_descriptor{
                .id = "com.example.provider",
                .mod_id = "com.example.provider",
                .required = {requirement("refrain:provider")},
                .provides = {"com.example:api"},
                .apply = make_apply(&log, "provider", "com.example.provider",
                                    false, nullptr, {"com.example:api"})})));
            expect(bool(manager.register_submod(submod_descriptor{
                .id = "com.example.dependent",
                .mod_id = "com.example.dependent",
                .required = {requirement("com.example:api")},
                .apply = [&](scope &, std::string_view) -> status {
                    log.push_back("apply:dependent");
                    if (!allow_dependent) {
                        return std::unexpected{make_error(
                            error_code::mod_error, "dependent rejected v2")};
                    }
                    return status_ok();
                }})));
            expect(manager.activate().has_value());
            const auto *dependent{manager.find("com.example.dependent")};
            expect(dependent != nullptr);
            expect(dependent->generation() == 1U);

            allow_dependent = false;
            expect(install_provider(registry, "refrain:provider", "provider@2",
                                    "1.1.0") == 2U);
            auto report{manager.commit_epoch(2)};
            expect(!report.published);
            expect(dependent->state() == activation_state::quarantined);
            expect(dependent->generation() == 1U);
            expect(report.quarantined ==
                   std::vector<std::string>{"com.example.dependent"});

            auto retry{manager.retry_quarantined()};
            expect(!retry.has_value());
            expect(dependent->state() == activation_state::quarantined);
            expect(dependent->generation() == 1U);

            allow_dependent = true;
            expect(manager.retry_quarantined().has_value());
            expect(dependent->state() == activation_state::active);
            expect(dependent->generation() == 2U);
        };

    "activation and disposal order snapshot is deterministic"_test = [] {
        const auto run{[] {
            service_registry registry;
            expect(install_provider(registry, "refrain:provider", "p@1",
                                    "1.0.0") == 1U);
            expect(install_provider(registry, "com.example:shared", "shared@1",
                                    "1.0.0") == 1U);
            scope root{registry};
            expect(root.bind_current("refrain:provider").has_value());
            std::vector<std::string> log{};
            activation_manager manager{root};
            // Deliberately register in reverse topological order.
            expect(bool(manager.register_submod(submod_descriptor{
                .id = "com.example.z",
                .mod_id = "com.example.z",
                .required = {requirement("com.example:shared")},
                .apply = make_apply(&log, "z", "com.example.z")})));
            expect(bool(manager.register_submod(submod_descriptor{
                .id = "com.example.b",
                .mod_id = "com.example.b",
                .required = {requirement("com.example:shared")},
                .apply = make_apply(&log, "b", "com.example.b")})));
            expect(bool(manager.register_submod(submod_descriptor{
                .id = "com.example.shared",
                .mod_id = "com.example.shared",
                .required = {requirement("refrain:provider")},
                .provides = {"com.example:shared"},
                .apply = make_apply(&log, "shared", "com.example.shared", false,
                                    nullptr, {"com.example:shared"})})));
            expect(manager.activate().has_value());
            expect(install_provider(registry, "refrain:provider", "p@2",
                                    "1.1.0") == 2U);
            (void)manager.commit_epoch(2);
            return manager.order_snapshot();
        }};
        const auto first{run()};
        const auto second{run()};
        expect(first == second);
        expect(
            first.find("activation-order: com.example.shared, com.example.b, "
                       "com.example.z") == 0U);
        expect(first.find("disposals: command:com.example.z:z "
                          "command:com.example.b:b "
                          "command:com.example.shared:shared") !=
               std::string::npos);
    };

    "dispatch modes preserve order and short-circuit semantics"_test = [] {
        service_registry registry;
        scope root{registry};
        std::vector<std::string> order{};
        auto low{root.register_listener(
            "event", dispatch_mode::emit, 1,
            [&](dispatch_payload &, std::function<status()>) {
                order.push_back("low");
                return status_ok();
            },
            "a")};
        auto high{root.register_listener(
            "event", dispatch_mode::emit, 10,
            [&](dispatch_payload &, std::function<status()>) {
                order.push_back("high");
                return status_ok();
            },
            "b")};
        expect(low && high);
        expect(root.dispatch("event", dispatch_mode::emit).has_value());
        expect(order == std::vector<std::string>{"high", "low"});

        order.clear();
        auto decide{root.register_listener(
            "vote", dispatch_mode::decide, 10,
            [&](dispatch_payload &payload, std::function<status()>) {
                order.push_back("first");
                payload.cancelled = true;
                return status_ok();
            },
            "decider")};
        auto later{root.register_listener(
            "vote", dispatch_mode::decide, 1,
            [&](dispatch_payload &, std::function<status()>) {
                order.push_back("later");
                return status_ok();
            },
            "observer")};
        expect(decide && later);
        expect(root.dispatch("vote", dispatch_mode::decide).has_value());
        expect(order == std::vector<std::string>{"first"});

        order.clear();
        auto pipe{root.register_listener(
            "chain", dispatch_mode::pipeline, 10,
            [&](dispatch_payload &payload, std::function<status()>) {
                payload.number += 2;
                order.push_back("first");
                return status_ok();
            },
            "p1")};
        expect(static_cast<bool>(pipe));
        expect(root.dispatch("chain", dispatch_mode::pipeline, {.number = 40})
                   .has_value());
        expect(order == std::vector<std::string>{"first"});
    };

    "dispatch modes use the registration key, aggregate failures and run parallel handlers on the pool"_test =
        [] {
            service_registry registry;
            scope root{registry};
            std::vector<std::string> order{};

            // Same priority: the registration key `(submod_id, declaration
            // index)` orders "a" before "b" even though "b" registered first;
            // a higher priority still wins over the key.
            auto b{root.register_listener(
                "ordered", dispatch_mode::emit, 5,
                [&](dispatch_payload &, std::function<status()>) {
                    order.push_back("b");
                    return status_ok();
                },
                "b")};
            auto a{root.register_listener(
                "ordered", dispatch_mode::emit, 5,
                [&](dispatch_payload &, std::function<status()>) {
                    order.push_back("a");
                    return status_ok();
                },
                "a")};
            auto high{root.register_listener(
                "ordered", dispatch_mode::emit, 10,
                [&](dispatch_payload &, std::function<status()>) {
                    order.push_back("high");
                    return status_ok();
                },
                "z")};
            expect(b && a && high);
            expect(root.dispatch("ordered", dispatch_mode::emit).has_value());
            expect(order == (std::vector<std::string>{"high", "a", "b"}));

            // Failures aggregate in listener order and a throwing handler is
            // contained without skipping the listeners behind it.
            std::vector<std::string> runs{};
            auto first{root.register_listener(
                "failing", dispatch_mode::emit, 10,
                [&](dispatch_payload &, std::function<status()>) {
                    runs.push_back("first");
                    return std::unexpected{
                        make_error(error_code::permission_denied, "first")};
                },
                "a")};
            auto throwing{root.register_listener(
                "failing", dispatch_mode::emit, 5,
                [&](dispatch_payload &, std::function<status()>) -> status {
                    runs.push_back("throwing");
                    throw std::runtime_error{"scope listener failure"};
                },
                "a")};
            auto second{root.register_listener(
                "failing", dispatch_mode::emit, 1,
                [&](dispatch_payload &, std::function<status()>) {
                    runs.push_back("second");
                    return std::unexpected{
                        make_error(error_code::io_error, "second")};
                },
                "a")};
            expect(first && throwing && second);
            const auto failed{root.dispatch("failing", dispatch_mode::emit)};
            expect(!failed.has_value());
            expect(failed.error().code == error_code::permission_denied);
            expect(failed.error().message.find("first") != std::string::npos);
            expect(failed.error().message.find("second") != std::string::npos);
            expect(runs ==
                   (std::vector<std::string>{"first", "throwing", "second"}));

            // Pipeline returns the final payload through the result overload.
            auto step{root.register_listener(
                "flow", dispatch_mode::pipeline, 10,
                [](dispatch_payload &payload, std::function<status()>) {
                    payload.number += 5;
                    payload.text += "x";
                    return status_ok();
                },
                "a")};
            auto step_two{root.register_listener(
                "flow", dispatch_mode::pipeline, 1,
                [](dispatch_payload &payload, std::function<status()>) {
                    payload.number *= 2;
                    payload.text += "y";
                    return status_ok();
                },
                "a")};
            expect(step && step_two);
            auto flowed{
                root.dispatch_pipeline("flow", {.text = "v", .number = 10})};
            expect(flowed.has_value());
            if (flowed) {
                expect(flowed->number == 30);
                expect(flowed->text == "vxy");
            }

            // Around: not calling next short-circuits the rest; the depth cap
            // rejects a chain longer than the configured limit.
            std::vector<std::string> around_order{};
            auto short_circuit{root.register_listener(
                "wrap", dispatch_mode::around, 10,
                [&](dispatch_payload &, std::function<status()>) {
                    around_order.push_back("short");
                    return status_ok();
                },
                "a")};
            auto never{root.register_listener(
                "wrap", dispatch_mode::around, 1,
                [&](dispatch_payload &, std::function<status()> next) {
                    around_order.push_back("never");
                    return next();
                },
                "a")};
            expect(short_circuit && never);
            expect(root.dispatch("wrap", dispatch_mode::around).has_value());
            expect(around_order == (std::vector<std::string>{"short"}));
            root.set_max_around_depth(1);
            const auto too_deep{root.dispatch("wrap", dispatch_mode::around)};
            expect(!too_deep.has_value());
            expect(too_deep.error().code == error_code::unsupported);
            root.set_max_around_depth(montage::max_around_depth);

            // Parallel: handlers run on the attached job pool and failures
            // merge in listener order, not completion order.
            refrain::core::jobs::executor pool{2};
            root.set_job_executor(&pool);
            const auto caller{std::this_thread::get_id()};
            std::atomic<int> worker_calls{0};
            auto p0{root.register_listener(
                "fan", dispatch_mode::parallel, 10,
                [&](dispatch_payload &, std::function<status()>) {
                    if (std::this_thread::get_id() != caller) {
                        worker_calls.fetch_add(1, std::memory_order_relaxed);
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds{10});
                    return std::unexpected{
                        make_error(error_code::io_error, "p0")};
                },
                "a")};
            auto p1{root.register_listener(
                "fan", dispatch_mode::parallel, 5,
                [&](dispatch_payload &, std::function<status()>) {
                    return std::unexpected{
                        make_error(error_code::permission_denied, "p1")};
                },
                "a")};
            expect(p0 && p1);
            const auto merged{root.dispatch("fan", dispatch_mode::parallel)};
            expect(!merged.has_value());
            expect(merged.error().code == error_code::io_error);
            expect(merged.error().message == "p0; p1");
            expect(worker_calls.load(std::memory_order_relaxed) > 0);

            // Listener budget: dispatch rejects before running any handler.
            root.set_max_listeners_per_dispatch(1);
            auto budget_calls{0};
            auto over_a{root.register_listener(
                "budget", dispatch_mode::emit, 10,
                [&](dispatch_payload &, std::function<status()>) {
                    ++budget_calls;
                    return status_ok();
                },
                "a")};
            auto over_b{root.register_listener(
                "budget", dispatch_mode::emit, 5,
                [&](dispatch_payload &, std::function<status()>) {
                    ++budget_calls;
                    return status_ok();
                },
                "a")};
            expect(over_a && over_b);
            const auto rejected{root.dispatch("budget", dispatch_mode::emit)};
            expect(!rejected.has_value());
            expect(rejected.error().code == error_code::unsupported);
            expect(budget_calls == 0);
            root.set_max_listeners_per_dispatch(
                refrain::core::events::default_max_listeners_per_dispatch);

            // Mutation during dispatch: a listener removed by an earlier
            // handler is skipped immediately; a listener added during the
            // dispatch receives the next one.
            std::vector<std::string> mutation{};
            registration *victim_ptr{nullptr};
            auto victim{root.register_listener(
                "mutate", dispatch_mode::emit, 5,
                [&](dispatch_payload &, std::function<status()>) {
                    mutation.push_back("victim");
                    return status_ok();
                },
                "b")};
            victim_ptr = &victim;
            auto adder{root.register_listener(
                "mutate", dispatch_mode::emit, 10,
                [&](dispatch_payload &, std::function<status()>) {
                    mutation.push_back("adder");
                    if (victim_ptr != nullptr) {
                        (void)victim_ptr->release();
                        victim_ptr = nullptr;
                    }
                    return status_ok();
                },
                "a")};
            expect(adder && victim);
            expect(root.dispatch("mutate", dispatch_mode::emit).has_value());
            expect(mutation == (std::vector<std::string>{"adder"}));
        };

    "listeners added during a dispatch run on the next dispatch"_test = [] {
        service_registry registry;
        scope root{registry};
        std::vector<std::string> order{};
        std::optional<registration> added{};
        auto first{root.register_listener(
            "event", dispatch_mode::emit, 10,
            [&](dispatch_payload &, std::function<status()>) {
                order.push_back("first");
                if (!added.has_value()) {
                    added.emplace(root.register_listener(
                        "event", dispatch_mode::emit, 5,
                        [&](dispatch_payload &, std::function<status()>) {
                            order.push_back("added");
                            return status_ok();
                        },
                        "a"));
                }
                return status_ok();
            },
            "a")};
        expect(static_cast<bool>(first));
        expect(root.dispatch("event", dispatch_mode::emit).has_value());
        expect(order == std::vector<std::string>{"first"});
        order.clear();
        expect(root.dispatch("event", dispatch_mode::emit).has_value());
        expect(order == (std::vector<std::string>{"first", "added"}));
    };

    "manifest declares submod descriptors and defaults to one with the mod id"_test =
        [] {
            const auto bare{
                mod::parse_mod_manifest(*core::config::document::parse_text(
                    "[mod]\nid = \"com.example.demo\"\nversion = \"1.0.0\"\n"
                    "abi = 1\n"))};
            expect(bare.has_value());
            if (bare) {
                expect(bare->submods.empty());
                expect(montage::default_submod_descriptor(bare->common.id).id ==
                       "com.example.demo");
            }
            const auto declared{
                mod::parse_mod_manifest(*core::config::document::parse_text(
                    "[mod]\nid = \"com.example.demo\"\nversion = \"1.0.0\"\n"
                    "abi = 1\n\n"
                    "[submods.commands]\n"
                    "config = "
                    "\"schema/protocol/777/handshake_serverbound.rsc\"\n"
                    "provides = [\"com.example:commands\"]\n"
                    "[submods.commands.requires.\"refrain:commands\"]\n"
                    "version = \"^1.0.0\"\n"
                    "mode = \"chain\"\n"))};
            expect(declared.has_value());
            if (declared) {
                expect(declared->submods.size() == 1U);
                const auto &submod{declared->submods.front()};
                expect(submod.id == "com.example.demo:commands");
                expect(submod.mod_id == "com.example.demo");
                expect(submod.config_schema ==
                       "schema/protocol/777/handshake_serverbound.rsc");
                expect(submod.provides ==
                       std::vector<std::string>{"com.example:commands"});
                expect(submod.required.size() == 1U);
                if (!submod.required.empty()) {
                    expect(submod.required[0].service == "refrain:commands");
                    expect(submod.required[0].version_range == "^1.0.0");
                    expect(submod.required[0].mode ==
                           contracts::composition_kind::chain);
                }
            }
            const auto retired_mode{
                mod::parse_mod_manifest(*core::config::document::parse_text(
                    "[mod]\nid = \"com.example.demo\"\nversion = \"1.0.0\"\n"
                    "abi = 1\n\n"
                    "[submods.commands.requires.\"refrain:commands\"]\n"
                    "version = \"^1.0.0\"\n"
                    "mode = \"registry\"\n"))};
            expect(!retired_mode.has_value());
            const auto bad{
                mod::parse_mod_manifest(*core::config::document::parse_text(
                    "[mod]\nid = \"com.example.demo\"\nversion = \"1.0.0\"\n"
                    "abi = 1\n\n"
                    "[submods.bad.requires.\"refrain:alpha\"]\n"
                    "version = \"not-a-range\"\n"))};
            expect(!bad.has_value());
        };

    "effect frames and all registration surfaces unwind LIFO and reject cross-scope transfer"_test =
        [] {
            service_registry registry;
            scope root{registry};
            std::vector<std::string> order{};
            auto composite{root.effect(
                [&](scope &s) -> status {
                    auto a{s.effect(
                        [&] {
                            order.push_back("a");
                            return status_ok();
                        },
                        registration_kind::tick_hook, "tick", "frame")};
                    auto b{s.register_schedule(
                        "autosave", std::chrono::milliseconds{50},
                        [&](dispatch_payload &, std::function<status()>) {
                            order.push_back("autosave");
                            return status_ok();
                        },
                        "frame")};
                    if (!a || !b) {
                        return std::unexpected{*a.failure()};
                    }
                    if (auto retained{s.retain(std::move(a))}; !retained) {
                        return retained;
                    }
                    return s.retain(std::move(b));
                },
                registration_kind::listener, "frame", "frame")};
            expect(static_cast<bool>(composite));
            expect(root.register_provider_slot("com.example:slot", "primary",
                                               service_binding{}, "frame")
                       .failed());
            auto entry{root.register_registry_entry("commands", "say",
                                                    "payload", "frame")};
            auto observer{root.register_session_observer(
                "join", 5,
                [&](dispatch_payload &, std::function<status()>) {
                    return status_ok();
                },
                "frame")};
            auto script{root.register_script_export("api", "v1", "frame")};
            expect(static_cast<bool>(entry));
            expect(static_cast<bool>(observer));
            expect(static_cast<bool>(script));
            expect(root.adopt(std::move(entry)).has_value());

            auto child{root.child("child")};
            expect(child.has_value());
            auto foreign{(*child)->effect([] { return status_ok(); })};
            expect(code_of(root.adopt(std::move(foreign))) ==
                   error_code::invalid_argument);

            expect(composite.release().has_value());
            expect(order == std::vector<std::string>{"a"});
        };

    "composition root mounts built-in console commands and external mod activations"_test =
        [] {
            service_registry registry;
            expect(install_provider(registry, "refrain:provider", "p@1",
                                    "1.0.0") == 1U);
            app::composition_scope composed{registry};
            std::string received{};
            auto mounted{composed.mount_builtin(
                "refrain.server.vanilla:console", "refrain.server.vanilla",
                [&](scope &s, std::string_view) -> status {
                    auto reg{s.register_command(
                        "console",
                        [&](std::string_view line) {
                            received = std::string{line};
                            return status_ok();
                        },
                        "refrain.server.vanilla:console")};
                    if (!reg) {
                        return std::unexpected{*reg.failure()};
                    }
                    return s.retain(std::move(reg));
                })};
            expect(mounted.has_value());
            expect(composed.activate().has_value());
            expect(composed.root()
                       .dispatch_command("console", "help")
                       .has_value());
            expect(received == "help");

            mod::loaded_mod external{};
            external.id = "com.example.external";
            external.version = "1.0.0";
            external.external = true;
            external.loader = "native";
            external.provided_slots.push_back(
                mod::provided_slot{.service = "com.example:feature"});
            expect(composed
                       .mount_external_mods(
                           std::span<const mod::loaded_mod>{&external, 1})
                       .has_value());
            expect(composed.activate().has_value());
            const auto *activation{
                composed.activations().find("com.example.external")};
            expect(activation != nullptr);
            if (activation != nullptr) {
                expect(activation->state() == activation_state::active);
                expect(activation->descriptor().provides ==
                       std::vector<std::string>{"com.example:feature"});
            }
            expect(composed.snapshot().find(
                       "refrain.server.vanilla:console:active") !=
                   std::string::npos);

            auto parsed{
                mod::parse_mod_manifest(*core::config::document::parse_text(
                    "[mod]\nid = \"com.example.parsed\"\nversion = "
                    "\"1.0.0\"\nabi = 1\n\n[submods.commands]\nprovides = "
                    "[\"com.example:parsed.commands\"]\n"))};
            expect(parsed.has_value());
            if (parsed) {
                expect(parsed->submods.size() == 1U);
                parsed->submods.front().apply = [](scope &, std::string_view) {
                    return status_ok();
                };
                expect(composed.mount_submods(parsed->submods).has_value());
            }
        };

    "throwing callbacks are captured as error values without terminating"_test =
        [] {
            service_registry registry;
            scope root{registry};
            std::vector<std::string> order{};
            auto throwing{root.effect(
                [&]() -> status {
                    order.push_back("throwing");
                    throw std::runtime_error("disposer failure");
                },
                registration_kind::command, "bad", "owner")};
            auto trailing{root.effect(
                [&] {
                    order.push_back("trailing");
                    return status_ok();
                },
                registration_kind::command, "good", "owner")};
            expect(code_of(trailing.release()) == error_code::success);
            expect(code_of(throwing.release()) == error_code::unknown);
            expect(order == std::vector<std::string>{"trailing", "throwing"});
            expect(root.unwind_report().errors.size() == 1U);

            {
                auto destructor_throw{root.effect(
                    []() -> status {
                        throw std::runtime_error("destructor disposer failure");
                    },
                    registration_kind::command, "dtor", "owner")};
                (void)destructor_throw;
            }
            expect(root.unwind_report().errors.size() == 2U);

            auto failed_setup{root.effect(
                [](scope &) -> status {
                    throw std::runtime_error("setup failure");
                },
                registration_kind::listener, "setup", "owner")};
            expect(failed_setup.failed());
            expect(code_of(failed_setup.release()) == error_code::unknown);

            // A child released during setup is not a spurious stale error on
            // composite disposal.
            auto composite{root.effect([&](scope &s) -> status {
                auto child{s.effect(
                    [&] {
                        order.push_back("child");
                        return status_ok();
                    },
                    registration_kind::tick_hook, "child", "owner")};
                if (!child) {
                    return std::unexpected{*child.failure()};
                }
                return child.release();
            })};
            expect(static_cast<bool>(composite));
            expect(composite.release().has_value());
        };

    "provider slot registration restores or removes its binding on disposal"_test =
        [] {
            service_registry registry;
            expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                    "1.0.0") == 1U);
            expect(install_provider(registry, "refrain:beta", "beta@1",
                                    "1.0.0") == 1U);
            scope root{registry};
            auto alpha{root.bind_current("refrain:alpha")};
            auto beta{root.bind_current("refrain:beta")};
            expect(alpha.has_value() && beta.has_value());

            service_binding override{*alpha};
            override.service = "refrain:beta";
            auto slot{root.register_provider_slot("refrain:beta", {}, override,
                                                  "owner")};
            expect(static_cast<bool>(slot));
            auto during{root.resolve("refrain:beta", "^1.0.0")};
            expect(during.has_value());
            if (during) {
                expect(during->handle.provider.id == "alpha@1");
            }
            expect(slot.release().has_value());
            auto restored{root.resolve("refrain:beta", "^1.0.0")};
            expect(restored.has_value());
            if (restored) {
                expect(restored->handle.provider.id == "beta@1");
            }

            service_binding gamma{*alpha};
            gamma.service = "refrain:gamma";
            auto fresh{root.register_provider_slot("refrain:gamma", {}, gamma,
                                                   "owner")};
            expect(static_cast<bool>(fresh));
            expect(root.resolve("refrain:gamma").has_value());
            expect(fresh.release().has_value());
            expect(code_of(root.resolve("refrain:gamma")) ==
                   error_code::not_found);
        };

    "duplicate submod ids are rejected and activations dispose only their own effects"_test =
        [] {
            service_registry registry;
            scope root{registry};
            std::vector<std::string> log{};
            activation_manager manager{root};
            auto first{manager.register_submod(submod_descriptor{
                .id = "com.example.shared:a",
                .mod_id = "com.example.shared",
                .declaration_index = 0,
                .apply = make_apply(&log, "first", "common")})};
            expect(first.has_value());
            auto duplicate{manager.register_submod(submod_descriptor{
                .id = "com.example.shared:a",
                .mod_id = "com.example.shared",
                .declaration_index = 1,
                .apply = make_apply(&log, "duplicate", "common")})};
            expect(!duplicate.has_value());
            expect(duplicate.error().code == error_code::already_exists);
            auto second{manager.register_submod(submod_descriptor{
                .id = "com.example.shared:b",
                .mod_id = "com.example.shared",
                .declaration_index = 2,
                .apply = make_apply(&log, "second", "common")})};
            expect(second.has_value());
            expect(manager.activate().has_value());
            expect(log ==
                   std::vector<std::string>{"apply:first", "apply:second"});
            expect(first.value()->effect_ids().size() == 1U);
            expect(second.value()->effect_ids().size() == 1U);
            expect(first.value()->effect_ids()[0] !=
                   second.value()->effect_ids()[0]);

            (void)first.value()->stop();
            expect(log == std::vector<std::string>{
                              "apply:first", "apply:second", "dispose:first"});
            expect(root.effect_snapshot().size() == 1U);
            expect(root.effect_snapshot()[0] == "command:common:second");
        };

    "tick hooks, session observers and schedules dispatch in order and "
    "release cleanly"_test = [] {
        service_registry registry;
        scope root{registry};
        std::vector<std::string> order{};
        const auto handler = [&order](std::string label) {
            return [&order, label = std::move(label)](
                       dispatch_payload &, std::function<status()>) -> status {
                order.push_back(label);
                return status_ok();
            };
        };
        auto low{root.register_tick_hook("phase", 1, handler("low"), "a")};
        auto high{root.register_tick_hook("phase", 10, handler("high"), "b")};
        expect(low && high);
        expect(root.dispatch_tick_hook("phase").has_value());
        expect(order == std::vector<std::string>{"high", "low"});
        order.clear();
        expect(low.release().has_value());
        expect(root.dispatch_tick_hook("phase").has_value());
        expect(order == std::vector<std::string>{"high"});

        auto later{
            root.register_session_observer("join", 2, handler("later"), "a")};
        auto first{
            root.register_session_observer("join", 5, handler("first"), "b")};
        expect(later && first);
        order.clear();
        expect(root.dispatch_session_observer("join").has_value());
        expect(order == std::vector<std::string>{"first", "later"});

        auto schedule{root.register_schedule("autosave",
                                             std::chrono::milliseconds{100},
                                             handler("schedule"), "a")};
        expect(static_cast<bool>(schedule));
        order.clear();
        expect(root.dispatch_schedule("autosave").has_value());
        expect(order == std::vector<std::string>{"schedule"});
        expect(schedule.release().has_value());
        order.clear();
        expect(root.dispatch_schedule("autosave").has_value());
        expect(order.empty());
        expect(root.effect_snapshot().size() == 3U);
    };

    "failed teardown during an epoch rebuild quarantines only the affected "
    "activation"_test = [] {
        service_registry registry;
        expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                "1.0.0") == 1U);
        scope root{registry};
        expect(root.bind_current("refrain:alpha").has_value());
        activation_manager manager{root};
        bool fail_once{true};
        auto failing_apply = [&fail_once](scope &s,
                                          std::string_view) -> status {
            auto effect{s.effect(
                [&fail_once]() -> status {
                    if (fail_once) {
                        fail_once = false;
                        return std::unexpected{make_error(
                            error_code::mod_error, "teardown failed for a")};
                    }
                    return status_ok();
                },
                registration_kind::command, "a", "com.example.a")};
            if (!effect) {
                return std::unexpected{*effect.failure()};
            }
            return s.retain(std::move(effect));
        };
        auto healthy_apply = [](scope &s, std::string_view) -> status {
            auto effect{s.effect([]() -> status { return status_ok(); },
                                 registration_kind::command, "b",
                                 "com.example.b")};
            if (!effect) {
                return std::unexpected{*effect.failure()};
            }
            return s.retain(std::move(effect));
        };
        auto untouched_apply = [](scope &s, std::string_view) -> status {
            auto effect{s.effect([]() -> status { return status_ok(); },
                                 registration_kind::command, "c",
                                 "com.example.c")};
            if (!effect) {
                return std::unexpected{*effect.failure()};
            }
            return s.retain(std::move(effect));
        };
        expect(bool(manager.register_submod(
            submod_descriptor{.id = "com.example.a",
                              .mod_id = "com.example.a",
                              .required = {requirement("refrain:alpha")},
                              .apply = failing_apply})));
        expect(bool(manager.register_submod(
            submod_descriptor{.id = "com.example.b",
                              .mod_id = "com.example.b",
                              .required = {requirement("refrain:alpha")},
                              .apply = healthy_apply})));
        expect(bool(manager.register_submod(
            submod_descriptor{.id = "com.example.c",
                              .mod_id = "com.example.c",
                              .apply = untouched_apply})));
        expect(manager.activate().has_value());
        expect(root.effect_snapshot().size() == 3U);

        expect(install_provider(registry, "refrain:alpha", "alpha@2",
                                "1.0.0") == 2U);
        const auto report{manager.commit_epoch(2)};
        expect(!report.published);
        expect(report.quarantined == std::vector<std::string>{"com.example.a"});
        expect(report.stopped == std::vector<std::string>{"com.example.b"});
        expect(report.reapplied == std::vector<std::string>{"com.example.b"});
        expect(report.errors.size() == 1U);
        expect(manager.find("com.example.a")->state() ==
               activation_state::quarantined);
        expect(manager.find("com.example.b")->state() ==
               activation_state::active);
        expect(manager.find("com.example.c")->state() ==
               activation_state::active);
        expect(root.effect_snapshot().size() == 2U);

        expect(manager.retry_quarantined().has_value());
        expect(manager.find("com.example.a")->state() ==
               activation_state::active);
        expect(root.effect_snapshot().size() == 3U);
    };

    "stopping one activation with a failing disposer quarantines only that "
    "activation"_test = [] {
        service_registry registry;
        scope root{registry};
        activation_manager manager{root};
        auto failing_apply = [](scope &s, std::string_view) -> status {
            auto effect{s.effect(
                []() -> status {
                    return std::unexpected{make_error(error_code::mod_error,
                                                      "teardown failed for a")};
                },
                registration_kind::command, "a", "com.example.a")};
            if (!effect) {
                return std::unexpected{*effect.failure()};
            }
            return s.retain(std::move(effect));
        };
        auto healthy_apply = [](scope &s, std::string_view) -> status {
            auto effect{s.effect([]() -> status { return status_ok(); },
                                 registration_kind::command, "b",
                                 "com.example.b")};
            if (!effect) {
                return std::unexpected{*effect.failure()};
            }
            return s.retain(std::move(effect));
        };
        expect(bool(manager.register_submod(
            submod_descriptor{.id = "com.example.a",
                              .mod_id = "com.example.a",
                              .apply = failing_apply})));
        expect(bool(manager.register_submod(
            submod_descriptor{.id = "com.example.b",
                              .mod_id = "com.example.b",
                              .apply = healthy_apply})));
        expect(manager.activate().has_value());
        expect(root.effect_snapshot().size() == 2U);

        const auto report{manager.stop("com.example.a")};
        expect(!report.ok());
        expect(manager.find("com.example.a")->state() ==
               activation_state::quarantined);
        expect(manager.find("com.example.b")->state() ==
               activation_state::active);
        expect(root.effect_snapshot().size() == 1U);
        expect(root.effect_snapshot()[0] == "command:com.example.b:b");

        expect(manager.stop("com.example.b").ok());
        expect(manager.find("com.example.b")->state() ==
               activation_state::stopped);
        const auto unknown{manager.stop("com.example.absent")};
        expect(!unknown.ok());
        if (!unknown.ok()) {
            expect(unknown.errors.front().code == error_code::not_found);
        }
    };

    "quarantining an active activation still unwinds its effects on stop"_test =
        [] {
            service_registry registry;
            scope root{registry};
            activation_manager manager{root};
            bool disposed{false};
            auto registered{manager.register_submod(submod_descriptor{
                .id = "com.example.q",
                .mod_id = "com.example.q",
                .apply = [&disposed](scope &s, std::string_view) -> status {
                    auto effect{s.effect(
                        [&disposed]() -> status {
                            disposed = true;
                            return status_ok();
                        },
                        registration_kind::command, "q", "com.example.q")};
                    if (!effect) {
                        return std::unexpected{*effect.failure()};
                    }
                    return s.retain(std::move(effect));
                }})};
            expect(registered.has_value());
            if (!registered) {
                return;
            }
            auto *activation{*registered};
            expect(manager.activate().has_value());
            expect(root.effect_snapshot().size() == 1U);
            activation->quarantine("operator quarantine");
            expect(activation->state() == activation_state::quarantined);
            expect(!disposed);
            const auto report{manager.stop("com.example.q")};
            expect(report.ok());
            expect(disposed);
            expect(root.effect_snapshot().empty());
            expect(activation->state() == activation_state::quarantined);
        };

    "manager destruction unwinds an activation quarantined while active"_test =
        [] {
            bool disposed{false};
            {
                service_registry registry;
                scope root{registry};
                activation_manager manager{root};
                auto registered{manager.register_submod(submod_descriptor{
                    .id = "com.example.q2",
                    .mod_id = "com.example.q2",
                    .apply = [&disposed](scope &s, std::string_view) -> status {
                        auto effect{s.effect(
                            [&disposed]() -> status {
                                disposed = true;
                                return status_ok();
                            },
                            registration_kind::command, "q2",
                            "com.example.q2")};
                        if (!effect) {
                            return std::unexpected{*effect.failure()};
                        }
                        return s.retain(std::move(effect));
                    }})};
                expect(registered.has_value());
                if (!registered) {
                    return;
                }
                expect(manager.activate().has_value());
                (*registered)->quarantine("operator quarantine");
                expect((*registered)->state() == activation_state::quarantined);
                expect(!disposed);
            }
            expect(disposed);
        };

    "a per-world binding is rejected outside a world scope"_test = [] {
        const std::array<contract_rule, 2> rules{{
            contract_rule{.service = "refrain:world.chunk",
                          .kind = contract_scope::per_world},
            contract_rule{.service = "refrain:session.metrics",
                          .kind = contract_scope::per_session},
        }};
        contract_catalog catalog{rules};
        service_registry registry;
        expect(install_provider(registry, "refrain:world.chunk", "chunk@1",
                                "1.0.0") == 1U);
        expect(install_provider(registry, "refrain:session.metrics",
                                "metrics@1", "1.0.0") == 1U);
        scope root{registry, affinity::current(), &catalog};
        // The server scope rejects both scoped services at binding,
        // resolution and isolation before any registry lookup.
        expect(code_of(root.bind_current("refrain:world.chunk")) ==
               error_code::permission_denied);
        expect(code_of(root.bind_current("refrain:session.metrics")) ==
               error_code::permission_denied);
        expect(code_of(root.resolve("refrain:world.chunk", "^1.0.0")) ==
               error_code::permission_denied);
        expect(code_of(root.resolve("refrain:session.metrics", "^1.0.0")) ==
               error_code::permission_denied);
        expect(code_of(root.isolate("refrain:world.chunk")) ==
               error_code::permission_denied);
        // A world scope accepts the per-world service and still rejects the
        // per-session one.
        auto world{root.world("overworld")};
        expect(world.has_value());
        if (!world) {
            return;
        }
        expect((*world)->bind_current("refrain:world.chunk").has_value());
        expect(code_of((*world)->bind_current("refrain:session.metrics")) ==
               error_code::permission_denied);
        expect(
            code_of((*world)->resolve("refrain:session.metrics", "^1.0.0")) ==
            error_code::permission_denied);
        expect(code_of((*world)->isolate("refrain:session.metrics")) ==
               error_code::permission_denied);
        // An isolated per-world lookup starts unbound and never falls back to
        // the parent world scope until the isolated child binds its own slot.
        auto isolated_world{(*world)->isolate("refrain:world.chunk")};
        expect(isolated_world.has_value());
        if (isolated_world) {
            expect((*isolated_world)->domain() == scope_domain::world);
            expect(code_of((*isolated_world)
                               ->resolve("refrain:world.chunk", "^1.0.0")) ==
                   error_code::not_found);
            expect((*isolated_world)
                       ->bind_current("refrain:world.chunk")
                       .has_value());
            expect((*isolated_world)
                       ->resolve("refrain:world.chunk", "^1.0.0")
                       .has_value());
        }
        // The session scope is the mirror image.
        auto session{root.session("player-1")};
        expect(session.has_value());
        if (!session) {
            return;
        }
        expect((*session)->bind_current("refrain:session.metrics").has_value());
        expect(code_of((*session)->bind_current("refrain:world.chunk")) ==
               error_code::permission_denied);
        expect(code_of((*session)->resolve("refrain:world.chunk", "^1.0.0")) ==
               error_code::permission_denied);
        auto isolated_session{(*session)->isolate("refrain:session.metrics")};
        expect(isolated_session.has_value());
        if (isolated_session) {
            expect((*isolated_session)->domain() == scope_domain::session);
            expect(code_of((*isolated_session)
                               ->resolve("refrain:session.metrics",
                                         "^1.0.0")) == error_code::not_found);
            expect((*isolated_session)
                       ->bind_current("refrain:session.metrics")
                       .has_value());
        }
    };

    "world and session scopes are children of the server scope"_test = [] {
        service_registry registry;
        contract_catalog catalog{};
        scope root{registry, affinity::current(), &catalog};
        expect(root.domain() == scope_domain::server);
        auto world{root.world("overworld")};
        auto session{root.session("player-1")};
        expect(world.has_value());
        expect(session.has_value());
        if (!world || !session) {
            return;
        }
        expect((*world)->domain() == scope_domain::world);
        expect((*session)->domain() == scope_domain::session);
        expect(root.find_child("overworld").get() == world->get());
        expect(root.find_child("player-1").get() == session->get());
        expect(root.find_child("absent") == nullptr);
        // A derived child inherits its parent's domain, so a world scope
        // never spawns another world or session scope.
        auto world_child{(*world)->child("worker")};
        expect(world_child.has_value());
        if (!world_child) {
            return;
        }
        expect((*world_child)->domain() == scope_domain::world);
        expect(code_of((*world_child)->world("nested")) ==
               error_code::invalid_argument);
        expect(code_of((*world_child)->session("nested")) ==
               error_code::invalid_argument);
        // A non-root child of the server scope cannot create world or session
        // scopes either: those are direct children of the server scope only.
        auto server_child{root.child("derived")};
        expect(server_child.has_value());
        if (server_child) {
            expect(code_of((*server_child)->world("nested")) ==
                   error_code::invalid_argument);
            expect(code_of((*server_child)->session("nested")) ==
                   error_code::invalid_argument);
        }
        // A world or session name identifies one scope and cannot repeat.
        expect(code_of(root.world("overworld")) == error_code::already_exists);
        expect(code_of(root.session("player-1")) == error_code::already_exists);
        // An affinity override may name another thread but stays inside the
        // determinism domain.
        auto foreign{root.world("foreign", affinity{std::thread::id{}, 99})};
        expect(code_of(foreign) == error_code::invalid_argument);
    };

    "a non-isolatable service cannot be isolated"_test = [] {
        const std::array<contract_rule, 2> rules{{
            contract_rule{.service = "refrain:host.core",
                          .kind = contract_scope::global,
                          .isolatable = false},
            contract_rule{.service = "refrain:data.packs",
                          .kind = contract_scope::global,
                          .isolatable = true},
        }};
        contract_catalog catalog{rules};
        service_registry registry;
        scope root{registry, affinity::current(), &catalog};
        expect(code_of(root.isolate("refrain:host.core")) ==
               error_code::permission_denied);
        // A service missing from the catalog stays isolatable.
        expect(root.isolate("refrain:unknown").has_value());
        expect(root.isolate("refrain:data.packs").has_value());
    };

    "per-world and per-session providers coexist and rebuild independently"_test =
        [] {
            const std::array<contract_rule, 2> rules{{
                contract_rule{.service = "refrain:world.chunk",
                              .kind = contract_scope::per_world},
                contract_rule{.service = "refrain:session.metrics",
                              .kind = contract_scope::per_session},
            }};
            contract_catalog catalog{rules};
            service_registry registry;
            expect(install_provider(registry, "refrain:world.chunk", "chunk@1",
                                    "1.0.0") == 1U);
            expect(install_provider(registry, "refrain:session.metrics",
                                    "metrics@1", "1.0.0") == 1U);
            scope root{registry, affinity::current(), &catalog};
            auto overworld{root.world("overworld")};
            auto nether{root.world("nether")};
            auto session{root.session("player-1")};
            expect(overworld.has_value());
            expect(nether.has_value());
            expect(session.has_value());
            if (!overworld || !nether || !session) {
                return;
            }
            expect(
                (*overworld)->bind_current("refrain:world.chunk").has_value());
            expect((*nether)->bind_current("refrain:world.chunk").has_value());
            expect((*session)
                       ->bind_current("refrain:session.metrics")
                       .has_value());

            const auto recorder = [](std::vector<int> *generations) {
                return [generations](scope &s, std::string_view) -> status {
                    const auto cached{s.binding(0)};
                    if (!cached) {
                        return std::unexpected{
                            make_error(error_code::stale,
                                       "apply did not see a cached binding")};
                    }
                    generations->push_back(
                        static_cast<int>(cached->generation()));
                    return status_ok();
                };
            };
            std::vector<int> overworld_generations{};
            std::vector<int> nether_generations{};
            std::vector<int> session_generations{};
            activation_manager overworld_manager{**overworld};
            activation_manager nether_manager{**nether};
            activation_manager session_manager{**session};
            expect(bool(overworld_manager.register_submod(submod_descriptor{
                .id = "com.example.overworld",
                .mod_id = "com.example.overworld",
                .required = {requirement("refrain:world.chunk")},
                .apply = recorder(&overworld_generations)})));
            expect(bool(nether_manager.register_submod(submod_descriptor{
                .id = "com.example.nether",
                .mod_id = "com.example.nether",
                .required = {requirement("refrain:world.chunk")},
                .apply = recorder(&nether_generations)})));
            expect(bool(session_manager.register_submod(submod_descriptor{
                .id = "com.example.metrics",
                .mod_id = "com.example.metrics",
                .required = {requirement("refrain:session.metrics")},
                .apply = recorder(&session_generations)})));
            expect(overworld_manager.activate().has_value());
            expect(nether_manager.activate().has_value());
            expect(session_manager.activate().has_value());
            expect(overworld_generations == std::vector<int>{1});
            expect(nether_generations == std::vector<int>{1});
            expect(session_generations == std::vector<int>{1});

            // Replace the chunk provider; only the overworld scope commits
            // the new epoch, so the nether scope keeps its generation-1
            // binding and stays active until it commits on its own schedule.
            expect(install_provider(registry, "refrain:world.chunk", "chunk@2",
                                    "1.0.0") == 2U);
            const auto overworld_report{overworld_manager.commit_epoch(2)};
            expect(overworld_report.published);
            expect(overworld_report.reapplied ==
                   std::vector<std::string>{"com.example.overworld"});
            expect(overworld_generations == std::vector<int>{1, 2});
            auto *nether_activation{nether_manager.find("com.example.nether")};
            expect(nether_activation != nullptr);
            if (nether_activation == nullptr) {
                return;
            }
            expect(nether_activation->state() == activation_state::active);
            expect(nether_activation->bindings().size() == 1U);
            expect(nether_activation->bindings()[0].generation() == 1U);
            expect(nether_generations == std::vector<int>{1});

            // The nether scope rebuilds later, independently.
            const auto nether_report{nether_manager.commit_epoch(2)};
            expect(nether_report.published);
            expect(nether_report.reapplied ==
                   std::vector<std::string>{"com.example.nether"});
            expect(nether_generations == std::vector<int>{1, 2});
            // The session scope never observed the chunk provider change.
            auto *session_activation{
                session_manager.find("com.example.metrics")};
            expect(session_activation != nullptr);
            if (session_activation != nullptr) {
                expect(session_activation->state() == activation_state::active);
            }
            expect(session_generations == std::vector<int>{1});
        };

    "activation rejects a requirement that lives in another scope"_test = [] {
        const std::array<contract_rule, 1> rules{
            {contract_rule{.service = "refrain:session.metrics",
                           .kind = contract_scope::per_session}}};
        contract_catalog catalog{rules};
        service_registry registry;
        expect(install_provider(registry, "refrain:session.metrics",
                                "metrics@1", "1.0.0") == 1U);
        scope root{registry, affinity::current(), &catalog};
        auto world{root.world("overworld")};
        expect(world.has_value());
        if (!world) {
            return;
        }
        activation_manager manager{**world};
        auto registered{manager.register_submod(submod_descriptor{
            .id = "com.example.cross",
            .mod_id = "com.example.cross",
            .required = {requirement("refrain:session.metrics")},
            .apply = [](scope &, std::string_view) -> status {
                return status_ok();
            }})};
        expect(registered.has_value());
        auto activated{manager.activate()};
        expect(!activated.has_value());
        if (!activated) {
            expect(activated.error().code == error_code::permission_denied);
        }
        expect(registered.value()->state() == activation_state::pending);
    };

    "a per-world scope runs its activation on another thread of its domain"_test =
        [] {
            // The per-world runtime keeps one thread per world: the world
            // scope may name that thread as its affinity, so activation and
            // commit run there without changing the composition threading
            // model.
            service_registry registry;
            expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                    "1.0.0") == 1U);
            scope root{registry, affinity::current(7)};
            expect(root.bind_current("refrain:alpha").has_value());

            std::atomic_bool started{false};
            std::atomic_bool proceed{false};
            std::atomic_bool finished{false};
            std::thread::id owner{};
            std::vector<std::string> log{};
            scope *world_scope{nullptr};
            std::thread worker{[&]() {
                owner = std::this_thread::get_id();
                started.store(true);
                while (!proceed.load()) {
                    std::this_thread::yield();
                }
                if (world_scope == nullptr) {
                    finished.store(true);
                    return;
                }
                // The world scope names this thread as its affinity, so the
                // binding, activation and commit run here.
                if (!world_scope->bind_current("refrain:alpha")) {
                    finished.store(true);
                    return;
                }
                activation_manager manager{*world_scope};
                auto registered{manager.register_submod(submod_descriptor{
                    .id = "com.example.tick",
                    .mod_id = "com.example.tick",
                    .required = {requirement("refrain:alpha")},
                    .apply = [&log](scope &, std::string_view) -> status {
                        log.emplace_back("apply:tick");
                        return status_ok();
                    }})};
                if (!registered || !manager.activate().has_value()) {
                    finished.store(true);
                    return;
                }
                log.emplace_back("activated");
                finished.store(true);
            }};
            while (!started.load()) {
                std::this_thread::yield();
            }
            // Derivation stays on the root scope's owner thread; the override
            // only names the world's tick thread inside the same domain.
            auto created{root.world("tick", affinity{owner, 7})};
            expect(created.has_value());
            if (created) {
                world_scope = created->get();
            }
            proceed.store(true);
            worker.join();
            expect(finished.load());
            expect(world_scope != nullptr);
            expect(log == std::vector<std::string>{"apply:tick", "activated"});
        };

    "world and session siblings do not inherit each other's bindings"_test =
        [] {
            service_registry registry;
            expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                    "1.0.0") == 1U);
            scope root{registry, affinity::current()};
            auto first{root.world("overworld")};
            auto second{root.world("nether")};
            auto session{root.session("player-1")};
            expect(first.has_value());
            expect(second.has_value());
            expect(session.has_value());
            if (!first || !second || !session) {
                return;
            }
            expect((*first)->bind_current("refrain:alpha").has_value());
            expect((*first)->resolve("refrain:alpha", "^1.0.0").has_value());
            expect(code_of((*second)->resolve("refrain:alpha", "^1.0.0")) ==
                   error_code::not_found);
            expect(code_of((*session)->resolve("refrain:alpha", "^1.0.0")) ==
                   error_code::not_found);
            expect(code_of(root.resolve("refrain:alpha", "^1.0.0")) ==
                   error_code::not_found);
        };

    "concurrent inherited lookup observes parent rebinds safely"_test = [] {
        service_registry registry;
        expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                "1.0.0") == 1U);
        scope root{registry, affinity::current(7)};
        expect(root.bind_current("refrain:alpha").has_value());
        std::atomic_bool started{false};
        std::atomic_bool stop{false};
        std::atomic<std::uint64_t> resolved{0};
        std::atomic<std::uint64_t> failed{0};
        std::thread::id owner{};
        std::atomic<scope *> world_scope{nullptr};
        std::thread worker{[&]() {
            owner = std::this_thread::get_id();
            started.store(true);
            while (!stop.load()) {
                auto *current{world_scope.load()};
                if (current == nullptr) {
                    std::this_thread::yield();
                    continue;
                }
                if (current->resolve("refrain:alpha", "^1.0.0").has_value()) {
                    resolved.fetch_add(1);
                } else {
                    failed.fetch_add(1);
                }
            }
        }};
        while (!started.load()) {
            std::this_thread::yield();
        }
        auto created{root.world("tick", affinity{owner, 7})};
        expect(created.has_value());
        if (created) {
            world_scope.store(created->get());
        }
        // Both counters are incremented only after resolve returns, so their
        // sum is a handshake: parent rebinds continue until the worker has
        // completed at least one lookup before stop can end the loop.
        for (std::size_t index{0};
             index < 500 || (resolved.load() + failed.load()) == 0U; ++index) {
            expect(root.bind_current("refrain:alpha").has_value());
            std::this_thread::yield();
        }
        stop.store(true);
        worker.join();
        expect(world_scope.load() != nullptr);
        expect(resolved.load() > 0U);
        expect(failed.load() == 0U);
    };

    "world and session scopes tear down on their owner thread"_test = [] {
        service_registry registry;
        expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                "1.0.0") == 1U);
        app::composition_scope composed{registry};
        expect(composed.root().bind_current("refrain:alpha").has_value());
        std::atomic_bool started{false};
        std::atomic_bool activated{false};
        std::atomic_bool destroy_now{false};
        std::atomic_bool finished{false};
        std::thread::id owner{};
        std::vector<std::string> log{};
        std::atomic<app::scoped_composition *> world{nullptr};
        std::thread worker{[&]() {
            owner = std::this_thread::get_id();
            started.store(true);
            while (!activated.load()) {
                auto *current{world.load()};
                if (current == nullptr) {
                    std::this_thread::yield();
                    continue;
                }
                auto mounted{current->mount_submod(montage::submod_descriptor{
                    .id = "com.example.tick",
                    .mod_id = "com.example.tick",
                    .required = {requirement("refrain:alpha")},
                    .apply = [&log](montage::scope &frame,
                                    std::string_view) -> status {
                        auto effect{frame.effect(
                            [&log]() -> status {
                                log.emplace_back("dispose:tick");
                                return status_ok();
                            },
                            montage::registration_kind::listener, "tick",
                            "com.example.tick")};
                        if (!effect) {
                            return std::unexpected{*effect.failure()};
                        }
                        return frame.retain(std::move(effect));
                    }})};
                if (!mounted || !current->activate().has_value()) {
                    finished.store(true);
                    return;
                }
                log.emplace_back("activated");
                activated.store(true);
            }
            while (!destroy_now.load()) {
                std::this_thread::yield();
            }
            if (auto destroyed{composed.destroy_world("tick")}; !destroyed) {
                log.emplace_back("destroy-failed");
            }
            finished.store(true);
        }};
        while (!started.load()) {
            std::this_thread::yield();
        }
        auto created{composed.world_scope("tick", affinity{owner, 0})};
        expect(created.has_value());
        if (created) {
            world.store(created->get());
        }
        while (!activated.load()) {
            std::this_thread::yield();
        }
        // The parent thread cannot dispose a worker-affine scope: the call
        // fails closed and leaves the scope mounted for its owner.
        auto off_owner{composed.destroy_world("tick")};
        expect(!off_owner.has_value());
        if (!off_owner) {
            expect(off_owner.error().code == error_code::permission_denied);
        }
        expect(composed.find_world("tick") != nullptr);
        destroy_now.store(true);
        worker.join();
        expect(finished.load());
        expect(log == (std::vector<std::string>{"activated", "dispose:tick"}));
        expect(composed.find_world("tick") == nullptr);
        expect(composed.root().find_child("tick") == nullptr);
        // The destroyed name can be reused for a new world scope.
        expect(composed.world_scope("tick").has_value());
    };

    "a session scope tears down on its owner thread"_test = [] {
        service_registry registry;
        expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                "1.0.0") == 1U);
        app::composition_scope composed{registry};
        expect(composed.root().bind_current("refrain:alpha").has_value());
        std::atomic_bool started{false};
        std::atomic_bool activated{false};
        std::atomic_bool destroy_now{false};
        std::atomic_bool finished{false};
        std::thread::id owner{};
        std::vector<std::string> log{};
        std::atomic<app::scoped_composition *> session{nullptr};
        std::thread worker{[&]() {
            owner = std::this_thread::get_id();
            started.store(true);
            while (!activated.load()) {
                auto *current{session.load()};
                if (current == nullptr) {
                    std::this_thread::yield();
                    continue;
                }
                auto mounted{current->mount_submod(montage::submod_descriptor{
                    .id = "com.example.menu",
                    .mod_id = "com.example.menu",
                    .required = {requirement("refrain:alpha")},
                    .apply = [&log](montage::scope &frame,
                                    std::string_view) -> status {
                        auto effect{frame.effect(
                            [&log]() -> status {
                                log.emplace_back("dispose:menu");
                                return status_ok();
                            },
                            montage::registration_kind::command, "menu",
                            "com.example.menu")};
                        if (!effect) {
                            return std::unexpected{*effect.failure()};
                        }
                        return frame.retain(std::move(effect));
                    }})};
                if (!mounted || !current->activate().has_value()) {
                    finished.store(true);
                    return;
                }
                log.emplace_back("activated");
                activated.store(true);
            }
            while (!destroy_now.load()) {
                std::this_thread::yield();
            }
            if (auto destroyed{composed.destroy_session("player-1")};
                !destroyed) {
                log.emplace_back("destroy-failed");
            }
            finished.store(true);
        }};
        while (!started.load()) {
            std::this_thread::yield();
        }
        auto created{composed.session_scope("player-1", affinity{owner, 0})};
        expect(created.has_value());
        if (created) {
            session.store(created->get());
        }
        while (!activated.load()) {
            std::this_thread::yield();
        }
        auto off_owner{composed.destroy_session("player-1")};
        expect(!off_owner.has_value());
        if (!off_owner) {
            expect(off_owner.error().code == error_code::permission_denied);
        }
        expect(composed.find_session("player-1") != nullptr);
        destroy_now.store(true);
        worker.join();
        expect(finished.load());
        expect(log == (std::vector<std::string>{"activated", "dispose:menu"}));
        expect(composed.find_session("player-1") == nullptr);
        expect(composed.root().find_child("player-1") == nullptr);
        expect(composed.session_scope("player-1").has_value());
    };

    "composition scope destructor unwinds worker-affine scopes"_test = [] {
        service_registry registry;
        expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                "1.0.0") == 1U);
        auto composed{std::make_unique<app::composition_scope>(registry)};
        expect(composed->root().bind_current("refrain:alpha").has_value());
        std::atomic_bool world_started{false};
        std::atomic_bool session_started{false};
        std::atomic_bool world_ready{false};
        std::atomic_bool session_ready{false};
        std::atomic_bool release{false};
        std::thread::id world_owner{};
        std::thread::id session_owner{};
        std::atomic<app::scoped_composition *> world{nullptr};
        std::atomic<app::scoped_composition *> session{nullptr};
        std::vector<std::string> log{};
        std::vector<std::thread::id> dispose_threads{};
        const auto apply_on_destructor = [&log, &dispose_threads](
                                             std::string_view label) {
            return [&log, &dispose_threads, label](montage::scope &frame,
                                                   std::string_view) -> status {
                auto effect{frame.effect(
                    [&log, &dispose_threads, label]() -> status {
                        log.emplace_back("dispose:" + std::string{label});
                        dispose_threads.push_back(std::this_thread::get_id());
                        return status_ok();
                    },
                    montage::registration_kind::listener, label,
                    "com.example.destructor")};
                if (!effect) {
                    return std::unexpected{*effect.failure()};
                }
                return frame.retain(std::move(effect));
            };
        };
        std::thread world_worker{[&]() {
            world_owner = std::this_thread::get_id();
            world_started.store(true);
            while (!release.load() && world.load() == nullptr) {
                std::this_thread::yield();
            }
            auto *current{world.load()};
            if (current == nullptr) {
                return;
            }
            if (!current->mount_submod(montage::submod_descriptor{
                    .id = "com.example.world",
                    .mod_id = "com.example.world",
                    .required = {requirement("refrain:alpha")},
                    .apply = apply_on_destructor("world")}) ||
                !current->activate().has_value()) {
                return;
            }
            world_ready.store(true);
            while (!release.load()) {
                std::this_thread::yield();
            }
        }};
        std::thread session_worker{[&]() {
            session_owner = std::this_thread::get_id();
            session_started.store(true);
            while (!release.load() && session.load() == nullptr) {
                std::this_thread::yield();
            }
            auto *current{session.load()};
            if (current == nullptr) {
                return;
            }
            if (!current->mount_submod(montage::submod_descriptor{
                    .id = "com.example.session",
                    .mod_id = "com.example.session",
                    .required = {requirement("refrain:alpha")},
                    .apply = apply_on_destructor("session")}) ||
                !current->activate().has_value()) {
                return;
            }
            session_ready.store(true);
            while (!release.load()) {
                std::this_thread::yield();
            }
        }};
        while (!world_started.load() || !session_started.load()) {
            std::this_thread::yield();
        }
        auto created_world{
            composed->world_scope("world", affinity{world_owner, 0})};
        auto created_session{
            composed->session_scope("session", affinity{session_owner, 0})};
        expect(created_world.has_value());
        expect(created_session.has_value());
        if (created_world) {
            world.store(created_world->get());
        }
        if (created_session) {
            session.store(created_session->get());
        }
        while (!world_ready.load() || !session_ready.load()) {
            std::this_thread::yield();
        }
        const auto destructor_thread{std::this_thread::get_id()};
        composed.reset();
        const auto has_dispose = [&log](std::string_view label) {
            return std::find(log.begin(), log.end(), label) != log.end();
        };
        expect(has_dispose("dispose:world"));
        expect(has_dispose("dispose:session"));
        // Destruction owns the scopes exclusively and runs their disposers on
        // the destructor thread; callers stop worker threads first.
        expect(dispose_threads.size() == 2U);
        for (const auto thread : dispose_threads) {
            expect(thread == destructor_thread);
        }
        release.store(true);
        world_worker.join();
        session_worker.join();
    };

    "composition scope scope tables synchronize concurrent create and "
    "destroy"_test = [] {
        service_registry registry;
        expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                "1.0.0") == 1U);
        app::composition_scope composed{registry};
        expect(composed.root().bind_current("refrain:alpha").has_value());
        constexpr std::size_t count{64};
        std::atomic_bool started{false};
        std::thread::id owner{};
        std::atomic<std::size_t> destroyed{0};
        std::thread worker{[&]() {
            owner = std::this_thread::get_id();
            started.store(true);
            for (std::size_t index{0}; index < count; ++index) {
                const auto name{"world-" + std::to_string(index)};
                for (;;) {
                    auto result{composed.destroy_world(name)};
                    if (result.has_value()) {
                        destroyed.fetch_add(1);
                        break;
                    }
                    if (result.error().code == error_code::not_found) {
                        std::this_thread::yield();
                        continue;
                    }
                    break;
                }
            }
        }};
        while (!started.load()) {
            std::this_thread::yield();
        }
        for (std::size_t index{0}; index < count; ++index) {
            const auto name{"world-" + std::to_string(index)};
            auto created{composed.world_scope(name, affinity{owner, 0})};
            expect(created.has_value()) << name;
            (void)composed.find_world(name);
        }
        worker.join();
        expect(destroyed.load() == count);
        expect(composed.find_world("world-0") == nullptr);
    };

    "destroying a composition child lets a disposer re-enter the parent"_test =
        [] {
            service_registry registry;
            app::composition_scope composed{registry};
            auto child{composed.world_scope("child")};
            expect(child.has_value());
            std::vector<std::string> log{};
            bool saw_child{false};
            if (child) {
                auto effect{(*child)->scope().effect(
                    [&]() -> status {
                        auto found{composed.root().find_child("child")};
                        saw_child = static_cast<bool>(found);
                        log.emplace_back("dispose");
                        return status_ok();
                    },
                    registration_kind::listener, "reenter", "owner")};
                expect(static_cast<bool>(effect));
                if (effect) {
                    expect((*child)
                               ->scope()
                               .retain(std::move(effect))
                               .has_value());
                }
            }
            auto held{composed.find_world("child")};
            expect(held != nullptr);
            expect(composed.destroy_world("child").has_value());
            expect(log == std::vector<std::string>{"dispose"});
            expect(saw_child);
            expect(held != nullptr);
            expect(composed.root().find_child("child") == nullptr);
            // A lookup holder keeps the wrapper and its detached scope alive.
            expect(held->domain() == scope_domain::world);
            expect(held->scope().name() == "child");
            expect(held->scope().parent().get() == nullptr);
            expect(held->scope().effect_snapshot().empty());

            auto owned_root{std::make_unique<scope>(registry)};
            auto *owned_root_raw{owned_root.get()};
            bool reentered{false};
            {
                auto owned_child{owned_root->child("nested")};
                expect(owned_child.has_value());
                if (owned_child) {
                    auto effect{(*owned_child)
                                    ->effect(
                                        [&]() -> status {
                                            (void)owned_root_raw->find_child(
                                                "nested");
                                            reentered = true;
                                            return status_ok();
                                        },
                                        registration_kind::listener, "nested",
                                        "owner")};
                    if (effect) {
                        expect((*owned_child)
                                   ->retain(std::move(effect))
                                   .has_value());
                    }
                }
            }
            owned_root.reset();
            expect(reentered);
        };

    "destroyed world and session lookups stay alive and names can be "
    "reused"_test = [] {
        service_registry registry;
        app::composition_scope composed{registry};
        auto first_world{composed.world_scope("reuse")};
        auto first_session{composed.session_scope("session-reuse")};
        expect(first_world.has_value());
        expect(first_session.has_value());
        if (!first_world || !first_session) {
            return;
        }
        auto world_holder{composed.find_world("reuse")};
        auto session_holder{composed.find_session("session-reuse")};
        expect(world_holder != nullptr);
        expect(session_holder != nullptr);
        expect(world_holder.get() == first_world->get());
        expect(session_holder.get() == first_session->get());

        expect(composed.destroy_world("reuse").has_value());
        expect(composed.destroy_session("session-reuse").has_value());
        expect(composed.find_world("reuse") == nullptr);
        expect(composed.find_session("session-reuse") == nullptr);
        // Holders of the removed scopes keep the wrapper and scope alive and
        // observe the detached state instead of a dangling reference.
        expect(world_holder->domain() == scope_domain::world);
        expect(world_holder->scope().name() == "reuse");
        expect(world_holder->scope().parent().get() == nullptr);
        expect(session_holder->domain() == scope_domain::session);
        expect(session_holder->scope().name() == "session-reuse");
        expect(session_holder->scope().parent().get() == nullptr);

        auto second_world{composed.world_scope("reuse")};
        auto second_session{composed.session_scope("session-reuse")};
        expect(second_world.has_value());
        expect(second_session.has_value());
        if (!second_world || !second_session) {
            return;
        }
        expect(second_world->get() != first_world->get());
        expect(second_session->get() != first_session->get());
        expect(composed.find_world("reuse").get() == second_world->get());
        expect(composed.find_session("session-reuse").get() ==
               second_session->get());
        expect(composed.root().find_child("reuse") != nullptr);
        // Destroying the replacement leaves the old holders untouched.
        expect(composed.destroy_world("reuse").has_value());
        expect(composed.destroy_session("session-reuse").has_value());
        expect(world_holder->scope().name() == "reuse");
        expect(session_holder->scope().name() == "session-reuse");
        expect(composed.find_world("reuse") == nullptr);
        expect(composed.find_session("session-reuse") == nullptr);
    };

    "concurrent destroy of one world serializes teardown"_test = [] {
        service_registry registry;
        expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                "1.0.0") == 1U);
        app::composition_scope composed{registry};
        expect(composed.root().bind_current("refrain:alpha").has_value());
        std::atomic_bool started{false};
        std::atomic_bool activated{false};
        std::atomic_bool destroy_now{false};
        std::atomic_bool disposing{false};
        std::atomic_bool release{false};
        std::atomic_bool finished{false};
        std::atomic<int> disposer_calls{0};
        std::thread::id owner{};
        std::atomic<app::scoped_composition *> world{nullptr};
        error_code worker_code{error_code::success};
        std::thread worker{[&]() {
            owner = std::this_thread::get_id();
            started.store(true);
            while (!activated.load()) {
                auto *current{world.load()};
                if (current == nullptr) {
                    std::this_thread::yield();
                    continue;
                }
                auto mounted{current->mount_submod(montage::submod_descriptor{
                    .id = "com.example.race",
                    .mod_id = "com.example.race",
                    .required = {requirement("refrain:alpha")},
                    .apply = [&](montage::scope &frame,
                                 std::string_view) -> status {
                        auto effect{frame.effect(
                            [&]() -> status {
                                disposing.store(true);
                                while (!release.load()) {
                                    std::this_thread::yield();
                                }
                                disposer_calls.fetch_add(1);
                                return status_ok();
                            },
                            montage::registration_kind::listener, "race",
                            "com.example.race")};
                        if (!effect) {
                            return std::unexpected{*effect.failure()};
                        }
                        return frame.retain(std::move(effect));
                    }})};
                if (!mounted || !current->activate().has_value()) {
                    finished.store(true);
                    return;
                }
                activated.store(true);
            }
            while (!destroy_now.load()) {
                std::this_thread::yield();
            }
            auto destroyed{composed.destroy_world("race")};
            worker_code = destroyed.has_value() ? error_code::success
                                                : destroyed.error().code;
            finished.store(true);
        }};
        while (!started.load()) {
            std::this_thread::yield();
        }
        auto created{composed.world_scope("race", affinity{owner, 0})};
        expect(created.has_value());
        if (created) {
            world.store(created->get());
        }
        while (!activated.load()) {
            std::this_thread::yield();
        }
        destroy_now.store(true);
        while (!disposing.load()) {
            std::this_thread::yield();
        }
        error_code second_code{error_code::success};
        std::atomic_bool second_started{false};
        std::thread second{[&]() {
            second_started.store(true);
            auto destroyed{composed.destroy_world("race")};
            second_code = destroyed.has_value() ? error_code::success
                                                : destroyed.error().code;
        }};
        while (!second_started.load()) {
            std::this_thread::yield();
        }
        // The lookup entry is removed before teardown, so the second destroy
        // reports not_found and never runs a concurrent teardown.
        release.store(true);
        worker.join();
        second.join();
        expect(finished.load());
        expect(worker_code == error_code::success);
        expect(disposer_calls.load() == 1);
        expect(second_code == error_code::not_found);
        expect(composed.find_world("race") == nullptr);
    };

    "retained world scope keeps its contract catalog after root destruction"_test =
        [] {
            service_registry registry;
            expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                    "1.0.0") == 1U);
            auto composed{std::make_unique<app::composition_scope>(registry)};
            expect(composed->root().bind_current("refrain:alpha").has_value());
            auto created{composed->world_scope("survivor")};
            expect(created.has_value());
            if (!created) {
                return;
            }
            auto held{composed->find_world("survivor")};
            expect(held != nullptr);
            if (!held) {
                return;
            }
            expect(held->scope().parent().get() == &composed->root());
            composed.reset();
            expect(held->scope().parent().get() == nullptr);
            // Detaching makes the surviving child the root of its own tree.
            expect(held->scope().root().get() == &held->scope());
            expect(
                held->scope().contract_policy_for("refrain:alpha").isolatable);
            expect(held->scope().bind_current("refrain:alpha").has_value());
            expect(held->scope().resolve("refrain:alpha").has_value());
            expect(held
                       ->mount_submod(montage::submod_descriptor{
                           .id = "com.example.survivor",
                           .mod_id = "com.example.survivor",
                           .required = {requirement("refrain:alpha")},
                           .apply = make_apply(nullptr, "survivor",
                                               "com.example.survivor")})
                       .has_value());
            expect(held->activate().has_value());
        };

    "concurrent parent traversal and parent destruction stay synchronized"_test =
        [] {
            service_registry registry;
            expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                    "1.0.0") == 1U);
            auto root{std::make_unique<scope>(registry)};
            expect(root->bind_current("refrain:alpha").has_value());
            auto child{root->world("child")};
            expect(child.has_value());
            if (!child) {
                return;
            }
            auto child_scope{*child};
            std::atomic_bool stop{false};
            std::atomic_bool reading{false};
            std::atomic<int> reads{0};
            std::atomic<int> failures{0};
            std::thread reader{[&]() {
                for (int iteration{0}; iteration < 100000 && !stop.load();
                     ++iteration) {
                    reading.store(true);
                    {
                        auto parent{child_scope->parent()};
                        if (parent.get() != nullptr) {
                            if (!parent.get()->name().empty() ||
                                !child_scope->resolve("refrain:alpha")
                                     .has_value()) {
                                failures.fetch_add(1);
                            }
                        }
                    }
                    {
                        auto root_guard{child_scope->root()};
                        if (root_guard.get() != nullptr &&
                            !root_guard.get()->name().empty() &&
                            root_guard.get()->name() != "child") {
                            failures.fetch_add(1);
                        }
                    }
                    reads.fetch_add(1);
                }
            }};
            for (int spin{0};
                 spin < 1000000 && (!reading.load() || reads.load() < 8);
                 ++spin) {
                std::this_thread::yield();
            }
            root.reset();
            stop.store(true);
            reader.join();
            expect(reads.load() > 0);
            expect(failures.load() == 0);
            expect(child_scope->parent().get() == nullptr);
        };

    "disposer re-entering teardown and destroy_world does not deadlock"_test =
        [] {
            service_registry registry;
            expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                    "1.0.0") == 1U);
            app::composition_scope composed{registry};
            expect(composed.root().bind_current("refrain:alpha").has_value());
            auto created{composed.world_scope("reentrant")};
            expect(created.has_value());
            if (!created) {
                return;
            }
            std::vector<std::string> log{};
            auto held{composed.find_world("reentrant")};
            expect(held != nullptr);
            if (!held) {
                return;
            }
            expect(
                held
                    ->mount_submod(montage::submod_descriptor{
                        .id = "com.example.reentrant",
                        .mod_id = "com.example.reentrant",
                        .required = {requirement("refrain:alpha")},
                        .apply = [&](scope &frame, std::string_view) -> status {
                            auto effect{frame.effect(
                                [&]() -> status {
                                    log.emplace_back("dispose");
                                    if (!held->teardown()) {
                                        log.emplace_back("teardown-failed");
                                    }
                                    auto destroyed{
                                        composed.destroy_world("reentrant")};
                                    log.emplace_back(destroyed
                                                         ? "destroyed"
                                                         : "already-gone");
                                    return status_ok();
                                },
                                registration_kind::listener, "reentrant",
                                "com.example.reentrant")};
                            if (!effect) {
                                return std::unexpected{*effect.failure()};
                            }
                            return frame.retain(std::move(effect));
                        }})
                    .has_value());
            expect(held->activate().has_value());
            expect(composed.destroy_world("reentrant").has_value());
            expect(log == std::vector<std::string>{"dispose", "already-gone"});
            expect(composed.find_world("reentrant") == nullptr);
        };

    "retained world scope owns a copy of a custom contract catalog"_test = [] {
        service_registry registry;
        expect(install_provider(registry, "refrain:alpha", "alpha@1",
                                "1.0.0") == 1U);
        std::shared_ptr<app::scoped_composition> held{};
        {
            const std::array<contract_rule, 1> rules{{
                contract_rule{.service = "refrain:alpha",
                              .kind = contract_scope::per_world,
                              .isolatable = false},
            }};
            contract_catalog catalog{rules};
            auto composed{std::make_unique<app::composition_scope>(
                registry, affinity::current(), &catalog)};
            expect(composed->root().contract_policy_for("refrain:alpha").kind ==
                   contract_scope::per_world);
            auto created{composed->world_scope("custom")};
            expect(created.has_value());
            if (!created) {
                return;
            }
            held = composed->find_world("custom");
            expect(held != nullptr);
        }
        // The caller's catalog and composition root are gone; the retained
        // scope still owns the copied catalog policy.
        expect(held->scope().contract_policy_for("refrain:alpha").kind ==
               contract_scope::per_world);
        expect(!held->scope().contract_policy_for("refrain:alpha").isolatable);
        expect(held->scope().bind_current("refrain:alpha").has_value());
        expect(held->scope().resolve("refrain:alpha").has_value());
    };

    "concurrent missing-service resolution and parent destruction stay "
    "synchronized"_test = [] {
        service_registry registry;
        auto root{std::make_unique<scope>(registry)};
        auto child{root->child("child")};
        expect(child.has_value());
        if (!child) {
            return;
        }
        auto child_scope{*child};
        std::atomic_bool stop{false};
        std::atomic_bool reading{false};
        std::atomic<int> reads{0};
        std::atomic<int> unexpected{0};
        std::thread reader{[&]() {
            for (int iteration{0}; iteration < 100000 && !stop.load();
                 ++iteration) {
                reading.store(true);
                auto found{child_scope->resolve("refrain:missing")};
                if (found.has_value() ||
                    found.error().code != error_code::not_found) {
                    unexpected.fetch_add(1);
                }
                reads.fetch_add(1);
            }
        }};
        for (int spin{0};
             spin < 1000000 && (!reading.load() || reads.load() < 8); ++spin) {
            std::this_thread::yield();
        }
        root.reset();
        stop.store(true);
        reader.join();
        expect(reads.load() > 0);
        expect(unexpected.load() == 0);
        expect(child_scope->parent().get() == nullptr);
    };
};

} // namespace
